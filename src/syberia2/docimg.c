/* 文書画像の日本語化（実行時に作る。配布物に原画は入れない）
   Textures\InGame\<名前>.syj（先頭 10 バイトを除いた JPEG）を読む時、Syberia2_JP\docs\<名前>.txt があれば
   元画像の指定領域の英字を消し、日本語を描いた画像を Syberia2_JP\cache\<名前>.syj に作って読ませる。
   docs の書式:
     @region x0 y0 x1 y1 | 書体 | 揃え [| size=NN] [| color=RRGGBB] [| erase=0] [| k=NN] [| th=NN] [| lh=1.5]
     本文（空行で段落を分ける。行の中の改行は「\n」でも書ける）
   書体: hand / serif / sans / type / title。字はユーザーの PC の日本語フォントを使う。 */
#define COBJMACROS
#include "syb2jp.h"
#include <wincodec.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

static const uint8_t k_jfif[10] = { 0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10, 0x4A, 0x46, 0x49, 0x46 };

/* ---- 読み書き ---- */
static uint8_t *file_read(const char *p, DWORD *n)
{
    HANDLE h = CreateFileA(p, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
    uint8_t *b; DWORD got = 0;
    if (h == INVALID_HANDLE_VALUE) return 0;
    *n = GetFileSize(h, 0);
    b = malloc(*n + 16);
    if (b) ReadFile(h, b, *n, &got, 0);
    CloseHandle(h);
    if (!b || got != *n) { free(b); return 0; }
    return b;
}
static int file_write(const char *p, const void *b, DWORD n)
{
    HANDLE h = CreateFileA(p, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    DWORD w = 0;
    if (h == INVALID_HANDLE_VALUE) return 0;
    WriteFile(h, b, n, &w, 0);
    CloseHandle(h);
    return w == n;
}
static int newer(const char *a, const char *b)   /* a が b より新しい（b が無ければ真） */
{
    WIN32_FILE_ATTRIBUTE_DATA x, y;
    if (!GetFileAttributesExA(b, GetFileExInfoStandard, &y)) return 1;
    if (!GetFileAttributesExA(a, GetFileExInfoStandard, &x)) return 0;
    return CompareFileTime(&x.ftLastWriteTime, &y.ftLastWriteTime) > 0;
}

/* ---- WIC ---- */
static IWICImagingFactory *g_wic;
static int wic_init(void)
{
    if (g_wic) return 1;
    CoInitializeEx(0, COINIT_MULTITHREADED);
    if (FAILED(CoCreateInstance(&CLSID_WICImagingFactory, 0, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&g_wic))) {
        /* 古い WIC */
        static const GUID clsid1 = { 0xcacaf262, 0x9370, 0x4615, { 0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a } };
        if (FAILED(CoCreateInstance(&clsid1, 0, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&g_wic))) return 0;
    }
    return 1;
}

/* JPEG（先頭込み）→ BGRA */
static uint8_t *decode(const uint8_t *jpg, DWORD n, int *w, int *h)
{
    IWICStream *st = 0; IWICBitmapDecoder *dec = 0; IWICBitmapFrameDecode *fr = 0; IWICFormatConverter *cv = 0;
    uint8_t *px = 0; UINT W, H;
    if (FAILED(IWICImagingFactory_CreateStream(g_wic, &st))) return 0;
    if (FAILED(IWICStream_InitializeFromMemory(st, (BYTE *)jpg, n))) goto out;
    if (FAILED(IWICImagingFactory_CreateDecoderFromStream(g_wic, (IStream *)st, 0, WICDecodeMetadataCacheOnDemand, &dec))) goto out;
    if (FAILED(IWICBitmapDecoder_GetFrame(dec, 0, &fr))) goto out;
    if (FAILED(IWICImagingFactory_CreateFormatConverter(g_wic, &cv))) goto out;
    if (FAILED(IWICFormatConverter_Initialize(cv, (IWICBitmapSource *)fr, &GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, 0, 0, WICBitmapPaletteTypeCustom))) goto out;
    IWICFormatConverter_GetSize(cv, &W, &H);
    px = malloc(W * H * 4);
    if (FAILED(IWICFormatConverter_CopyPixels(cv, 0, W * 4, W * H * 4, px))) { free(px); px = 0; goto out; }
    *w = W; *h = H;
out:
    if (cv) IWICFormatConverter_Release(cv);
    if (fr) IWICBitmapFrameDecode_Release(fr);
    if (dec) IWICBitmapDecoder_Release(dec);
    if (st) IWICStream_Release(st);
    return px;
}

/* BGRA → JPEG（先頭込み）。HGLOBAL の中身を返す */
static uint8_t *encode(const uint8_t *px, int w, int h, DWORD *outn)
{
    IStream *st = 0; IWICBitmapEncoder *enc = 0; IWICBitmapFrameEncode *fr = 0; IPropertyBag2 *pb = 0;
    uint8_t *bgr = 0, *res = 0;
    HGLOBAL hg; STATSTG ss; WICPixelFormatGUID fmt = GUID_WICPixelFormat24bppBGR;
    int x, y;
    if (FAILED(CreateStreamOnHGlobal(0, TRUE, &st))) return 0;
    if (FAILED(IWICImagingFactory_CreateEncoder(g_wic, &GUID_ContainerFormatJpeg, 0, &enc))) goto out;
    if (FAILED(IWICBitmapEncoder_Initialize(enc, st, WICBitmapEncoderNoCache))) goto out;
    if (FAILED(IWICBitmapEncoder_CreateNewFrame(enc, &fr, &pb))) goto out;
    {
        PROPBAG2 opt; VARIANT v;
        memset(&opt, 0, sizeof opt); opt.pstrName = L"ImageQuality";
        VariantInit(&v); v.vt = VT_R4; v.fltVal = 0.93f;
        IPropertyBag2_Write(pb, 1, &opt, &v);
    }
    if (FAILED(IWICBitmapFrameEncode_Initialize(fr, pb))) goto out;
    IWICBitmapFrameEncode_SetSize(fr, w, h);
    IWICBitmapFrameEncode_SetResolution(fr, 150, 150);
    IWICBitmapFrameEncode_SetPixelFormat(fr, &fmt);
    bgr = malloc(w * h * 3);
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) memcpy(bgr + (y * w + x) * 3, px + (y * w + x) * 4, 3);
    if (FAILED(IWICBitmapFrameEncode_WritePixels(fr, h, w * 3, w * h * 3, bgr))) goto out;
    if (FAILED(IWICBitmapFrameEncode_Commit(fr))) goto out;
    if (FAILED(IWICBitmapEncoder_Commit(enc))) goto out;
    if (FAILED(GetHGlobalFromStream(st, &hg))) goto out;
    IStream_Stat(st, &ss, STATFLAG_NONAME);
    *outn = (DWORD)ss.cbSize.QuadPart;
    res = malloc(*outn);
    memcpy(res, GlobalLock(hg), *outn);
    GlobalUnlock(hg);
out:
    free(bgr);
    if (pb) IPropertyBag2_Release(pb);
    if (fr) IWICBitmapFrameEncode_Release(fr);
    if (enc) IWICBitmapEncoder_Release(enc);
    if (st) IStream_Release(st);
    return res;
}

/* ---- 英字を消す: クロージングで字を見つけ、周りの紙の色で埋め、紙の粒子を足す ---- */
static uint32_t g_rng = 12345;
static float frand(void) { g_rng = g_rng * 1103515245u + 12345u; return ((g_rng >> 8) & 0xFFFF) / 65536.0f; }
static float grand(void) { return (frand() + frand() + frand() + frand() - 2.0f) * 1.732f; }

typedef struct { int x0, y0, x1, y1; } Rc;

/* 領域 r（画像内）の字を消し、字の色（BGR）を返す */
/* 字の場所 m（w*h）のうち、内側の矩形 (ix0,iy0)-(ix1,iy1) にかかる連結成分だけを残す
   （領域の枠からはみ出した英字の端も消え、枠の外の絵は消えない） */
static void keep_touching(uint8_t *m, int w, int h, int ix0, int iy0, int ix1, int iy1)
{
    /* 内側の字はすべて消す。枠の外（余白 pad の帯）の字は、内側の字に接していて小さい（48px 以内）塊だけ消す
       （枠で切れた字の端）。罫線・ページの縁・絵の輪郭のような長い塊は残す */
#define INSIDE(xx, yy) ((xx) >= ix0 && (xx) < ix1 && (yy) >= iy0 && (yy) < iy1)
    int n = w * h, *st = malloc(sizeof(int) * n), *comp = malloc(sizeof(int) * n), i;
    uint8_t *seen = calloc(n, 1), *keep = calloc(n, 1);
    for (i = 0; i < n; i++) if (m[i] && INSIDE(i % w, i / w)) keep[i] = 1;
    for (i = 0; i < n; i++) {
        int sp = 0, nc = 0, touch = 0, k, bx0 = w, by0 = h, bx1 = -1, by1 = -1;
        if (!m[i] || seen[i] || keep[i]) continue;
        seen[i] = 1; st[sp++] = i;
        while (sp) {
            int q = st[--sp], qx = q % w, qy = q / w, dx, dy;
            comp[nc++] = q;
            if (qx < bx0) bx0 = qx; if (qx > bx1) bx1 = qx; if (qy < by0) by0 = qy; if (qy > by1) by1 = qy;
            for (dy = -1; dy <= 1; dy++) for (dx = -1; dx <= 1; dx++) {
                int xx = qx + dx, yy = qy + dy, k2;
                if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
                k2 = yy * w + xx;
                if (!m[k2]) continue;
                if (INSIDE(xx, yy)) { touch = 1; continue; }
                if (!seen[k2]) { seen[k2] = 1; st[sp++] = k2; }
            }
        }
        if (touch && bx1 - bx0 < 48 && by1 - by0 < 48)
            for (k = 0; k < nc; k++) keep[comp[k]] = 1;
    }
#undef INSIDE
    memcpy(m, keep, n);
    free(st); free(comp); free(seen); free(keep);
}

/* mode: 0 = 暗い字、1 = 暗い字と明るい縁（浮き彫り）、2 = 明るい字（暗い縁取りの色を ink2 に） */
static void erase_region(uint8_t *px, int W, int H, Rc r0, int pad, int k, int th, uint8_t ink[3], int doerase, int mode, uint8_t ink2[3])
{
    Rc r = r0;
    int w, h, x, y, c, i, j, rad = k / 2, ix0, iy0, ix1, iy1;
    r.x0 -= pad; r.y0 -= pad; r.x1 += pad; r.y1 += pad;
    if (r.x0 < 0) r.x0 = 0; if (r.y0 < 0) r.y0 = 0; if (r.x1 > W) r.x1 = W; if (r.y1 > H) r.y1 = H;
    w = r.x1 - r.x0; h = r.y1 - r.y0;
    ix0 = r0.x0 - r.x0; iy0 = r0.y0 - r.y0; ix1 = r0.x1 - r.x0; iy1 = r0.y1 - r.y0;
    {
    int n = w * h;
    uint8_t *src = malloc(n * 3), *dil = malloc(n * 3), *clo = malloc(n * 3), *opn = 0, *m = calloc(n, 1), *m2 = calloc(n, 1);
    double dsum[3] = { 0, 0, 0 }; int dcnt = 0;
    float *fill;
    double isum[3] = { 0, 0, 0 }; int icnt = 0;
    char *se = malloc(k * k);
    for (j = 0; j < k; j++) for (i = 0; i < k; i++) {
        float dx = (i - rad) / (rad + 0.5f), dy = (j - rad) / (rad + 0.5f);
        se[j * k + i] = dx * dx + dy * dy <= 1.0f;
    }
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) for (c = 0; c < 3; c++)
        src[(y * w + x) * 3 + c] = px[((r.y0 + y) * W + r.x0 + x) * 4 + c];
    /* 膨張（最大）→ 収縮（最小） */
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) for (c = 0; c < 3; c++) {
        int mx = 0;
        for (j = -rad; j <= rad; j++) for (i = -rad; i <= rad; i++) {
            int xx = x + i, yy = y + j, v;
            if (!se[(j + rad) * k + i + rad]) continue;
            if (xx < 0) xx = 0; if (xx >= w) xx = w - 1; if (yy < 0) yy = 0; if (yy >= h) yy = h - 1;
            v = src[(yy * w + xx) * 3 + c]; if (v > mx) mx = v;
        }
        dil[(y * w + x) * 3 + c] = (uint8_t)mx;
    }
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) for (c = 0; c < 3; c++) {
        int mn = 255;
        for (j = -rad; j <= rad; j++) for (i = -rad; i <= rad; i++) {
            int xx = x + i, yy = y + j, v;
            if (!se[(j + rad) * k + i + rad]) continue;
            if (xx < 0) xx = 0; if (xx >= w) xx = w - 1; if (yy < 0) yy = 0; if (yy >= h) yy = h - 1;
            v = dil[(yy * w + xx) * 3 + c]; if (v < mn) mn = v;
        }
        clo[(y * w + x) * 3 + c] = (uint8_t)mn;
    }
    /* 明るい字: オープニング（収縮→膨張）。dil を作業用に使う */
    if (mode) {
        opn = malloc(n * 3);
        for (y = 0; y < h; y++) for (x = 0; x < w; x++) for (c = 0; c < 3; c++) {
            int mn = 255;
            for (j = -rad; j <= rad; j++) for (i = -rad; i <= rad; i++) {
                int xx = x + i, yy = y + j, v;
                if (!se[(j + rad) * k + i + rad]) continue;
                if (xx < 0) xx = 0; if (xx >= w) xx = w - 1; if (yy < 0) yy = 0; if (yy >= h) yy = h - 1;
                v = src[(yy * w + xx) * 3 + c]; if (v < mn) mn = v;
            }
            dil[(y * w + x) * 3 + c] = (uint8_t)mn;
        }
        for (y = 0; y < h; y++) for (x = 0; x < w; x++) for (c = 0; c < 3; c++) {
            int mx = 0;
            for (j = -rad; j <= rad; j++) for (i = -rad; i <= rad; i++) {
                int xx = x + i, yy = y + j, v;
                if (!se[(j + rad) * k + i + rad]) continue;
                if (xx < 0) xx = 0; if (xx >= w) xx = w - 1; if (yy < 0) yy = 0; if (yy >= h) yy = h - 1;
                v = dil[(yy * w + xx) * 3 + c]; if (v > mx) mx = v;
            }
            opn[(y * w + x) * 3 + c] = (uint8_t)mx;
        }
    }
    /* 字の場所（暗い差・明るい差が th 以上）と字の色（差の大きい芯の平均） */
    for (i = 0; i < n; i++) {
        int d = 0, dl = 0, ix = i % w, iy = i / w, in = ix >= ix0 && ix < ix1 && iy >= iy0 && iy < iy1;
        for (c = 0; c < 3; c++) { int e = clo[i * 3 + c] - src[i * 3 + c]; if (e > d) d = e; }
        if (opn) for (c = 0; c < 3; c++) { int e = src[i * 3 + c] - opn[i * 3 + c]; if (e > dl) dl = e; }
        if (d > th || dl > th) m[i] = 1;
        if (mode == 2) {
            if (dl > th * 3 && in) { for (c = 0; c < 3; c++) isum[c] += src[i * 3 + c]; icnt++; }
            if (d > th * 3 && in) { for (c = 0; c < 3; c++) dsum[c] += src[i * 3 + c]; dcnt++; }
        } else if (d > th * 3 && in) { for (c = 0; c < 3; c++) isum[c] += src[i * 3 + c]; icnt++; }
    }
    if (ink2) {
        if (dcnt) for (c = 0; c < 3; c++) ink2[c] = (uint8_t)(dsum[c] / dcnt);
        else ink2[0] = ink2[1] = ink2[2] = 10;
    }
    if (pad > 0) keep_touching(m, w, h, ix0, iy0, ix1, iy1);
    if (icnt) for (c = 0; c < 3; c++) ink[c] = (uint8_t)(isum[c] / icnt);
    else ink[0] = ink[1] = ink[2] = 40;
    if (!doerase) goto done;
    /* 字の場所を 2px 太らせる */
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) {
        int on = 0;
        for (j = -2; j <= 2 && !on; j++) for (i = -2; i <= 2; i++) {
            int xx = x + i, yy = y + j;
            if (xx >= 0 && xx < w && yy >= 0 && yy < h && m[yy * w + xx]) { on = 1; break; }
        }
        m2[y * w + x] = (uint8_t)on;
    }
    /* 周りの紙の色で埋める: 字でない画素だけの平均（積分画像で半径 2,4,8,..） */
    fill = malloc(sizeof(float) * n * 3);
    {
        double *I = malloc(sizeof(double) * (w + 1) * (h + 1) * 4);
        uint8_t *done = malloc(n);
        int rr, sd_n = 0;
        double sd_s = 0;
        uint8_t *src_ok = malloc(n);
        /* 埋める色の元にする画素: 字でなく、紙の明るさから大きく外れない（ページの縁・影・絵を拾わない） */
        {
            int hist[256] = { 0 }, cnt = 0, acc = 0, nn = 0; double sm = 0, paper;
            for (y = iy0; y < iy1; y++) for (x = ix0; x < ix1; x++) {
                const uint8_t *q = src + (y * w + x) * 3;
                if (!m2[y * w + x]) { hist[(q[0] + q[1] * 2 + q[2]) / 4]++; cnt++; }
            }
            for (j = 255; j >= 0 && acc < cnt / 2; j--) { acc += hist[j]; sm += (double)hist[j] * j; nn += hist[j]; }
            paper = nn ? sm / nn : 128;
            for (i = 0; i < n; i++) {
                const uint8_t *q = src + i * 3;
                int l = (q[0] + q[1] * 2 + q[2]) / 4;
                src_ok[i] = !m2[i] && (mode == 2 || l > paper - 45);
            }
        }
#define IX(xx, yy) (((yy) * (w + 1) + (xx)) * 4)
        memset(I, 0, sizeof(double) * (w + 1) * 4);
        for (y = 0; y < h; y++) {
            double row[4] = { 0, 0, 0, 0 };
            I[IX(0, y + 1)] = I[IX(0, y + 1) + 1] = I[IX(0, y + 1) + 2] = I[IX(0, y + 1) + 3] = 0;
            for (x = 0; x < w; x++) {
                int kn = src_ok[y * w + x];
                for (c = 0; c < 3; c++) row[c] += kn ? src[(y * w + x) * 3 + c] : 0;
                row[3] += kn;
                for (c = 0; c < 4; c++) I[IX(x + 1, y + 1) + c] = I[IX(x + 1, y) + c] + row[c];
            }
        }
        for (i = 0; i < n; i++) done[i] = !m2[i];
        /* まず上下左右の一番近い紙の画素を距離の逆数で混ぜる（紙の明るさの傾きを保つ） */
        for (y = 0; y < h; y++) for (x = 0; x < w; x++) {
            static const int dxy[4][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };
            double acc[3] = { 0, 0, 0 }, ws = 0;
            int d4, got = 0;
            if (done[y * w + x]) continue;
            for (d4 = 0; d4 < 4; d4++) {
                int xx = x, yy = y, dist;
                for (dist = 1; dist <= 96; dist++) {
                    xx += dxy[d4][0]; yy += dxy[d4][1];
                    if (xx < 0 || yy < 0 || xx >= w || yy >= h) break;
                    if (src_ok[yy * w + xx]) {
                        /* 1 画素だけだと粒子を拾うので 3 画素の平均 */
                        double wt = 1.0 / (dist * dist);
                        int t, cnt = 0; double v[3] = { 0, 0, 0 };
                        for (t = 0; t < 3; t++) {
                            int x2 = xx + dxy[d4][0] * t, y2 = yy + dxy[d4][1] * t;
                            if (x2 < 0 || y2 < 0 || x2 >= w || y2 >= h || !src_ok[y2 * w + x2]) break;
                            for (c = 0; c < 3; c++) v[c] += src[(y2 * w + x2) * 3 + c];
                            cnt++;
                        }
                        for (c = 0; c < 3; c++) acc[c] += wt * v[c] / cnt;
                        ws += wt; got++;
                        break;
                    }
                }
            }
            if (got >= 2) {
                for (c = 0; c < 3; c++) fill[(y * w + x) * 3 + c] = (float)(acc[c] / ws);
                done[y * w + x] = 2;
            }
        }
        for (rr = 2; rr <= 128; rr *= 2) {
            for (y = 0; y < h; y++) for (x = 0; x < w; x++) {
                int a0, b0, a1, b1; double s[4];
                if (done[y * w + x]) continue;
                a0 = x - rr < 0 ? 0 : x - rr; b0 = y - rr < 0 ? 0 : y - rr;
                a1 = x + rr + 1 > w ? w : x + rr + 1; b1 = y + rr + 1 > h ? h : y + rr + 1;
                for (c = 0; c < 4; c++) s[c] = I[IX(a1, b1) + c] - I[IX(a0, b1) + c] - I[IX(a1, b0) + c] + I[IX(a0, b0) + c];
                if (s[3] < 0.08 * (a1 - a0) * (b1 - b0) || s[3] < 1) continue;
                for (c = 0; c < 3; c++) fill[(y * w + x) * 3 + c] = (float)(s[c] / s[3]);
                done[y * w + x] = 2;
            }
        }
        /* 紙の粒子の強さ: 字でない画素の、近傍平均からのずれ */
        for (y = 1; y < h - 1; y++) for (x = 1; x < w - 1; x++) {
            double a = 0;
            if (m2[y * w + x]) continue;
            for (j = -1; j <= 1; j++) for (i = -1; i <= 1; i++) a += src[((y + j) * w + x + i) * 3 + 1];
            a = src[(y * w + x) * 3 + 1] - a / 9;
            sd_s += a * a; sd_n++;
        }
        {
            float sd = sd_n ? (float)sqrt(sd_s / sd_n) * 1.1f : 2.0f;
            if (sd > 12) sd = 12;
            for (i = 0; i < n; i++) {
                float g;
                if (!m2[i]) continue;
                g = grand() * sd;
                for (c = 0; c < 3; c++) {
                    float v = (done[i] == 2 ? fill[i * 3 + c] : clo[i * 3 + c]) + g;
                    src[i * 3 + c] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
                }
            }
        }
        free(I); free(done); free(src_ok);
#undef IX
    }
    free(fill);
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) for (c = 0; c < 3; c++)
        px[((r.y0 + y) * W + r.x0 + x) * 4 + c] = src[(y * w + x) * 3 + c];
done:
    free(src); free(dil); free(clo); free(opn); free(m); free(m2); free(se);
    }
}

/* ---- 文字組み ---- */
typedef struct { const char *style; const WCHAR *faces[4]; int weight; } FontPick;
static const FontPick k_fonts[] = {
    { "hand",  { L"UD デジタル 教科書体 N-R", L"UD Digi Kyokasho N-R", L"游教科書体", L"MS 明朝" }, 400 },
    { "serif", { L"BIZ UDP明朝 Medium", L"BIZ UDPMincho Medium", L"游明朝", L"MS P明朝" }, 400 },
    { "sans",  { L"BIZ UDPゴシック", L"BIZ UDPGothic", L"游ゴシック", L"MS Pゴシック" }, 400 },
    { "type",  { L"BIZ UDゴシック", L"BIZ UDGothic", L"MS ゴシック", L"MS Gothic" }, 400 },
    { "title", { L"BIZ UDP明朝 Medium", L"BIZ UDPMincho Medium", L"游明朝", L"MS P明朝" }, 700 },
};
static int CALLBACK font_exists_cb(const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD t, LPARAM p) { *(int *)p = 1; return 0; }
static const WCHAR *pick_face(const char *style, int *weight)
{
    HDC dc = GetDC(0);
    int i, j;
    const FontPick *fp = &k_fonts[1];
    for (i = 0; i < sizeof k_fonts / sizeof k_fonts[0]; i++) if (!strcmp(k_fonts[i].style, style)) fp = &k_fonts[i];
    *weight = fp->weight;
    for (j = 0; j < 4; j++) {
        LOGFONTW lf; int ok = 0;
        memset(&lf, 0, sizeof lf); lf.lfCharSet = SHIFTJIS_CHARSET;
        lstrcpynW(lf.lfFaceName, fp->faces[j], LF_FACESIZE);
        EnumFontFamiliesExW(dc, &lf, font_exists_cb, (LPARAM)&ok, 0);
        if (ok) { ReleaseDC(0, dc); return fp->faces[j]; }
    }
    ReleaseDC(0, dc);
    return fp->faces[3];
}

/* 行頭に来てはいけない字・行末に来てはいけない字 */
static int no_start(WCHAR c) { return wcschr(L"、。，．・：；？！ー―…‥）」』】〕〉》’”ぁぃぅぇぉっゃゅょゎァィゥェォッャュョヮヵヶ々〻,.:;?!)]}%", c) != 0; }
static int no_end(WCHAR c) { return wcschr(L"（「『【〔〈《‘“([{", c) != 0; }
static int is_word(WCHAR c) { return (c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || c == L'\'' || c == L'-' || (c >= 0xC0 && c < 0x250); }

typedef struct { int start, len, end_para; } Line;

/* text を幅 maxw で行に分ける。lines の数を返す */
static int layout(HDC dc, const WCHAR *t, int n, int maxw, Line *lines, int maxl, int *adv)
{
    int i, nl = 0, ls = 0, lw = 0, lastbrk = -1;
    for (i = 0; i < n; i++) { SIZE s; GetTextExtentPoint32W(dc, t + i, 1, &s); adv[i] = s.cx; }
    for (i = 0; i <= n && nl < maxl; i++) {
        if (i == n || t[i] == L'\n') {
            lines[nl].start = ls; lines[nl].len = i - ls; lines[nl].end_para = 1; nl++;
            ls = i + 1; lw = 0; lastbrk = -1;
            continue;
        }
        /* i の前で折れるか */
        if (i > ls && !no_start(t[i]) && !no_end(t[i - 1]) && !(is_word(t[i]) && is_word(t[i - 1])) && t[i] != L' ')
            lastbrk = i;
        if (t[i] == L' ' && i > ls) lastbrk = i;
        lw += adv[i];
        if (lw > maxw && i > ls) {
            int b = lastbrk > ls ? lastbrk : i;
            lines[nl].start = ls; lines[nl].len = b - ls; lines[nl].end_para = 0; nl++;
            while (b < n && t[b] == L' ') b++;
            ls = b; i = b - 1; lw = 0; lastbrk = -1;
        }
    }
    return nl;
}

typedef struct {
    Rc r; char style[16], align[16];
    int size, color, has_color, erase, k, th, pad, grow, mode, snap; float lh;
    uint8_t ink2[3];   /* 明るい字の縁取りの色 */
    WCHAR *text; int tlen;
    int wmax;   /* 右の空いた紙まで含めた幅（短い行を折り返さないために使う） */
} Region;

/* 領域に文字を描く */
static void draw_region(uint8_t *px, int W, int H, Region *g, const uint8_t ink[3])
{
    int w = g->r.x1 - g->r.x0, h = g->r.y1 - g->r.y0, size, weight, x, y, i, bw = g->wmax > w ? g->wmax : w;
    const WCHAR *face = pick_face(g->style, &weight);
    HDC dc = CreateCompatibleDC(0);
    BITMAPINFO bi; uint32_t *dib; HBITMAP bm, ob;
    Line lines[256]; int *adv = malloc(sizeof(int) * (g->tlen + 1)), nl = 0, lh = 0, pass = 0, first_fit = 0;
    HFONT f = 0, of;
    uint8_t col[3];
    if (g->has_color) { col[0] = g->color & 255; col[1] = (g->color >> 8) & 255; col[2] = (g->color >> 16) & 255; }
    else memcpy(col, ink, 3);
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = bw; bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&dib, 0, 0);
    ob = SelectObject(dc, bm);
    /* 大きめから縮めて収まる大きさを探す */
    for (size = g->size; size >= 8; size--) {
        w = g->r.x1 - g->r.x0;
        if (f) { SelectObject(dc, of); DeleteObject(f); }
        f = CreateFontW(-size, 0, 0, 0, weight, 0, 0, 0, SHIFTJIS_CHARSET, OUT_TT_PRECIS, 0, ANTIALIASED_QUALITY, VARIABLE_PITCH, face);
        of = SelectObject(dc, f);
        nl = layout(dc, g->text, g->tlen, w, lines, 256, adv);
        lh = (int)(size * g->lh + 0.5f);
        /* 折り返しが出る時、右の空いた紙まで広げれば段落がどれも 1 行に収まるなら広げる */
        if (bw > w) {
            int np = 0, k;
            for (k = 0; k < nl; k++) np += lines[k].end_para;
            if (nl > np) {
                int nl2 = layout(dc, g->text, g->tlen, bw, lines, 256, adv);
                if (nl2 == np) { nl = nl2; w = bw; }
                else nl = layout(dc, g->text, g->tlen, w, lines, 256, adv);
            }
        }
        if (nl * lh - (lh - size) <= h + 1) {
            /* 収まった。見出し（title・中央揃え）は折り返さない大きさを、本文は最終行が 1〜2 字だけにならない
               大きさを、少し縮めて探す（見つからなければ最初に収まった大きさ） */
            int np = 0, orphan = 0, k, head = !strcmp(g->style, "title") || !strcmp(g->align, "center");
            for (k = 0; k < nl; k++) {
                np += lines[k].end_para;
                if (lines[k].end_para && lines[k].len <= 2 && k > 0 && !lines[k - 1].end_para) orphan = 1;
            }
            if (!first_fit) first_fit = size;
            if (pass == 0 && ((head && nl > np && size * 10 > g->size * 6) || (orphan && size * 100 > g->size * 85)))
                continue;
            break;
        }
    }
    if (pass == 0 && size < 8 && first_fit) {
        /* 条件を満たす大きさがなかった: 最初に収まった大きさで組み直す */
        size = first_fit;
        if (f) { SelectObject(dc, of); DeleteObject(f); }
        f = CreateFontW(-size, 0, 0, 0, weight, 0, 0, 0, SHIFTJIS_CHARSET, OUT_TT_PRECIS, 0, ANTIALIASED_QUALITY, VARIABLE_PITCH, face);
        of = SelectObject(dc, f);
        w = g->r.x1 - g->r.x0;
        nl = layout(dc, g->text, g->tlen, w, lines, 256, adv);
        lh = (int)(size * g->lh + 0.5f);
        if (bw > w) {
            int np = 0, k;
            for (k = 0; k < nl; k++) np += lines[k].end_para;
            if (nl > np) {
                int nl2 = layout(dc, g->text, g->tlen, bw, lines, 256, adv);
                if (nl2 == np) { nl = nl2; w = bw; }
                else nl = layout(dc, g->text, g->tlen, w, lines, 256, adv);
            }
        }
    }
    memset(dib, 0, bw * h * 4);
    SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(255, 255, 255));
    {
        int total = nl * lh - (lh - size), top = 0;
        if (!strcmp(g->align, "center") && g->tlen < 40 && nl == 1) top = (h - total) / 2;   /* 1 行の見出しは上下中央 */
        for (i = 0; i < nl; i++) {
            Line *L = &lines[i];
            int lw = 0, k, xx, gap = 0, extra = 0, nchar = L->len;
            for (k = 0; k < L->len; k++) lw += adv[L->start + k];
            if (!strcmp(g->align, "center")) xx = (w - lw) / 2;
            else if (!strcmp(g->align, "right")) xx = w - lw;
            else xx = 0;
            if (!strcmp(g->align, "justify") && !L->end_para && nchar > 1 && lw < w) { gap = (w - lw) / (nchar - 1); extra = (w - lw) % (nchar - 1); }
            for (k = 0; k < L->len; k++) {
                TextOutW(dc, xx, top + i * lh, g->text + L->start + k, 1);
                xx += adv[L->start + k] + gap + (k < extra ? 1 : 0);
            }
        }
    }
    GdiFlush();
    {
        uint8_t *al = malloc(bw * h);
        for (i = 0; i < bw * h; i++) { uint32_t v = dib[i]; al[i] = (uint8_t)(((v & 255) + ((v >> 8) & 255) + ((v >> 16) & 255)) / 3); }
        /* 明るい字は原画と同じく暗い縁取りを付ける（1px 膨らませた形を先に描く） */
        if (g->mode == 2) for (y = 0; y < h; y++) for (x = 0; x < bw; x++) {
            int a = 0, dx, dy, c;
            uint8_t *p;
            for (dy = -1; dy <= 1; dy++) for (dx = -1; dx <= 1; dx++) {
                int xx = x + dx, yy = y + dy;
                if (xx >= 0 && yy >= 0 && xx < bw && yy < h && al[yy * bw + xx] > a) a = al[yy * bw + xx];
            }
            if (!a || g->r.x0 + x >= W) continue;
            p = px + ((g->r.y0 + y) * W + g->r.x0 + x) * 4;
            for (c = 0; c < 3; c++) p[c] = (uint8_t)((p[c] * (255 - a) + g->ink2[c] * a) / 255);
        }
        for (y = 0; y < h; y++) for (x = 0; x < bw; x++) {
            int a = al[y * bw + x], c;
            uint8_t *p;
            if (!a || g->r.x0 + x >= W) continue;
            p = px + ((g->r.y0 + y) * W + g->r.x0 + x) * 4;
            for (c = 0; c < 3; c++) p[c] = (uint8_t)((p[c] * (255 - a) + col[c] * a) / 255);
        }
        free(al);
    }
    SelectObject(dc, ob); DeleteObject(bm);
    if (f) { SelectObject(dc, of); DeleteObject(f); }
    DeleteDC(dc);
    free(adv);
}

/* docs ファイルを読む */
static int parse_docs(char *buf, Region *rg, int maxr)
{
    int nr = 0;
    char *p = buf, *line;
    WCHAR *acc = 0; int alen = 0, acap = 0, blank = 0;
    if (!memcmp(p, "\xEF\xBB\xBF", 3)) p += 3;
    for (;;) {
        char *e;
        int eof = !*p;
        line = p;
        while (*p && *p != '\n') p++;
        if (*p) *p++ = 0;
        e = line + strlen(line);
        if (e > line && e[-1] == '\r') *--e = 0;
        if (eof || !strncmp(line, "@region", 7)) {
            if (nr > 0 && acc) {
                while (alen > 0 && acc[alen - 1] == L'\n') alen--;
                acc[alen] = 0;
                rg[nr - 1].text = acc; rg[nr - 1].tlen = alen;
            }
            acc = 0; alen = acap = 0; blank = 0;
            if (eof) break;
            if (nr < maxr) {
                Region *g = &rg[nr];
                char *tok, *bar;
                memset(g, 0, sizeof *g);
                strcpy(g->style, "serif"); strcpy(g->align, "left");
                g->size = 0; g->erase = 1; g->k = 0; g->th = 12; g->lh = 0; g->pad = 8; g->grow = 1; g->snap = 0;
                if (sscanf(line + 7, "%d %d %d %d", &g->r.x0, &g->r.y0, &g->r.x1, &g->r.y1) != 4) continue;
                bar = strchr(line, '|');
                for (tok = bar ? strtok(bar + 1, "|") : 0; tok; tok = strtok(0, "|")) {
                    char k[32]; int n = 0;
                    while (*tok == ' ') tok++;
                    if (sscanf(tok, "%31[^ =]%n", k, &n) != 1) continue;
                    if (!strncmp(tok, "size=", 5)) g->size = atoi(tok + 5);
                    else if (!strncmp(tok, "color=", 6)) { g->color = strtol(tok + 6, 0, 16); g->has_color = 1; }
                    else if (!strncmp(tok, "erase=", 6)) g->erase = atoi(tok + 6);
                    else if (!strncmp(tok, "k=", 2)) g->k = atoi(tok + 2);
                    else if (!strncmp(tok, "th=", 3)) g->th = atoi(tok + 3);
                    else if (!strncmp(tok, "lh=", 3)) g->lh = (float)atof(tok + 3);
                    else if (!strncmp(tok, "pad=", 4)) g->pad = atoi(tok + 4);
                    else if (!strncmp(tok, "grow=", 5)) g->grow = atoi(tok + 5);
                    else if (!strncmp(tok, "snap=", 5)) g->snap = atoi(tok + 5);
                    else if (!strcmp(k, "left") || !strcmp(k, "right") || !strcmp(k, "center") || !strcmp(k, "justify")) strcpy(g->align, k);
                    else if (!strcmp(k, "light")) g->mode = 2;
                    else if (!strcmp(k, "emboss")) g->mode = 1;
                    else strncpy(g->style, k, 15);
                }
                if (!g->k) g->k = !strcmp(g->style, "title") ? 13 : !strcmp(g->style, "hand") ? 9 : 7;
                if (!g->lh) g->lh = !strcmp(g->style, "hand") ? 1.55f : 1.35f;
                if (!g->size) g->size = !strcmp(g->style, "title") ? 28 : !strcmp(g->style, "hand") ? 18 : 16;
                nr++;
            }
            continue;
        }
        if (line[0] == '#' || nr == 0) continue;
        /* 本文: 段落の間の空行は改行 1 つに */
        {
            int wn = MultiByteToWideChar(CP_UTF8, 0, line, -1, 0, 0), k2, o;
            if (!*line) { if (alen) blank = 1; continue; }
            if (alen + wn + 4 > acap) { acap = (alen + wn + 4) * 2; acc = realloc(acc, acap * sizeof(WCHAR)); }
            if (alen) acc[alen++] = L'\n';
            (void)blank; blank = 0;
            o = alen;
            MultiByteToWideChar(CP_UTF8, 0, line, -1, acc + alen, wn);
            alen += wn - 1;
            /* "\n" は改行 */
            for (k2 = o; k2 < alen; k2++) if (acc[k2] == L'\\' && acc[k2 + 1] == L'n') { acc[k2] = L'\n'; memmove(acc + k2 + 1, acc + k2 + 2, (alen - k2 - 1) * sizeof(WCHAR)); alen--; }
        }
    }
    return nr;
}

/* 画像全体の「暗い字らしい画素」の地図（灰色のクロージング k=7 との差が 14 を超える） */
static uint8_t *ink_map(const uint8_t *px, int W, int H)
{
    int n = W * H, x, y, i, j, r = 3;
    uint8_t *g = malloc(n), *t = malloc(n), *c = malloc(n), *m = calloc(n, 1);
    for (i = 0; i < n; i++) g[i] = (uint8_t)((px[i * 4] + px[i * 4 + 1] * 2 + px[i * 4 + 2]) / 4);
    for (y = 0; y < H; y++) for (x = 0; x < W; x++) {
        int mx = 0;
        for (j = -r; j <= r; j++) for (i = -r; i <= r; i++) {
            int xx = x + i, yy = y + j;
            if (i * i + j * j > r * r + 1 || xx < 0 || yy < 0 || xx >= W || yy >= H) continue;
            if (g[yy * W + xx] > mx) mx = g[yy * W + xx];
        }
        t[y * W + x] = (uint8_t)mx;
    }
    for (y = 0; y < H; y++) for (x = 0; x < W; x++) {
        int mn = 255;
        for (j = -r; j <= r; j++) for (i = -r; i <= r; i++) {
            int xx = x + i, yy = y + j;
            if (i * i + j * j > r * r + 1 || xx < 0 || yy < 0 || xx >= W || yy >= H) continue;
            if (t[yy * W + xx] < mn) mn = t[yy * W + xx];
        }
        c[y * W + x] = (uint8_t)mn;
    }
    for (i = 0; i < n; i++) m[i] = c[i] - g[i] > 14;
    free(g); free(t); free(c);
    return m;
}

/* 列 x の y0..y1 に字らしい画素が 2 つ以上あるか */
static int ink_col(const uint8_t *m, int W, int x, int y0, int y1)
{
    int y, k = 0;
    for (y = y0; y < y1; y++) k += m[y * W + x];
    return k >= 2 && k * 100 < (y1 - y0) * 85;   /* 縦の罫線・紙の縁（ほぼ全部が暗い列）は字としない */
}

/* 書き起こしの座標が行の端まで届いていない時に左右を広げる（語の間の空き 14px まで、右 60px・左 30px まで、
   他の領域にぶつかったら止める） */
static void snap_region(const uint8_t *m, int W, int H, Region *rg, int nr, int me)
{
    Region *g = &rg[me];
    int x, j, lim, moved;
    (void)H;
    for (moved = 1, lim = g->r.x1 + 60; moved && g->r.x1 < W - 1;) {
        moved = 0;
        for (x = g->r.x1; x < g->r.x1 + 14 && x < W && x < lim; x++) {
            for (j = 0; j < nr; j++) if (j != me && x >= rg[j].r.x0 && x < rg[j].r.x1 && rg[j].r.y0 < g->r.y1 && rg[j].r.y1 > g->r.y0) break;
            if (j < nr) break;
            if (ink_col(m, W, x, g->r.y0, g->r.y1)) { g->r.x1 = x + 1; moved = 1; break; }
        }
    }
    for (moved = 1, lim = g->r.x0 - 30; moved && g->r.x0 > 0;) {
        moved = 0;
        for (x = g->r.x0 - 1; x >= g->r.x0 - 14 && x >= 0 && x > lim; x--) {
            for (j = 0; j < nr; j++) if (j != me && x >= rg[j].r.x0 && x < rg[j].r.x1 && rg[j].r.y0 < g->r.y1 && rg[j].r.y1 > g->r.y0) break;
            if (j < nr) break;
            if (ink_col(m, W, x, g->r.y0, g->r.y1)) { g->r.x0 = x; moved = 1; break; }
        }
    }
}

/* 領域の右に続く空いた紙の端（x）。紙の明るさから外れた画素が 3% を超える列、他の領域、画像の端で止める */
static int free_right(const uint8_t *px, int W, int H, const Region *rg, int nr, int me)
{
    const Region *g = &rg[me];
    int x, y, j, n = 0, h = g->r.y1 - g->r.y0;
    double sum = 0, paper;
    /* 紙の明るさ: 領域の明るい側半分の平均 */
    {
        int hist[256] = { 0 }, cnt = 0, acc = 0, lim;
        for (y = g->r.y0; y < g->r.y1; y++) for (x = g->r.x0; x < g->r.x1; x++) {
            const uint8_t *p = px + (y * W + x) * 4;
            hist[(p[0] + p[1] * 2 + p[2]) / 4]++; cnt++;
        }
        lim = cnt / 2;
        for (j = 255; j >= 0 && acc < lim; j--) { acc += hist[j]; sum += (double)hist[j] * j; n += hist[j]; }
        paper = n ? sum / n : 200;
    }
    for (x = g->r.x1; x < W - 4; x++) {
        int bad = 0;
        for (j = 0; j < nr; j++) {
            if (j == me) continue;
            if (x >= rg[j].r.x0 - 4 && x < rg[j].r.x1 && rg[j].r.y0 < g->r.y1 && rg[j].r.y1 > g->r.y0) break;
        }
        if (j < nr) break;
        for (y = g->r.y0; y < g->r.y1; y++) {
            const uint8_t *p = px + (y * W + x) * 4;
            int l = (p[0] + p[1] * 2 + p[2]) / 4;
            if (l < paper - 35 || l > paper + 45) bad++;
        }
        if (bad * 33 > h) break;
    }
    x -= 8;
    return x > g->r.x1 ? x : g->r.x1;
}

static int g_plain;
/* name（拡張子なし）の文書画像を作る。成功したら作った .syj のパスを out に */
int docimg_make(const char *name, const char *orig, char *out)
{
    char docp[MAX_PATH], dll[MAX_PATH];
    uint8_t *raw = 0, *jpg = 0, *px = 0, *enc = 0;
    char *docs = 0;
    DWORD rn, dn, en;
    int W, H, nr, i, ok = 0;
    Region rg[64];
    sprintf(docp, "%sdocs\\%s.txt", g_jpdir, name);
    {   /* II の原画は素の JPEG（.jpg）。I の .syj は先頭 10 バイトを除いた JPEG */
        const char *ext = strrchr(orig, '.');
        g_plain = ext && !_stricmp(ext, ".jpg");
        sprintf(out, "%scache\\%s%s", g_jpdir, name, g_plain ? ".jpg" : ".syj");
    }
    if (GetFileAttributesA(docp) == INVALID_FILE_ATTRIBUTES) return 0;
    GetModuleFileNameA(g_self, dll, MAX_PATH);
    if (!newer(docp, out) && !newer(orig, out) && !newer(dll, out)) return 1;   /* 作り置きを使う */
    if (!wic_init()) return 0;
    raw = file_read(orig, &rn);
    docs = (char *)file_read(docp, &dn);
    if (!raw || !docs) goto out;
    docs[dn] = 0;
    if (g_plain) px = decode(raw, rn, &W, &H);
    else {
        jpg = malloc(rn + 10);
        memcpy(jpg, k_jfif, 10); memcpy(jpg + 10, raw, rn);
        px = decode(jpg, rn + 10, &W, &H);
    }
    if (!px) { logf_("docimg: decode failed %s", name); goto out; }
    nr = parse_docs(docs, rg, 64);
    g_rng = 12345;
    for (i = 0; i < nr; i++) {
        Region *g = &rg[i];
        if (g->r.x0 < 0) g->r.x0 = 0; if (g->r.y0 < 0) g->r.y0 = 0;
        if (g->r.x1 > W) g->r.x1 = W; if (g->r.y1 > H) g->r.y1 = H;
    }
    /* 書き起こしの座標を行の端まで広げる（暗い字の領域だけ） */
    {
        uint8_t *im = ink_map(px, W, H);
        for (i = 0; i < nr; i++)
            if (rg[i].erase && rg[i].mode != 2 && rg[i].snap && rg[i].r.x1 - rg[i].r.x0 >= 4 && rg[i].r.y1 - rg[i].r.y0 >= 4)
                snap_region(im, W, H, rg, nr, i);
        free(im);
    }
    /* 右の空きは英字を消す前の原画で測る（英字のある所は空きにしない） */
    for (i = 0; i < nr; i++)
        rg[i].wmax = rg[i].grow && strcmp(rg[i].align, "right") && strcmp(rg[i].align, "center") &&
                     rg[i].r.x1 - rg[i].r.x0 >= 4 ? free_right(px, W, H, rg, nr, i) - rg[i].r.x0 : 0;
    for (i = 0; i < nr; i++) {
        uint8_t ink[3];
        Region *g = &rg[i];
        if (g->r.x1 - g->r.x0 < 4 || g->r.y1 - g->r.y0 < 4) continue;
        erase_region(px, W, H, g->r, g->pad, g->k, g->th, ink, g->erase, g->mode, g->ink2);
        if (g->text && g->tlen) draw_region(px, W, H, g, ink);
    }
    for (i = 0; i < nr; i++) free(rg[i].text);
    enc = encode(px, W, H, &en);
    if (!enc || en < 20 || memcmp(enc, k_jfif, 10)) { logf_("docimg: encode failed %s (%u)", name, enc ? en : 0); goto out; }
    ok = g_plain ? file_write(out, enc, en) : file_write(out, enc + 10, en - 10);
    logf_("docimg: made %s (%d regions, %u bytes)", name, nr, en);
out:
    free(raw); free(jpg); free(px); free(enc); free(docs);
    return ok;
}
