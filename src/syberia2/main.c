/* SYB2JP: Syberia II（Steam 版）の日本語化 DLL。
   winmm.dll としてゲームのフォルダに置く。ゲームのファイルは書き換えず、
   読み込み時に Syberia2_JP フォルダの訳へ振り向ける。DLL を消せば英語に戻る。 */
#include "syb2jp.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>

void proxy_init(void);
HMODULE g_self;
char g_base[MAX_PATH];
int g_baselen;
char g_jpdir[MAX_PATH];

#ifdef SYB2JP_TEST
int g_test;
static FILE *g_log;
static CRITICAL_SECTION g_logcs;
void logf_(const char *fmt, ...)
{
    va_list a;
    if (!g_log) return;
    EnterCriticalSection(&g_logcs);
    va_start(a, fmt); vfprintf(g_log, fmt, a); va_end(a);
    fputc('\n', g_log); fflush(g_log);
    LeaveCriticalSection(&g_logcs);
}
#endif

void patch_bytes(uint32_t at, const void *b, int n)
{
    DWORD o;
    VirtualProtect((void *)at, n, PAGE_EXECUTE_READWRITE, &o);
    memcpy((void *)at, b, n);
    VirtualProtect((void *)at, n, o, &o);
    FlushInstructionCache(GetCurrentProcess(), (void *)at, n);
}

void hook_jmp(uint32_t at, void *to)
{
    uint8_t j[5]; j[0] = 0xE9; *(int32_t *)(j + 1) = (int32_t)((uint32_t)to - at - 5);
    patch_bytes(at, j, 5);
}

/* at の先頭 n バイトを写して元へ戻る踏み台 */
void *make_tramp(uint32_t at, int n)
{
    uint8_t *t = VirtualAlloc(0, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    memcpy(t, (void *)at, n);
    t[n] = 0xE9; *(int32_t *)(t + n + 1) = (int32_t)(at + n - ((uint32_t)t + n + 5));
    return t;
}

const void *res_get(int id, DWORD *size)
{
    HRSRC r = FindResourceA(g_self, MAKEINTRESOURCEA(id), (LPCSTR)RT_RCDATA);
    if (!r) { *size = 0; return 0; }
    *size = SizeofResource(g_self, r);
    return LockResource(LoadResource(g_self, r));
}

/* API の先頭（mov edi,edi; push ebp; mov ebp,esp）を書き換える。KernelBase 側を優先する */
void *api_hook(const char *dll, const char *fn, void *nf)
{
    HMODULE m = GetModuleHandleA(dll);
    uint8_t *p = m ? (uint8_t *)GetProcAddress(m, fn) : 0;
    static const uint8_t pro[] = { 0x8B, 0xFF, 0x55, 0x8B, 0xEC };
    if (p && p[0] == 0xFF && p[1] == 0x25) {   /* 中継（jmp [x]）: 先が普通の関数ならそちらを、そうでなければ中継そのものを書き換える */
        uint8_t *t = **(uint8_t ***)(p + 2);
        if (memcmp(t, pro, 5)) {
            hook_jmp((uint32_t)p, nf);
            return t;
        }
        p = t;
    }
    if (p && !memcmp(p, pro, 5)) {
        void *t = make_tramp((uint32_t)p, 5);
        hook_jmp((uint32_t)p, nf);
        return t;
    }
    logf_("api_hook %s!%s failed", dll, fn);
    return 0;
}

/* ---- ファイルの振り向け ---- */
static HANDLE (WINAPI *o_CreateFileA)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
static HANDLE WINAPI h_CreateFileA(LPCSTR p, DWORD a, DWORD s, LPSECURITY_ATTRIBUTES sa, DWORD c, DWORD f, HANDLE t)
{
    if (p && c == OPEN_EXISTING && !(a & (GENERIC_WRITE | GENERIC_ALL))) {
        char full[MAX_PATH], *fp, *q;
        DWORD n = GetFullPathNameA(p, MAX_PATH, full, &fp);
        if (n && n < MAX_PATH) {
            for (q = full; *q; q++) if (*q == '/') *q = '\\';
            if ((int)n > g_baselen && !_strnicmp(full, g_base, g_baselen)) {
                const char *alt = text_redirect(full + g_baselen);
                if (alt) {
                    HANDLE h = o_CreateFileA(alt, a, s, sa, c, f, t);
                    logf_("redirect %s -> %s (%s)", full + g_baselen, alt, h != INVALID_HANDLE_VALUE ? "ok" : "NG");
                    if (h != INVALID_HANDLE_VALUE) return h;
                }
            }
        }
    }
    return o_CreateFileA(p, a, s, sa, c, f, t);
}

static int g_sybdone;
static HMODULE (WINAPI *o_LoadLibraryA)(LPCSTR);
/* ---- セーブの日付を 年/月/日 にする ----
   Syberia2.dll はセーブ欄の日付を sprintf("%02d/%02d/%04d %02d:%02d", 日, 月, 年, 時, 分) で作る。
   Syberia2.dll の取り込み表の sprintf だけを差し替え、この書式のときだけ並べ替える */
static int (__cdecl *o_vsprintf)(char *, const char *, va_list);
static int __cdecl h_sprintf(char *buf, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    if (fmt && !strcmp(fmt, "%02d/%02d/%04d %02d:%02d")) {
        int d = va_arg(ap, int), mo = va_arg(ap, int), y = va_arg(ap, int), h = va_arg(ap, int), mi = va_arg(ap, int);
        r = sprintf(buf, "%04d/%02d/%02d %02d:%02d", y, mo, d, h, mi);
    } else r = o_vsprintf(buf, fmt, ap);
    va_end(ap);
    return r;
}

static void iat_patch(HMODULE m, const char *dll, const char *fn, void *nf)
{
    uint8_t *b = (uint8_t *)m;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    IMAGE_DATA_DIRECTORY *dd = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    IMAGE_IMPORT_DESCRIPTOR *id;
    if (!dd->VirtualAddress) return;
    for (id = (IMAGE_IMPORT_DESCRIPTOR *)(b + dd->VirtualAddress); id->Name; id++) {
        IMAGE_THUNK_DATA *on, *ft;
        if (_stricmp((char *)(b + id->Name), dll) || !id->OriginalFirstThunk) continue;
        on = (IMAGE_THUNK_DATA *)(b + id->OriginalFirstThunk);
        ft = (IMAGE_THUNK_DATA *)(b + id->FirstThunk);
        for (; on->u1.AddressOfData; on++, ft++) {
            DWORD old;
            if (IMAGE_SNAP_BY_ORDINAL(on->u1.Ordinal)) continue;
            if (strcmp((char *)((IMAGE_IMPORT_BY_NAME *)(b + on->u1.AddressOfData))->Name, fn)) continue;
            if (VirtualProtect(&ft->u1.Function, 4, PAGE_READWRITE, &old)) {
                ft->u1.Function = (DWORD)(uintptr_t)nf;
                VirtualProtect(&ft->u1.Function, 4, old, &old);
                logf_("iat %s!%s patched", dll, fn);
            }
            return;
        }
    }
}

static void date_patch(HMODULE syb)
{
    HMODULE crt = GetModuleHandleA("msvcrt.dll");
    o_vsprintf = crt ? (void *)GetProcAddress(crt, "vsprintf") : 0;
    if (o_vsprintf) iat_patch(syb, "MSVCRT.dll", "sprintf", h_sprintf);
}

static HMODULE WINAPI h_LoadLibraryA(LPCSTR n)
{
    HMODULE m = o_LoadLibraryA(n);
    if (m && n) {
        const char *b = strrchr(n, '\\');
        b = b ? b + 1 : n;
#ifdef SYB2JP_TEST
        test_module_loaded(b, m);
#endif
        if (!g_sybdone && !_stricmp(b, "Syberia2.dll")) {
            g_sybdone = 1;
            logf_("Syberia2.dll loaded at %p", m);
            date_patch(m);
#ifdef SYB2JP_TEST
            test_syberia_loaded(m);
#endif
        }
    }
    return m;
}

static int is_game(void)
{
    char e[MAX_PATH], *b;
    GetModuleFileNameA(0, e, MAX_PATH);
    b = strrchr(e, '\\'); b = b ? b + 1 : e;
    return !_stricmp(b, "Game.exe");
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID p)
{
    char *e;
    if (r != DLL_PROCESS_ATTACH) return TRUE;
    g_self = h;
    DisableThreadLibraryCalls(h);
    proxy_init();
    if (!is_game()) return TRUE;
    GetModuleFileNameA(0, g_base, MAX_PATH);
    if (!(e = strrchr(g_base, '\\'))) return TRUE;
    e[1] = 0;
    g_baselen = (int)strlen(g_base);
    strcpy(g_jpdir, g_base); strcat(g_jpdir, "Syberia2_JP\\");
#ifdef SYB2JP_TEST
    {
        char v[260];
        if (GetEnvironmentVariableA("SYB2JP_TEST", v, sizeof v)) g_test = atoi(v) ? atoi(v) : 1;
        if (GetEnvironmentVariableA("SYB2JP_LOG", v, sizeof v)) {
            InitializeCriticalSection(&g_logcs);
            g_log = fopen(v, "w");
        }
    }
#endif
    if (!text_init()) { logf_("no Syberia2_JP\\text.txt: stay English"); return TRUE; }
    font_init();
    o_CreateFileA = api_hook("kernel32.dll", "CreateFileA", h_CreateFileA);
    o_LoadLibraryA = api_hook("kernel32.dll", "LoadLibraryA", h_LoadLibraryA);
    bigfile_init();
#ifdef SYB2JP_TEST
    if (g_test) test_init();
#endif
    logf_("SYB2JP ready");
    return TRUE;
}
