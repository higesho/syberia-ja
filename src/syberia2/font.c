/* 字: エンジンの日本語モードは CreateFontA(字面名なし, SHIFTJIS_CHARSET) で TrueType の字を作る。
   字面名を補って、決まった字（BIZ UDPゴシック）で描かせる。 */
#include "syb2jp.h"
#include <string.h>
#include <stdlib.h>

static const char *g_face = "BIZ UDPGothic";
static HFONT (WINAPI *o_CreateFontA)(int, int, int, int, int, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, LPCSTR);
static HFONT WINAPI h_CreateFontA(int h, int w, int esc, int ori, int wt, DWORD it, DWORD ul, DWORD so, DWORD cs,
                                  DWORD op, DWORD cp, DWORD q, DWORD pf, LPCSTR face)
{
    HFONT f;
    if (cs == SHIFTJIS_CHARSET && (!face || !*face)) face = g_face;
    f = o_CreateFontA(h, w, esc, ori, wt, it, ul, so, cs, op, cp, q, pf, face);
    logf_("CreateFontA h=%d wt=%d cs=%u q=%u pf=%u face=%s -> %p", h, wt, cs, q, pf, face ? face : "(null)", f);
    return f;
}

#ifdef SYB2JP_TEST
/* 試験: 測った文字列と描いた文字列を記録する（改行の位置を調べる） */
static void logs(const char *tag, LPCSTR s, int n, int v)
{
    char b[600];
    int k;
    if (n < 0 || n > 500) n = n < 0 ? 0 : 500;
    memcpy(b, s, n); b[n] = 0;
    for (k = 0; k < n; k++) if (b[k] == '\n' || b[k] == '\r') b[k] = '|';
    logf_("%s %d [%s] %d", tag, n, b, v);
}
static BOOL (WINAPI *o_GTEP)(HDC, LPCSTR, int, LPSIZE);
static BOOL WINAPI h_GTEP(HDC dc, LPCSTR s, int n, LPSIZE sz)
{
    BOOL r = o_GTEP(dc, s, n, sz);
    if (getenv("SYB2JP_TXLOG")) logs("GTE", s, n, sz->cx);
    return r;
}
static BOOL (WINAPI *o_ETO)(HDC, int, int, UINT, const RECT *, LPCSTR, UINT, const INT *);
static BOOL WINAPI h_ETO(HDC dc, int x, int y, UINT o, const RECT *rc, LPCSTR s, UINT n, const INT *dx)
{
    if (getenv("SYB2JP_TXLOG")) logs("ETO", s, (int)n, x * 10000 + y);
    return o_ETO(dc, x, y, o, rc, s, n, dx);
}
#endif

void font_init(void)
{
    o_CreateFontA = api_hook("gdi32.dll", "CreateFontA", h_CreateFontA);
#ifdef SYB2JP_TEST
    o_GTEP = api_hook("gdi32.dll", "GetTextExtentPoint32A", h_GTEP);
    o_ETO = api_hook("gdi32.dll", "ExtTextOutA", h_ETO);
#endif
}
