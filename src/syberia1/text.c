/* 訳の組み立て: Syberia_JP\text.txt（UTF-8、「キー<TAB>訳」）を読み、
   ゲームの Data\string.dat（キーと英文が 0 区切りで並ぶ）の英文を訳に置き換えた
   Shift_JIS 版を Syberia_JP\cache\string.dat に書き出す。ゲームはエンジンに残っている
   日本語モード（ID_Language = JP）で読む。 */
#include "sybjp.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static __declspec(thread) int t_busy;
static __declspec(thread) char t_out[MAX_PATH];
typedef struct { char *key; char *val; } Ent;   /* val は UTF-8 */
static Ent *g_tr; static int g_ntr;
static char g_outpath[MAX_PATH];
static char g_subpath[MAX_PATH];

static char *read_all(const char *path, DWORD *size)
{
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    DWORD n, got = 0;
    char *b;
    if (h == INVALID_HANDLE_VALUE) return 0;
    n = GetFileSize(h, 0);
    b = malloc(n + 2);
    if (b && !ReadFile(h, b, n, &got, 0)) got = 0;
    CloseHandle(h);
    if (!b || got != n) { free(b); return 0; }
    b[n] = b[n + 1] = 0;
    *size = n;
    return b;
}

static FILETIME ftime(const char *path)
{
    WIN32_FILE_ATTRIBUTE_DATA a;
    FILETIME z = { 0, 0 };
    return GetFileAttributesExA(path, GetFileExInfoStandard, &a) ? a.ftLastWriteTime : z;
}

static int cmp_ent(const void *a, const void *b) { return strcmp(((const Ent *)a)->key, ((const Ent *)b)->key); }

/* text.txt: 「キー<TAB>訳」。# で始まる行と空行は飛ばす。訳の中の \n は改行 */
static void load_tr(char *buf)
{
    char *p = buf, *line;
    int cap = 4096;
    g_tr = malloc(sizeof(Ent) * cap);
    if (!memcmp(p, "\xEF\xBB\xBF", 3)) p += 3;
    while (*p) {
        char *tab, *e, *s, *d;
        line = p;
        while (*p && *p != '\n') p++;
        if (*p) *p++ = 0;
        e = line + strlen(line);
        if (e > line && e[-1] == '\r') *--e = 0;
        if (!*line || *line == '#') continue;
        tab = strchr(line, '\t');
        if (!tab) continue;
        *tab = 0;
        for (s = d = tab + 1; *s; s++) {
            if (s[0] == '\\' && s[1] == 'n') { *d++ = '\n'; s++; }
            else if (s[0] == '\\' && s[1] == 't') { *d++ = '\t'; s++; }
            else if (s[0] == '\\' && s[1] == '\\') { *d++ = '\\'; s++; }
            else *d++ = *s;
        }
        *d = 0;
        if (g_ntr == cap) { cap *= 2; g_tr = realloc(g_tr, sizeof(Ent) * cap); }
        g_tr[g_ntr].key = line; g_tr[g_ntr].val = tab + 1; g_ntr++;
    }
    qsort(g_tr, g_ntr, sizeof(Ent), cmp_ent);
}

static const char *find_tr(const char *key)
{
    Ent k, *r;
    k.key = (char *)key;
    r = g_ntr ? bsearch(&k, g_tr, g_ntr, sizeof(Ent), cmp_ent) : 0;
    return r ? r->val : 0;
}

/* src（codepage cp）を Shift_JIS にして out に足す */
static int to_sjis(const char *src, UINT cp, char *out, int room)
{
    int wn = MultiByteToWideChar(cp, 0, src, -1, 0, 0), n;
    WCHAR *w;
    if (wn <= 1) return 0;
    w = malloc(wn * sizeof(WCHAR));
    MultiByteToWideChar(cp, 0, src, -1, w, wn);
    n = WideCharToMultiByte(932, 0, w, wn - 1, out, room, 0, 0);
    free(w);
    return n;
}

/* 台詞（字幕に出る文）は、ゲームの字幕枠（約 700px、BIZ UDPゴシック 20px、字間 約 4px）より
   少し狭い幅で先に改行を入れておく。ゲームの折り返しは行頭禁則をしないので「。」だけの行ができるため */
#define WRAP_W 688
#define WRAP_SP 4
static HDC g_mdc;
static unsigned char *g_cw;   /* 字幅の控え（0 = 未計測） */
static int ch_w(WCHAR c)
{
    SIZE sz;
    if (!g_mdc) {
        HFONT f = CreateFontW(-20, 0, 0, 0, FW_NORMAL, 0, 0, 0, SHIFTJIS_CHARSET, 0, 0, ANTIALIASED_QUALITY, 2, L"BIZ UDPGothic");
        g_mdc = CreateCompatibleDC(0);
        SelectObject(g_mdc, f);
        g_cw = calloc(65536, 1);
    }
    if (!g_cw[c]) {
        if (!GetTextExtentPoint32W(g_mdc, &c, 1, &sz)) sz.cx = 20;
        g_cw[c] = (unsigned char)(sz.cx < 1 ? 1 : sz.cx > 250 ? 250 : sz.cx);
    }
    return g_cw[c];
}
static int is_speech(const char *k)
{
    if ((k[0] == 'V' || k[0] == 'B' || k[0] == 'A' || k[0] == 'C') && k[1] == '_') return 1;
    if (k[0] == 'K' && k[1] == 'a' && k[2] >= '0' && k[2] <= '9') return 1;
    if (!strncmp(k, "cylindre", 8)) return 1;
    if (k[0] == 'C' && k[1] >= '0' && k[1] <= '9') return 1;   /* ムービーの字幕 C1_Intro, C10_HansAnna */
    return 0;
}
static int alnum_w(WCHAR c) { return (c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || (c >= 0xFF10 && c <= 0xFF19); }
/* UTF-8 の文に、禁則を守った折り返し位置へ空白を入れた UTF-8 を返す（malloc。変える所が無ければ 0） */
static char *wrap_u8(const char *u8)
{
    static const WCHAR nostart[] = L"、。，．・：；？！?!ー―‐…‥ゝゞヽヾ々ぁぃぅぇぉっゃゅょゎァィゥェォッャュョヮヵヶ」』）】〉》］｝〕’”～).,:;";
    static const WCHAR noend[] = L"「『（【〈《［｛〔‘“(";
    int n = MultiByteToWideChar(CP_UTF8, 0, u8, -1, 0, 0), i, ls = 0, x = 0, o = 0, changed = 0, k;
    WCHAR *w, *ow;
    char *r;
    if (n <= 1) return 0;
    w = malloc(n * sizeof(WCHAR)); ow = malloc(n * 2 * sizeof(WCHAR));
    MultiByteToWideChar(CP_UTF8, 0, u8, -1, w, n);
    n--;
    for (i = 0; i < n; i++) {
        WCHAR c = w[i];
        int cw;
        if (c == L'\n') { memcpy(ow + o, w + ls, (i + 1 - ls) * sizeof(WCHAR)); o += i + 1 - ls; ls = i + 1; x = 0; continue; }
        cw = ch_w(c) + (i > ls ? WRAP_SP : 0);
        if (x + cw > WRAP_W && i > ls + 1) {
            int b = i;
            while (b > ls + 1 && (wcschr(nostart, w[b]) || wcschr(noend, w[b - 1]) || (alnum_w(w[b - 1]) && alnum_w(w[b])))) b--;
            if (b <= ls + 1) b = i;
            memcpy(ow + o, w + ls, (b - ls) * sizeof(WCHAR)); o += b - ls;
            /* ゲームの字幕は改行文字を無視し、はみ出す手前の最後の空白で折り返すので、空白を入れる */
            while (o > 0 && ow[o - 1] == L' ') o--;
            ow[o++] = L' ';
            ls = b;
            while (ls < i && w[ls] == L' ') ls++;
            if (w[ls] == L' ' && ls == i) { ls = i + 1; x = 0; changed = 1; continue; }
            for (x = 0, k = ls; k < i; k++) x += ch_w(w[k]) + (k > ls ? WRAP_SP : 0);
            cw = ch_w(c) + (i > ls ? WRAP_SP : 0);
            changed = 1;
        }
        x += cw;
    }
    memcpy(ow + o, w + ls, (n - ls) * sizeof(WCHAR)); o += n - ls;
    ow[o] = 0;
    r = 0;
    if (changed) {
        int m = WideCharToMultiByte(CP_UTF8, 0, ow, -1, 0, 0, 0, 0);
        r = malloc(m);
        WideCharToMultiByte(CP_UTF8, 0, ow, -1, r, m, 0, 0);
    }
    free(w); free(ow);
    return r;
}
/* 台詞なら折り返してから Shift_JIS にする */
static int put_text(const char *key, const char *u8, char *out, int room)
{
    char *wr = is_speech(key) ? wrap_u8(u8) : 0;
    int n = to_sjis(wr ? wr : u8, CP_UTF8, out, room);
    free(wr);
    return n;
}

/* movies.txt: 「元のキー<TAB>開始<TAB>終了<TAB>訳」。長い字幕（手紙の朗読）を時間で分ける */
typedef struct { char *key; int s, e; char *val; } Mov;
static Mov *g_mov; static int g_nmov;
static void load_movies(char *buf)
{
    char *p = buf;
    int cap = 64;
    g_mov = malloc(sizeof(Mov) * cap);
    if (!memcmp(p, "\xEF\xBB\xBF", 3)) p += 3;
    while (*p) {
        char *line = p, *f[4], *e;
        int i;
        while (*p && *p != '\n') p++;
        if (*p) *p++ = 0;
        e = line + strlen(line);
        if (e > line && e[-1] == '\r') *--e = 0;
        if (!*line || *line == '#') continue;
        f[0] = line;
        for (i = 1; i < 4; i++) { f[i] = strchr(f[i - 1], '\t'); if (!f[i]) break; *f[i]++ = 0; }
        if (i < 4) continue;
        if (g_nmov == cap) { cap *= 2; g_mov = realloc(g_mov, sizeof(Mov) * cap); }
        g_mov[g_nmov].key = f[0]; g_mov[g_nmov].s = atoi(f[1]); g_mov[g_nmov].e = atoi(f[2]); g_mov[g_nmov].val = f[3];
        g_nmov++;
    }
}

/* Data\subtitle.dat（「ムービー;キー;開始;終了;」の行）の、movies.txt にあるキーの行を分けた行に置き換える */
static void build_subtitles(void)
{
    char src[MAX_PATH], *orig, *p, *out;
    DWORD sz, w;
    int o = 0, i;
    HANDLE h;
    sprintf(src, "%sData\\subtitle.dat", g_base);
    orig = read_all(src, &sz);
    if (!orig) { g_subpath[0] = 0; return; }
    out = malloc(sz + g_nmov * 128 + 16);
    for (p = orig; *p;) {
        char *line = p, key[128], mv[128];
        const char *k1, *k2;
        int len, hit = 0;
        while (*p && *p != '\n') p++;
        if (*p) p++;
        len = (int)(p - line);
        k1 = memchr(line, ';', len);
        k2 = k1 ? memchr(k1 + 1, ';', len - (int)(k1 + 1 - line)) : 0;
        if (k1 && k2 && k2 - k1 - 1 < 127 && k1 - line < 127) {
            memcpy(key, k1 + 1, k2 - k1 - 1); key[k2 - k1 - 1] = 0;
            memcpy(mv, line, k1 - line); mv[k1 - line] = 0;
            for (i = 0; i < g_nmov; i++) {
                if (strcmp(g_mov[i].key, key)) continue;
                o += sprintf(out + o, "%s;%s_jp%02d;%d;%d;\r\n", mv, key, ++hit, g_mov[i].s, g_mov[i].e);
            }
        }
        if (!hit) { memcpy(out + o, line, len); o += len; }
    }
    h = CreateFileA(g_subpath, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    if (h == INVALID_HANDLE_VALUE) g_subpath[0] = 0;
    else { WriteFile(h, out, o, &w, 0); CloseHandle(h); logf_("subtitle.dat built: %d split lines -> %s", g_nmov, g_subpath); }
    free(out); free(orig);
}

static int text_build(void)
{
    char src[MAX_PATH], trp[MAX_PATH], movp[MAX_PATH], *orig, *trbuf, *movbuf = 0, *out, *p, *end;
    DWORD osz, tsz;
    int o = 0, cap, nrep = 0;
    FILETIME a, b, c;
    HANDLE h;

    sprintf(src, "%sData\\string.dat", g_base);
    sprintf(trp, "%stext.txt", g_jpdir);
    sprintf(movp, "%smovies.txt", g_jpdir);

    /* 書き出し先: Syberia_JP\cache（書けなければ %TEMP%） */
    sprintf(g_outpath, "%scache", g_jpdir);
    CreateDirectoryA(g_outpath, 0);
    strcat(g_outpath, "\\string.dat");
    if (GetFileAttributesA(movp) != INVALID_FILE_ATTRIBUTES) {
        strcpy(g_subpath, g_outpath);
        strcpy(g_subpath + strlen(g_subpath) - 10, "subtitle.dat");
    }

    /* 訳ファイル・原文・DLL のどれよりも新しい書き出しが既にあれば作り直さない */
    a = ftime(src); b = ftime(trp);
    {
        char dll[MAX_PATH];
        GetModuleFileNameA(g_self, dll, MAX_PATH);
        c = ftime(dll);
    }
    {
        FILETIME x = ftime(g_outpath);
        FILETIME m = ftime(movp), y = ftime(g_subpath);
        if (b.dwLowDateTime | b.dwHighDateTime &&
            CompareFileTime(&x, &a) > 0 && CompareFileTime(&x, &b) > 0 && CompareFileTime(&x, &c) > 0 &&
            CompareFileTime(&x, &m) > 0 && (!g_subpath[0] || (y.dwLowDateTime | y.dwHighDateTime))) {
            logf_("string.dat cache is fresh");
            return 1;
        }
    }

    orig = read_all(src, &osz);
    trbuf = read_all(trp, &tsz);
    if (!orig || !trbuf) { logf_("read failed: %s %s", orig ? "" : src, trbuf ? "" : trp); free(orig); free(trbuf); return 0; }
    load_tr(trbuf);
    if (g_subpath[0]) {
        DWORD msz;
        movbuf = read_all(movp, &msz);
        if (movbuf) load_movies(movbuf);
        build_subtitles();
    }

    cap = osz * 3 + 65536;
    out = malloc(cap);
    p = orig; end = orig + osz;
    while (p < end) {
        const char *key = p, *val, *tr;
        size_t kl = strlen(key);
        p += kl + 1;
        if (p > end) break;
        val = p;
        p += strlen(val) + 1;
        if (o + (int)kl + 1 + 8192 > cap) { cap *= 2; out = realloc(out, cap); }
        memcpy(out + o, key, kl + 1); o += (int)kl + 1;
        if (!strcmp(key, "ID_Language")) { memcpy(out + o, "JP", 3); o += 3; continue; }
        tr = find_tr(key);
        if (tr) { o += put_text(key, tr, out + o, cap - o - 1); nrep++; }
        else o += to_sjis(val, 1252, out + o, cap - o - 1);   /* 訳のない英文（アクセント付きの人名など）も Shift_JIS に */
        out[o++] = 0;
        {   /* 分けた字幕のキーを元のキーのすぐ後ろに足す */
            int i, n = 0;
            for (i = 0; i < g_nmov; i++) {
                if (strcmp(g_mov[i].key, key)) continue;
                if (o + 512 + 4096 > cap) { cap *= 2; out = realloc(out, cap); }
                o += sprintf(out + o, "%s_jp%02d", key, ++n) + 1;
                o += put_text(key, g_mov[i].val, out + o, cap - o - 1);
                out[o++] = 0;
            }
        }
    }
    h = CreateFileA(g_outpath, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    if (h == INVALID_HANDLE_VALUE) {
        GetTempPathA(MAX_PATH, g_outpath);
        strcat(g_outpath, "Syberia_JP_string.dat");
        h = CreateFileA(g_outpath, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    }
    if (h == INVALID_HANDLE_VALUE) { free(out); free(orig); return 0; }
    {
        DWORD w;
        WriteFile(h, out, o, &w, 0);
        CloseHandle(h);
    }
    logf_("string.dat built: %d strings translated, %d bytes -> %s", nrep, o, g_outpath);
    free(out); free(orig);
    /* trbuf は g_tr が指しているので残す */
    return 1;
}

/* 文書の拡大画像 Textures\InGame\inventory_closeup_*.syj は Syberia_JP\docs\<名前>.txt があれば
   実行時に描き直したものを返す。docimg_make 自身が原画を CreateFileA で読むので再入を止める */

/* DllMain から: 訳ファイルがあるかだけ見る。組み立ては最初に string.dat が開かれた時（ローダーロックの外）に行う */
int text_init(void)
{
    char trp[MAX_PATH];
    sprintf(trp, "%stext.txt", g_jpdir);
    return GetFileAttributesA(trp) != INVALID_FILE_ATTRIBUTES;
}
static INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;
static int g_built;
static BOOL CALLBACK build_once(PINIT_ONCE o, PVOID p, PVOID *c)
{
    (void)o; (void)p; (void)c;
    t_busy = 1;   /* 組み立て中に原文を CreateFileA で読むので、振り替えを止める */
    g_built = text_build();
    t_busy = 0;
    if (!g_built) logf_("text_build failed: stay English");
    return TRUE;
}

const char *text_redirect(const char *rel)
{
    static const char pre[] = "Textures\\InGame\\";
    if (t_busy) return 0;
    if (!_stricmp(rel, "Data\\string.dat") || !_stricmp(rel, "Data\\subtitle.dat")) {
        InitOnceExecuteOnce(&g_once, build_once, 0, 0);
        if (!g_built) return 0;
    }
    if (!_stricmp(rel, "Data\\string.dat")) return g_outpath;
    if (!_stricmp(rel, "Data\\subtitle.dat")) return g_subpath[0] ? g_subpath : 0;
#ifdef SYBJP_TEST
    {   /* 試験: SYBJP_DOCSWAP=<文書名> で宿のロビーの背景をその文書の描き直し画像にする（ゲームが読めるか見る） */
        char v[100];
        if (!_strnicmp(rel, "Textures\\ValReceptionInn\\sc", 27) && strlen(rel) > 4 && !_stricmp(rel + strlen(rel) - 4, ".syj") && GetEnvironmentVariableA("SYBJP_DOCSWAP", v, sizeof v)) {
            char name[140], orig[MAX_PATH];
            const char *alt = 0;
            sprintf(name, "inventory_closeup_%s", v);
            sprintf(orig, "%sTextures\\InGame\\%s.syj", g_base, name);
            t_busy = 1;
            if (docimg_make(name, orig, t_out)) alt = t_out;
            t_busy = 0;
            logf_("DOCSWAP %s -> %s", rel, alt ? alt : "(none)");
            return alt;
        }
    }
#endif
    if (!t_busy &&!_strnicmp(rel, pre, sizeof pre - 1) && !_strnicmp(rel + sizeof pre - 1, "inventory_closeup_", 18)) {
        size_t n = strlen(rel), b = sizeof pre - 1;
        if (n > b + 4 && n - b < 200 && !_stricmp(rel + n - 4, ".syj")) {
            char name[200], orig[MAX_PATH];
            const char *alt = 0;
            memcpy(name, rel + b, n - b - 4); name[n - b - 4] = 0;
            _strlwr(name);
            sprintf(orig, "%s%s", g_base, rel);
            t_busy = 1;
            if (docimg_make(name, orig, t_out)) alt = t_out;
            t_busy = 0;
            return alt;
        }
    }
    if (!t_busy && !_strnicmp(rel, pre, sizeof pre - 1)) {
        char orig[MAX_PATH];
        const char *alt = 0;
        sprintf(orig, "%s%s", g_base, rel);
        t_busy = 1;
        if (tabimg_redirect(rel + sizeof pre - 1, orig, t_out)) alt = t_out;
        t_busy = 0;
        return alt;
    }
    return 0;
}
