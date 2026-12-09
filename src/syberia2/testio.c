#include <intrin.h>
/* 試験用（配布版には入らない）
   - 主窓に固有のタイトル「SYB2JP TEST」を付け、画面外に置き、前面に出さない
   - 非アクティブでも止まらないように WM_ACTIVATEAPP などを書き換える
   - 入力は共有メモリ SYB2JP_TESTIO から注入する（DirectInput と GetCursorPos を差し替え、本物の入力は渡さない） */
#include "syb2jp.h"
#include <stdio.h>
#include <string.h>

#define SHM_MAGIC 0x504a5953   /* 'SYJP' */
typedef struct {
    volatile LONG magic, wr, rd, busy;
    int cmd[256][4];
    volatile LONG hwnd;
    volatile LONG mx, my;       /* 現在のマウス位置（800x600 のゲーム座標） */
    char note[256];
} Shm;
static Shm *g_shm;
static HWND g_main;
static int g_offx = -4000, g_offy = 50;

static volatile int g_mx = 400, g_my = 300, g_btn[3];
static BYTE g_keys[256];

/* ---- 窓 ---- */
static WNDPROC g_oproc;
static LRESULT CALLBACK test_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_ACTIVATEAPP) w = TRUE;
    else if (m == WM_ACTIVATE) w = WA_ACTIVE;
    else if (m == WM_KILLFOCUS) return 0;
    else if (m == WM_NCACTIVATE) w = TRUE;
    return CallWindowProcA(g_oproc, h, m, w, l);
}

static HWND (WINAPI *o_CreateWindowExA)(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
static HWND WINAPI h_CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR title, DWORD st, int x, int y, int w, int h, HWND p, HMENU m, HINSTANCE i, LPVOID lp)
{
    int mine = HIWORD(cls) && strlen(cls) > 15 && !strcmp(cls + strlen(cls) - 15, "MainWindowClass");
    HWND r;
    if (mine) { x = g_offx; y = g_offy; ex |= WS_EX_NOACTIVATE; }
    r = o_CreateWindowExA(ex, cls, title, st, x, y, w, h, p, m, i, lp);
    logf_("CreateWindowExA cls=%s title=%s st=%08x %d,%d %dx%d parent=%p -> %p", HIWORD(cls) ? cls : "#", title ? title : "", st, x, y, w, h, p, r);
    if (r && mine) {
        g_main = r;
        SetWindowTextA(r, "SYB2JP TEST");
        g_oproc = (WNDPROC)SetWindowLongA(r, GWL_WNDPROC, (LONG)test_proc);
        if (g_shm) g_shm->hwnd = (LONG)r;
    }
    return r;
}

static BOOL (WINAPI *o_SetWindowPos)(HWND, HWND, int, int, int, int, UINT);
static BOOL WINAPI h_SetWindowPos(HWND h, HWND a, int x, int y, int cx, int cy, UINT f)
{
    if (h == g_main) { x = g_offx; y = g_offy; f |= SWP_NOACTIVATE; f &= ~SWP_SHOWWINDOW; if (!(f & SWP_NOZORDER)) { a = HWND_BOTTOM; } }
    return o_SetWindowPos(h, a, x, y, cx, cy, f);
}
static BOOL (WINAPI *o_MoveWindow)(HWND, int, int, int, int, BOOL);
static BOOL WINAPI h_MoveWindow(HWND h, int x, int y, int w, int hh, BOOL r)
{
    if (h == g_main) { x = g_offx; y = g_offy; }
    return o_MoveWindow(h, x, y, w, hh, r);
}
static BOOL (WINAPI *o_ShowWindow)(HWND, int);
static BOOL WINAPI h_ShowWindow(HWND h, int c)
{
    if (h == g_main && c != SW_HIDE) c = SW_SHOWNOACTIVATE;
    return o_ShowWindow(h, c);
}
static BOOL (WINAPI *o_SetForegroundWindow)(HWND);
static BOOL WINAPI h_SetForegroundWindow(HWND h) { (void)h; return TRUE; }
static HWND (WINAPI *o_SetFocus)(HWND);
static HWND WINAPI h_SetFocus(HWND h) { (void)h; return g_main; }
static HWND (WINAPI *o_SetActiveWindow)(HWND);
static HWND WINAPI h_SetActiveWindow(HWND h) { (void)h; return g_main; }

/* ---- マウス位置: ゲーム座標 (g_mx,g_my) を画面座標にして返す ---- */
static BOOL (WINAPI *o_GetCursorPos)(LPPOINT);
static BOOL WINAPI h_GetCursorPos(LPPOINT p)
{
    POINT q;
    RECT rc;
    if (!g_main) return o_GetCursorPos(p);
    GetClientRect(g_main, &rc);
    q.x = rc.right ? g_mx * rc.right / 800 : g_mx;
    q.y = rc.bottom ? g_my * rc.bottom / 600 : g_my;
    {   /* Syberia2.dll は全画面前提で画面座標をそのまま使うので、窓の中の座標を返す */
        HMODULE cm = 0;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)_ReturnAddress(), &cm);
        (void)cm; ClientToScreen(g_main, &q);   /* II の Syberia2.dll は自分で ScreenToClient する（I と違う） */
        { static int nc; if (nc < 8) { char mn[MAX_PATH] = "?"; nc++; if (cm) GetModuleFileNameA(cm, mn, MAX_PATH); logf_("GetCursorPos caller %s", mn); } }
    }
    *p = q;
    { static int n, lx, ly; if (n < 3 || lx != g_mx || ly != g_my) { n++; lx = g_mx; ly = g_my; logf_("GetCursorPos -> %d,%d (rc %dx%d)", q.x, q.y, rc.right, rc.bottom); } }
    return TRUE;
}
static BOOL (WINAPI *o_ScreenToClient)(HWND, LPPOINT);
static BOOL WINAPI h_ScreenToClient(HWND h, LPPOINT p)
{
    POINT in = *p;
    BOOL r = o_ScreenToClient(h, p);
    { static int n, lx; if (n < 12 && lx != in.x) { char c[64] = ""; n++; lx = in.x; GetClassNameA(h, c, 64); logf_("ScreenToClient %p(%s) %d,%d -> %d,%d", h, c, in.x, in.y, p->x, p->y); } }
    return r;
}
static HWND (WINAPI *o_WindowFromPoint)(POINT);
static HWND WINAPI h_WindowFromPoint(POINT p)
{
    RECT r;
    if (g_main && GetWindowRect(g_main, &r) && PtInRect(&r, p)) return g_main;
    return o_WindowFromPoint(p);
}
static SHORT (WINAPI *o_GetAsyncKeyState)(int);
static SHORT WINAPI h_GetAsyncKeyState(int vk)
{
    if (vk == VK_LBUTTON) return g_btn[0] ? (SHORT)0x8000 : 0;
    if (vk == VK_RBUTTON) return g_btn[1] ? (SHORT)0x8000 : 0;
    return 0;
}

/* ---- DirectInput（DX5 A 版） ---- */
typedef struct { LONG lX, lY, lZ; BYTE b[4]; } MouseState;
typedef struct { DWORD ofs, data, ts, seq; } DevData;
static void *g_kbd, *g_mouse;
static int g_lastmx = 400, g_lastmy = 300;
static HRESULT (WINAPI *o_CreateDevice)(void *, const GUID *, void **, void *);
static HRESULT (WINAPI *o_Acquire)(void *);
static HRESULT (WINAPI *o_GetDeviceState)(void *, DWORD, void *);
static HRESULT (WINAPI *o_GetDeviceData)(void *, DWORD, DevData *, DWORD *, DWORD);
static HRESULT (WINAPI *o_SetCoop)(void *, HWND, DWORD);
static int g_nstate, g_ndata;

static HRESULT WINAPI h_Acquire(void *d) { o_Acquire(d); return 0; }
static HRESULT WINAPI h_SetCoop(void *d, HWND h, DWORD f) { (void)f; return o_SetCoop(d, h, 0x8 | 0x2); /* BACKGROUND|NONEXCLUSIVE */ }
static HRESULT WINAPI h_GetDeviceState(void *d, DWORD n, void *buf)
{
    if (g_nstate++ < 4) logf_("GetDeviceState %p n=%u", d, n);
    memset(buf, 0, n);
    if (d == g_kbd) { memcpy(buf, g_keys, n < 256 ? n : 256); return 0; }
    if (d == g_mouse && n >= 16) {
        MouseState *s = buf;
        s->lX = g_mx - g_lastmx; s->lY = g_my - g_lastmy;
        g_lastmx = g_mx; g_lastmy = g_my;
        s->b[0] = g_btn[0] ? 0x80 : 0; s->b[1] = g_btn[1] ? 0x80 : 0;
        { static int lb; if (lb != s->b[0] || s->lX || s->lY) { lb = s->b[0]; logf_("mouse state d=%d,%d b=%x", s->lX, s->lY, s->b[0]); } }
        return 0;
    }
    return 0;
}
static volatile LONG g_kq_wr, g_kq_rd, g_seq;
static DWORD g_kq[256][2];
static void kq_push(int dik, int down)
{
    g_kq[g_kq_wr & 255][0] = dik; g_kq[g_kq_wr & 255][1] = down ? 0x80 : 0;
    InterlockedIncrement(&g_kq_wr);
}
/* II はマウスのボタンを GetDeviceData（バッファ）で読む: DIMOFS_BUTTON0=12, BUTTON1=13 */
static volatile LONG g_mq_wr, g_mq_rd;
static DWORD g_mq[64][2];
static void mq_push(int ofs, int down)
{
    g_mq[g_mq_wr & 63][0] = ofs; g_mq[g_mq_wr & 63][1] = down ? 0x80 : 0;
    InterlockedIncrement(&g_mq_wr);
}
static HRESULT WINAPI h_GetDeviceData(void *d, DWORD sz, DevData *out, DWORD *n, DWORD f)
{
    DWORD k = 0, room = n ? *n : 0;
    if (g_ndata++ < 4 || (d != g_kbd && g_ndata < 40)) logf_("GetDeviceData %p sz=%u n=%u f=%u", d, sz, room, f);
    if (d == g_kbd && out && sz >= 16) {   /* 本物の入力は渡さず、注入したキーだけ返す */
        while (k < room && g_kq_rd != g_kq_wr) {
            DevData *e = (DevData *)((char *)out + k * sz);
            e->ofs = g_kq[g_kq_rd & 255][0]; e->data = g_kq[g_kq_rd & 255][1];
            e->ts = GetTickCount(); e->seq = InterlockedIncrement(&g_seq);
            if (!(f & 1)) InterlockedIncrement(&g_kq_rd);   /* DIGDD_PEEK でなければ取り出す */
            k++;
            if (f & 1) break;
        }
    }
    if (d == g_mouse && out && sz >= 16) {
        while (k < room && g_mq_rd != g_mq_wr) {
            DevData *e = (DevData *)((char *)out + k * sz);
            e->ofs = g_mq[g_mq_rd & 63][0]; e->data = g_mq[g_mq_rd & 63][1];
            e->ts = GetTickCount(); e->seq = InterlockedIncrement(&g_seq);
            logf_("mouse data ofs=%u data=%x", e->ofs, e->data);
            if (!(f & 1)) InterlockedIncrement(&g_mq_rd);
            k++;
            if (f & 1) break;
        }
    }
    if (n) *n = k;
    return 0;
}
static void patch_vt(void **vt, int i, void *nf, void **old)
{
    DWORD o;
    if (vt[i] == nf) return;
    if (!*old) *old = vt[i];
    VirtualProtect(&vt[i], 4, PAGE_EXECUTE_READWRITE, &o); vt[i] = nf; VirtualProtect(&vt[i], 4, o, &o);
}
static const GUID GUID_Kbd = { 0x6F1D2B61, 0xD5A0, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
static const GUID GUID_Mouse = { 0x6F1D2B60, 0xD5A0, 0x11CF, { 0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
static HRESULT WINAPI h_CreateDevice(void *di, const GUID *g, void **dev, void *outer)
{
    HRESULT r = o_CreateDevice(di, g, dev, outer);
    if (r == 0 && *dev) {
        void **vt = *(void ***)*dev;
        if (!memcmp(g, &GUID_Kbd, sizeof(GUID))) g_kbd = *dev;
        else if (!memcmp(g, &GUID_Mouse, sizeof(GUID))) g_mouse = *dev;
        logf_("CreateDevice %s -> %p", g_kbd == *dev ? "kbd" : g_mouse == *dev ? "mouse" : "other", *dev);
        patch_vt(vt, 7, h_Acquire, (void **)&o_Acquire);
        patch_vt(vt, 9, h_GetDeviceState, (void **)&o_GetDeviceState);
        patch_vt(vt, 10, h_GetDeviceData, (void **)&o_GetDeviceData);
        patch_vt(vt, 13, h_SetCoop, (void **)&o_SetCoop);
    }
    return r;
}
static HRESULT (WINAPI *o_DirectInputCreateA)(HINSTANCE, DWORD, void **, void *);
static HRESULT WINAPI h_DirectInputCreateA(HINSTANCE h, DWORD v, void **out, void *u)
{
    HRESULT r = o_DirectInputCreateA(h, v, out, u);
    logf_("DirectInputCreateA ver=%x -> %x", v, r);
    if (r == 0 && *out) patch_vt(*(void ***)*out, 3, h_CreateDevice, (void **)&o_CreateDevice);
    return r;
}

/* ---- 命令の処理: {1,vk}=押す {2,vk}=離す {3,x,y}=移動 {4,b}=ボタン押す {5,b}=離す {6,ms}=待つ ---- */
static int vk2dik(int vk)
{
    static const struct { int vk, dik; } t[] = {
        { VK_ESCAPE, 0x01 }, { VK_RETURN, 0x1C }, { VK_SPACE, 0x39 }, { VK_TAB, 0x0F }, { VK_BACK, 0x0E },
        { VK_UP, 0xC8 }, { VK_DOWN, 0xD0 }, { VK_LEFT, 0xCB }, { VK_RIGHT, 0xCD }, { VK_SHIFT, 0x2A }, { VK_CONTROL, 0x1D },
        { VK_F1, 0x3B }, { VK_F2, 0x3C }, { VK_F3, 0x3D }, { VK_F4, 0x3E }, { VK_F5, 0x3F }, { VK_F6, 0x40 },
        { VK_F7, 0x41 }, { VK_F8, 0x42 }, { VK_F9, 0x43 }, { VK_F10, 0x44 }, { VK_F11, 0x57 }, { VK_F12, 0x58 },
        { VK_DELETE, 0xD3 }, { VK_HOME, 0xC7 }, { VK_END, 0xCF }, { VK_PRIOR, 0xC9 }, { VK_NEXT, 0xD1 } };
    int i;
    for (i = 0; i < sizeof t / sizeof t[0]; i++) if (t[i].vk == vk) return t[i].dik;
    return MapVirtualKeyA(vk, 0);
}
static DWORD WINAPI io_thread(void *p)
{
    (void)p;
    for (;;) {
        if (g_shm->rd == g_shm->wr) { g_shm->busy = 0; Sleep(5); continue; }
        g_shm->busy = 1;
        {
            int *c = g_shm->cmd[g_shm->rd & 255];
            switch (c[0]) {
            case 1: g_keys[vk2dik(c[1]) & 255] = 0x80; kq_push(vk2dik(c[1]) & 255, 1); break;
            case 2: g_keys[vk2dik(c[1]) & 255] = 0; kq_push(vk2dik(c[1]) & 255, 0); break;
            case 3: g_mx = c[1]; g_my = c[2]; g_shm->mx = c[1]; g_shm->my = c[2]; break;
            case 4: g_btn[c[1] & 1] = 1; mq_push(12 + (c[1] & 1), 1); break;
            case 5: g_btn[c[1] & 1] = 0; mq_push(12 + (c[1] & 1), 0); break;
            case 6: Sleep(c[1]); break;
            }
        }
        InterlockedIncrement(&g_shm->rd);
    }
    return 0;
}

void test_syberia_loaded(HMODULE m)
{
    (void)m;
}

/* Dx5InputManager.dll が読まれたら、その DirectInputCreateA を差し替える */
void test_module_loaded(const char *name, HMODULE m)
{
    if (!_stricmp(name, "Dx5InputManager.dll")) {
        uint8_t *b = (uint8_t *)m;
        IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
        IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(b + nt->OptionalHeader.DataDirectory[1].VirtualAddress);
        for (; d->Name; d++) {
            IMAGE_THUNK_DATA *o = (IMAGE_THUNK_DATA *)(b + d->OriginalFirstThunk), *t = (IMAGE_THUNK_DATA *)(b + d->FirstThunk);
            if (_stricmp((char *)b + d->Name, "DINPUT.dll")) continue;
            for (; o->u1.AddressOfData; o++, t++) {
                if (!(o->u1.Ordinal & IMAGE_ORDINAL_FLAG) && !strcmp((char *)((IMAGE_IMPORT_BY_NAME *)(b + o->u1.AddressOfData))->Name, "DirectInputCreateA")) {
                    DWORD pr;
                    o_DirectInputCreateA = (void *)t->u1.Function;
                    VirtualProtect(&t->u1.Function, 4, PAGE_READWRITE, &pr);
                    t->u1.Function = (DWORD)h_DirectInputCreateA;
                    VirtualProtect(&t->u1.Function, 4, pr, &pr);
                    logf_("hooked DirectInputCreateA in Dx5InputManager");
                }
            }
        }
    }
}

void test_init(void)
{
    HANDLE hm = CreateFileMappingA(INVALID_HANDLE_VALUE, 0, PAGE_READWRITE, 0, sizeof(Shm), "SYB2JP_TESTIO");
    g_shm = MapViewOfFile(hm, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Shm));
    memset(g_shm, 0, sizeof(Shm));
    g_shm->magic = SHM_MAGIC;
    CreateThread(0, 0, io_thread, 0, 0, 0);
    o_CreateWindowExA = api_hook("user32.dll", "CreateWindowExA", h_CreateWindowExA);
    o_SetWindowPos = api_hook("user32.dll", "SetWindowPos", h_SetWindowPos);
    o_MoveWindow = api_hook("user32.dll", "MoveWindow", h_MoveWindow);
    o_ShowWindow = api_hook("user32.dll", "ShowWindow", h_ShowWindow);
    o_SetForegroundWindow = api_hook("user32.dll", "SetForegroundWindow", h_SetForegroundWindow);
    o_SetFocus = api_hook("user32.dll", "SetFocus", h_SetFocus);
    o_SetActiveWindow = api_hook("user32.dll", "SetActiveWindow", h_SetActiveWindow);
    o_GetCursorPos = api_hook("user32.dll", "GetCursorPos", h_GetCursorPos);
    o_ScreenToClient = api_hook("user32.dll", "ScreenToClient", h_ScreenToClient);
    o_WindowFromPoint = api_hook("user32.dll", "WindowFromPoint", h_WindowFromPoint);
    o_GetAsyncKeyState = api_hook("user32.dll", "GetAsyncKeyState", h_GetAsyncKeyState);
}
