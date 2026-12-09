/* 大きなまとめファイル Data\*.syb（VXBG 形式）の中の画像を差し替える。
   ゲーム（VxMath.dll の VxBigFile::Find）がまとめファイルから名前で探す時、差し替え先があれば
   そのファイルを読む VxFile を作って渡す。原画はまとめファイルから cache\orig に取り出して使う。
   形式: "VXBG" + 個数（u32）、続いて「名前\0 + 大きさ（u32）」が個数ぶん、その後に中身が順に並ぶ */
#include "syb2jp.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

typedef struct { char *name; int arc; DWORD off, size; } BEnt;
static BEnt *g_ents; static int g_nents;
static const char *const k_arcs[] = { "MinimalRes.syb", "Medium1Res.syb", "Medium2Res.syb" };
static INIT_ONCE g_idx_once = INIT_ONCE_STATIC_INIT;

static int cmp_bent(const void *a, const void *b) { return _stricmp(((const BEnt *)a)->name, ((const BEnt *)b)->name); }

static BOOL CALLBACK load_index(PINIT_ONCE o, PVOID p, PVOID *c)
{
    int a, cap = 8192;
    (void)o; (void)p; (void)c;
    g_ents = malloc(sizeof(BEnt) * cap);
    for (a = 0; a < (int)(sizeof k_arcs / sizeof k_arcs[0]); a++) {
        char path[MAX_PATH], hd[8], *buf, *q;
        DWORD hs, got, off;
        HANDLE h;
        sprintf(path, "%sData\\%s", g_base, k_arcs[a]);
        h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
        if (h == INVALID_HANDLE_VALUE) continue;
        if (!ReadFile(h, hd, 8, &got, 0) || got != 8 || memcmp(hd, "VXBG", 4)) { CloseHandle(h); continue; }
        hs = *(DWORD *)(hd + 4);
        buf = malloc(hs + 1);
        if (!ReadFile(h, buf, hs, &got, 0) || got != hs) { free(buf); CloseHandle(h); continue; }
        CloseHandle(h);
        buf[hs] = 0;
        off = 8 + hs;
        for (q = buf; q < buf + hs;) {
            size_t n = strlen(q);
            if (q + n + 5 > buf + hs + 1) break;
            if (g_nents == cap) { cap *= 2; g_ents = realloc(g_ents, sizeof(BEnt) * cap); }
            g_ents[g_nents].name = q; g_ents[g_nents].arc = a;
            g_ents[g_nents].off = off; g_ents[g_nents].size = *(DWORD *)(q + n + 1);
            off += g_ents[g_nents].size;
            g_nents++;
            q += n + 5;
        }
    }
    qsort(g_ents, g_nents, sizeof(BEnt), cmp_bent);
    logf_("syb index: %d entries", g_nents);
    return TRUE;
}

static const BEnt *find_ent(const char *name)
{
    BEnt k;
    InitOnceExecuteOnce(&g_idx_once, load_index, 0, 0);
    k.name = (char *)name;
    return g_nents ? bsearch(&k, g_ents, g_nents, sizeof(BEnt), cmp_bent) : 0;
}

/* name をまとめファイルから cache\orig\<name> に取り出す（作り置きがあればそれ）。out にパス */
int syb_extract(const char *name, char *out)
{
    const BEnt *e = find_ent(name);
    char arc[MAX_PATH];
    WIN32_FILE_ATTRIBUTE_DATA fa, fb;
    HANDLE h;
    char *buf;
    DWORD got;
    if (!e) return 0;
    sprintf(out, "%scache\\orig", g_jpdir);
    CreateDirectoryA(out, 0);
    sprintf(out, "%scache\\orig\\%s", g_jpdir, name);
    sprintf(arc, "%sData\\%s", g_base, k_arcs[e->arc]);
    if (GetFileAttributesExA(out, GetFileExInfoStandard, &fa) && fa.nFileSizeLow == e->size &&
        GetFileAttributesExA(arc, GetFileExInfoStandard, &fb) && CompareFileTime(&fa.ftLastWriteTime, &fb.ftLastWriteTime) > 0)
        return 1;
    h = CreateFileA(arc, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    if (h == INVALID_HANDLE_VALUE) return 0;
    buf = malloc(e->size);
    SetFilePointer(h, e->off, 0, FILE_BEGIN);
    if (!buf || !ReadFile(h, buf, e->size, &got, 0) || got != e->size) { CloseHandle(h); free(buf); return 0; }
    CloseHandle(h);
    h = CreateFileA(out, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    if (h == INVALID_HANDLE_VALUE) { free(buf); return 0; }
    WriteFile(h, buf, e->size, &got, 0);
    CloseHandle(h);
    free(buf);
    return got == e->size;
}

/* ---- VxBigFile::Find の差し替え ---- */
typedef struct { void *vt; void *file; DWORD off, size, pos; } SubFile;
static int (__fastcall *o_Find)(void *self, void *edx, const char *name, SubFile *out);
static void *(__fastcall *p_FileCtor)(void *self, void *edx);
static int (__fastcall *p_FileOpen)(void *self, void *edx, const char *path, int mode);
static void (__fastcall *p_SubSet)(SubFile *self, void *edx, void *file, DWORD off, DWORD size);

typedef struct { char path[MAX_PATH]; void *vf; DWORD size; } Open1;
static Open1 g_open[64]; static int g_nopen;

static int __fastcall h_Find(void *self, void *edx, const char *name, SubFile *out)
{
    const char *b, *alt;
#ifdef SYB2JP_TEST
    { static int n; if (n++ < 3000 && name) logf_("Find %s", name); }
#endif
    if (name && out) {
        b = strrchr(name, '\\'); b = b ? b + 1 : name;
        { const char *s = strrchr(b, '/'); if (s) b = s + 1; }
        alt = big_redirect(b);
        if (alt) {
            int i;
            for (i = 0; i < g_nopen; i++) if (!_stricmp(g_open[i].path, alt)) break;
            if (i == g_nopen) {
                WIN32_FILE_ATTRIBUTE_DATA fa;
                void *vf;
                if (g_nopen == 64 || !GetFileAttributesExA(alt, GetFileExInfoStandard, &fa)) goto orig;
                vf = calloc(1, 32);
                p_FileCtor(vf, 0);
                if (!p_FileOpen(vf, 0, alt, 1)) { logf_("big: cannot open %s", alt); free(vf); goto orig; }
                strcpy(g_open[i].path, alt); g_open[i].vf = vf; g_open[i].size = fa.nFileSizeLow;
                g_nopen++;
            }
            p_SubSet(out, 0, g_open[i].vf, 0, g_open[i].size);
            logf_("big: %s -> %s (%u)", b, alt, g_open[i].size);
            return 1;
        }
    }
orig:
    return o_Find(self, edx, name, out);
}

void bigfile_init(void)
{
    HMODULE vx = GetModuleHandleA("VxMath.dll");
    uint8_t *f;
    if (!vx) { logf_("big: no VxMath.dll"); return; }
    f = (uint8_t *)GetProcAddress(vx, "?Find@VxBigFile@@QAEHPBDPAVVxSubFile@@@Z");
    p_FileCtor = (void *)GetProcAddress(vx, "??0VxFile@@QAE@XZ");
    p_FileOpen = (void *)GetProcAddress(vx, "?Open@VxFile@@UAEHPBDW4OpenMode@1@@Z");
    p_SubSet = (void *)GetProcAddress(vx, "?Set@VxSubFile@@QAEXPAVVxFile@@II@Z");
    /* 先頭は push -1 / push imm32（7 バイト、位置に依らない） */
    if (!f || !p_FileCtor || !p_FileOpen || !p_SubSet || f[0] != 0x6A || f[1] != 0xFF || f[2] != 0x68) { logf_("big: Find not found / unexpected"); return; }
    o_Find = make_tramp((uint32_t)f, 7);
    hook_jmp((uint32_t)f, h_Find);
    logf_("big: VxBigFile::Find hooked");
}
