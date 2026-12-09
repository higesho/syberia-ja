/* 手帳の見出しタブ（Textures\InGame\cal_*.tga）と携帯電話の宛先（cel_*.tga）を日本語で描き直す。
   Syberia2_JP\tabs.txt（UTF-8、「名前<TAB>日本語」）にある名前だけ。
   原画（透明な背景に英字）から、字の色・影（_on）・縁取り（_roll）の色と濃さを測り、
   同じ効果で日本語を描いた TGA を Syberia2_JP\cache に作る。原画のデータは配らない。 */
#include "syb2jp.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

typedef struct { char name[64]; WCHAR ja[64]; } Tab;
static Tab *g_tabs; static int g_ntabs, g_loaded;

static void load_tabs(void)
{
    char p[MAX_PATH], *buf, *s;
    HANDLE h; DWORD n, got = 0;
    g_loaded = 1;
    sprintf(p, "%stabs.txt", g_jpdir);
    h = CreateFileA(p, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    if (h == INVALID_HANDLE_VALUE) return;
    n = GetFileSize(h, 0);
    buf = malloc(n + 1);
    ReadFile(h, buf, n, &got, 0); CloseHandle(h);
    buf[got] = 0;
    g_tabs = calloc(256, sizeof(Tab));
    s = buf; if (!memcmp(s, "\xEF\xBB\xBF", 3)) s += 3;
    while (*s && g_ntabs < 256) {
        char *line = s, *tab, *e;
        while (*s && *s != '\n') s++;
        if (*s) *s++ = 0;
        e = line + strlen(line); if (e > line && e[-1] == '\r') e[-1] = 0;
        if (*line == '#' || !(tab = strchr(line, '\t'))) continue;
        *tab = 0;
        lstrcpynA(g_tabs[g_ntabs].name, line, 64); _strlwr(g_tabs[g_ntabs].name);
        MultiByteToWideChar(CP_UTF8, 0, tab + 1, -1, g_tabs[g_ntabs].ja, 64);
        g_ntabs++;
    }
    free(buf);
}

static const WCHAR *find_tab(const char *base)
{
    int i;
    for (i = 0; i < g_ntabs; i++) if (!strcmp(g_tabs[i].name, base)) return g_tabs[i].ja;
    return 0;
}

static FILETIME ft_(const char *p)
{
    WIN32_FILE_ATTRIBUTE_DATA a; FILETIME z = { 0, 0 };
    return GetFileAttributesExA(p, GetFileExInfoStandard, &a) ? a.ftLastWriteTime : z;
}

static int CALLBACK has_font_cb(const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD t, LPARAM p) { *(int *)p = 1; return 0; }
static const WCHAR *pick(const WCHAR *const *faces, int n)
{
    HDC dc = GetDC(0); int i;
    for (i = 0; i < n; i++) {
        LOGFONTW lf; int ok = 0;
        memset(&lf, 0, sizeof lf); lf.lfCharSet = SHIFTJIS_CHARSET;
        lstrcpynW(lf.lfFaceName, faces[i], LF_FACESIZE);
        EnumFontFamiliesExW(dc, &lf, has_font_cb, (LPARAM)&ok, 0);
        if (ok) { ReleaseDC(0, dc); return faces[i]; }
    }
    ReleaseDC(0, dc);
    return faces[n - 1];
}

/* 文字の形（0..255）を w*h で描く。幅 maxw・高さ maxh に収まる大きさに縮める */
static uint8_t *render_mask(const WCHAR *t, const WCHAR *face, int weight, int size, int w, int h, int x0, int cy, int maxw)
{
    HDC dc = CreateCompatibleDC(0);
    BITMAPINFO bi; uint32_t *dib; HBITMAP bm, ob; HFONT f = 0, of = 0;
    uint8_t *m = calloc(w * h, 1);
    int n = lstrlenW(t), x, y;
    SIZE sz;
    TEXTMETRICW tm;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&dib, 0, 0);
    ob = SelectObject(dc, bm);
    for (; size >= 8; size--) {
        if (f) { SelectObject(dc, of); DeleteObject(f); }
        f = CreateFontW(-size, 0, 0, 0, weight, 0, 0, 0, SHIFTJIS_CHARSET, OUT_TT_PRECIS, 0, ANTIALIASED_QUALITY, VARIABLE_PITCH, face);
        of = SelectObject(dc, f);
        GetTextExtentPoint32W(dc, t, n, &sz);
        if (sz.cx <= maxw) break;
    }
    GetTextMetricsW(dc, &tm);
    memset(dib, 0, w * h * 4);
    SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(255, 255, 255));
    /* 字の中心（内部リーディングを除いた em の中央）を cy に */
    TextOutW(dc, x0, cy - size / 2 - tm.tmInternalLeading, t, n);
    GdiFlush();
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) {
        uint32_t v = dib[y * w + x];
        m[y * w + x] = (uint8_t)(((v & 255) + ((v >> 8) & 255) + ((v >> 16) & 255)) / 3);
    }
    SelectObject(dc, of); DeleteObject(f);
    SelectObject(dc, ob); DeleteObject(bm); DeleteDC(dc);
    return m;
}

/* 半径 r の膨張（最大値） */
static uint8_t *dilate(const uint8_t *m, int w, int h, int r)
{
    uint8_t *o = malloc(w * h);
    int x, y, i, j;
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) {
        int mx = 0;
        for (j = -r; j <= r; j++) for (i = -r; i <= r; i++) {
            int xx = x + i, yy = y + j;
            if (xx < 0 || yy < 0 || xx >= w || yy >= h || i * i + j * j > r * r + r) continue;
            if (m[yy * w + xx] > mx) mx = m[yy * w + xx];
        }
        o[y * w + x] = (uint8_t)mx;
    }
    return o;
}

static void box_blur(uint8_t *m, int w, int h)
{
    uint8_t *t = malloc(w * h);
    int x, y, i, j;
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) {
        int s = 0, c = 0;
        for (j = -1; j <= 1; j++) for (i = -1; i <= 1; i++) {
            int xx = x + i, yy = y + j;
            if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
            s += m[yy * w + xx]; c++;
        }
        t[y * w + x] = (uint8_t)(s / c);
    }
    memcpy(m, t, w * h); free(t);
}

/* name（小文字・拡張子なし）のタブを作る */
static int tab_make(const char *name, const WCHAR *ja, const char *orig, char *out)
{
    static const WCHAR *hand[] = { L"UD デジタル 教科書体 NK-B", L"UD デジタル 教科書体 N-B", L"UD デジタル 教科書体 N-R", L"游教科書体", L"MS P明朝" };
    static const WCHAR *mono[] = { L"BIZ UDゴシック", L"BIZ UDGothic", L"MS ゴシック" };
    HANDLE hf; DWORD n, got = 0, wr;
    uint8_t *raw, *px, *mask = 0, *sh = 0;
    int w, h, x, y, i, top, bpp, idl, x0 = 9999, y0 = 9999, x1 = -1, y1 = -1, isphone = !strncmp(name, "cel_", 4);
    int has_on = strstr(name, "_on") != 0, has_roll = strstr(name, "_roll") != 0;
    double cs[3] = { 0 }, ss[3] = { 0 }, sa = 0; int cn = 0, sn = 0, maxl = -1;
    uint8_t core[3], shc[3]; double sha;
    char dll[MAX_PATH];
    FILETIME a = ft_(orig), b, c, d;
    sprintf(out, "%scache\\%s.tga", g_jpdir, name);
    {
        char tp[MAX_PATH]; sprintf(tp, "%stabs.txt", g_jpdir); b = ft_(tp);
    }
    GetModuleFileNameA(g_self, dll, MAX_PATH); c = ft_(dll); d = ft_(out);
    if (CompareFileTime(&d, &a) > 0 && CompareFileTime(&d, &b) > 0 && CompareFileTime(&d, &c) > 0) return 1;

    hf = CreateFileA(orig, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    if (hf == INVALID_HANDLE_VALUE) { logf_("tab: cannot open %s", orig); return 0; }
    n = GetFileSize(hf, 0); raw = malloc(n);
    ReadFile(hf, raw, n, &got, 0); CloseHandle(hf);
    if (got != n || n < 18 || raw[2] != 2 || raw[16] != 32) { logf_("tab: bad tga %s", orig); free(raw); return 0; }
    idl = raw[0]; w = raw[12] | raw[13] << 8; h = raw[14] | raw[15] << 8; bpp = 4;
    top = (raw[17] & 0x20) != 0;
    if ((DWORD)(18 + idl + w * h * bpp) > n) { free(raw); return 0; }
    px = raw + 18 + idl;
#define P(xx, yy) (px + ((top ? (yy) : h - 1 - (yy)) * w + (xx)) * 4)   /* BGRA、上から数えた行 */
    /* 字の範囲と、字の芯の色（不透明な画素のうち最も明るい群）・影の色 */
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) {
        uint8_t *q = P(x, y);
        if (q[3] > 40) { if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
        if (q[3] == 255) { int l = q[0] + q[1] * 2 + q[2]; if (l > maxl) maxl = l; }
    }
    if (x1 < 0) { free(raw); return 0; }
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) {
        uint8_t *q = P(x, y); int l = q[0] + q[1] * 2 + q[2];
        if (q[3] == 255 && l >= maxl - 40) { for (i = 0; i < 3; i++) cs[i] += q[i]; cn++; }
        else if (q[3] > 0 && l < maxl - 120) { for (i = 0; i < 3; i++) ss[i] += q[i]; sa += q[3]; sn++; }
    }
    for (i = 0; i < 3; i++) { core[i] = (uint8_t)(cs[i] / cn); shc[i] = sn ? (uint8_t)(ss[i] / sn) : 0; }
    sha = sn ? sa / sn / 255.0 : 0;
    /* 原画を消して日本語を描く */
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) { uint8_t *q = P(x, y); q[0] = q[1] = q[2] = q[3] = 0; }
    if (isphone)
        mask = render_mask(ja, pick(mono, 3), 400, 14, w, h, x0, (y0 + y1 + 1) / 2, w - x0 - 2);
    else
        mask = render_mask(ja, pick(hand, 5), 700, 17, w, h, x0 > 3 ? 3 : x0, (y0 + y1 + 1) / 2, w - 6);
    if (has_on || has_roll) {
        sh = dilate(mask, w, h, has_on ? 2 : 1);
        if (has_on) { box_blur(sh, w, h); box_blur(sh, w, h); }
    }
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) {
        uint8_t *q = P(x, y);
        double ca = mask[y * w + x] / 255.0, s2 = sh ? sh[y * w + x] / 255.0 * sha * (has_on ? 1.6 : 1.3) : 0, oa;
        if (s2 > 1) s2 = 1;
        oa = ca + s2 * (1 - ca);
        if (oa <= 0) continue;
        for (i = 0; i < 3; i++) q[i] = (uint8_t)((core[i] * ca + shc[i] * s2 * (1 - ca)) / oa + 0.5);
        q[3] = (uint8_t)(oa * 255 + 0.5);
    }
#undef P
    hf = CreateFileA(out, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    if (hf != INVALID_HANDLE_VALUE) { WriteFile(hf, raw, n, &wr, 0); CloseHandle(hf); }
    logf_("tab: made %s", name);
    free(raw); free(mask); free(sh);
    return hf != INVALID_HANDLE_VALUE;
}

/* Textures\InGame\cal_*.tga / cel_*.tga の差し替え先 */
int tabimg_redirect(const char *file, const char *orig, char *out)
{
    char base[64];
    const char *dot = strrchr(file, '.');
    const WCHAR *ja;
    size_t n;
    if (!dot || _stricmp(dot, ".tga") || (_strnicmp(file, "cal_", 4) && _strnicmp(file, "cel_", 4))) return 0;
    n = dot - file;
    if (n >= sizeof base) return 0;
    memcpy(base, file, n); base[n] = 0; _strlwr(base);
    if (!g_loaded) load_tabs();
    /* _on / _roll は元の名前の訳を使う */
    {
        char key[64]; char *s;
        strcpy(key, base);
        if ((s = strstr(key, "_on")) && !s[3]) *s = 0;
        if ((s = strstr(key, "_roll")) && !s[5]) *s = 0;
        ja = find_tab(key);
    }
    if (!ja || !*ja) { logf_("tab: no text for %s (%d tabs)", base, g_ntabs); return 0; }
    if (!orig) {   /* II: 原画はまとめファイルから取り出す */
        static char ob[MAX_PATH];
        if (!syb_extract(file, ob)) { logf_("tab: %s not in syb", file); return 0; }
        orig = ob;
    }
    return tab_make(base, ja, orig, out);
}
