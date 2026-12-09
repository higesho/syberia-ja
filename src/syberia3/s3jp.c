/* Syberia 3 日本語化 version.dll
   Unity（Mono）が mono_runtime_invoke を取りに来たときに差し替え、
   最初にスクリプトの Awake / Start などが呼ばれたところで、DLL に入れた C# の部分（S3JP.dll）を読み込んで S3JP.Loader.Init を呼ぶ。 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "MinHook.h"

void proxy_init(void);

typedef void *(*invoke_t)(void *method, void *obj, void **params, void **exc);
static invoke_t o_invoke;
static FARPROC (WINAPI *o_gpa)(HMODULE, LPCSTR);
static volatile LONG g_state;
static HMODULE g_mono;
HINSTANCE g_inst;

#ifdef S3JP_TEST
static FILE *g_log;
void jlog(const char *fmt, ...)
{
    va_list ap;
    if (!g_log) g_log = fopen("s3jp_log.txt", "w");
    if (!g_log) return;
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
}
#else
#define jlog(...) ((void)0)
#endif

#define MF(r, n, a) typedef r (*n##_t) a; static n##_t n
MF(const char *, mono_method_get_name, (void *));
MF(void *, mono_image_open_from_data_with_name, (char *, unsigned, int, int *, int, const char *));
MF(void *, mono_assembly_load_from_full, (void *, const char *, int *, int));
MF(void *, mono_class_from_name, (void *, const char *, const char *));
MF(void *, mono_class_get_method_from_name, (void *, const char *, int));
MF(void *, mono_object_to_string, (void *, void **));
MF(char *, mono_string_to_utf8, (void *));

static int mono_funcs(void)
{
#define G(n) if (!(n = (n##_t)o_gpa(g_mono, #n))) return 0
    G(mono_method_get_name);
    G(mono_image_open_from_data_with_name);
    G(mono_assembly_load_from_full);
    G(mono_class_from_name);
    G(mono_class_get_method_from_name);
    mono_object_to_string = (mono_object_to_string_t)o_gpa(g_mono, "mono_object_to_string");
    G(mono_string_to_utf8);
    return 1;
}

static void load_managed(void)
{
    HRSRC r = FindResourceA(g_inst, MAKEINTRESOURCEA(2), MAKEINTRESOURCEA(10));
    DWORD n = r ? SizeofResource(g_inst, r) : 0;
    char *data = r ? (char *)LockResource(LoadResource(g_inst, r)) : NULL;
    int st = 0;
    void *img, *as, *k, *m, *exc = NULL;
    if (!data || !mono_funcs()) { jlog("no managed data / mono funcs"); return; }
    img = mono_image_open_from_data_with_name(data, n, 1, &st, 0, "S3JP.dll");
    if (!img) { jlog("image open failed %d", st); return; }
    as = mono_assembly_load_from_full(img, "S3JP.dll", &st, 0);
    if (!as) { jlog("assembly load failed %d", st); return; }
    k = mono_class_from_name(img, "S3JP", "Loader");
    m = k ? mono_class_get_method_from_name(k, "Init", 0) : NULL;
    if (!m) { jlog("Loader.Init not found"); return; }
    o_invoke(m, NULL, NULL, &exc);
    if (exc) {
        void *e2 = NULL, *s = mono_object_to_string ? mono_object_to_string(exc, &e2) : NULL;
        jlog("Init exception: %s", s ? mono_string_to_utf8(s) : "?");
    } else jlog("Init ok");
}

static void *h_invoke(void *method, void *obj, void **params, void **exc)
{
    if (g_state == 0 && obj) {
        const char *nm;
        if (!mono_method_get_name) mono_method_get_name = (mono_method_get_name_t)o_gpa(g_mono, "mono_method_get_name");
        nm = mono_method_get_name ? mono_method_get_name(method) : NULL;
        if (nm && (!strcmp(nm, "Awake") || !strcmp(nm, "Start") || !strcmp(nm, "OnEnable"))) {
            if (InterlockedCompareExchange(&g_state, 1, 0) == 0) {
                jlog("first script call: %s", nm);
                load_managed();
            }
        }
    }
    return o_invoke(method, obj, params, exc);
}

static FARPROC WINAPI h_gpa(HMODULE mod, LPCSTR name)
{
    FARPROC r = o_gpa(mod, name);
    if (r && ((ULONG_PTR)name >> 16) && !strcmp(name, "mono_runtime_invoke") && !o_invoke) {
        g_mono = mod;
        o_invoke = (invoke_t)r;
        jlog("mono_runtime_invoke hooked");
        return (FARPROC)h_invoke;
    }
    return r;
}

#ifdef S3JP_TEST
/* 試験用: ゲームの窓に固有の名前を付ける */
static BOOL CALLBACK ren_cb(HWND h, LPARAM l)
{
    DWORD pid;
    char cls[64];
    GetWindowThreadProcessId(h, &pid);
    GetClassNameA(h, cls, sizeof cls);
    if (pid == GetCurrentProcessId() && IsWindowVisible(h) && !strcmp(cls, "UnityWndClass")) {
        SetWindowTextA(h, "S3JP_TEST");
        *(int *)l = 1;
    }
    return TRUE;
}
/* 試験用: 起動時の Unity の設定ダイアログ（Syberia3 Configuration）を出さずに「Play」で閉じたことにする */
static INT_PTR (WINAPI *o_dbp)(HINSTANCE, LPCWSTR, HWND, DLGPROC, LPARAM);
static INT_PTR (WINAPI *o_dbip)(HINSTANCE, LPCDLGTEMPLATEW, HWND, DLGPROC, LPARAM);
static INT_PTR WINAPI h_dbp(HINSTANCE i, LPCWSTR t, HWND w, DLGPROC f, LPARAM l)
{
    (void)i; (void)t; (void)w; (void)f; (void)l;
    jlog("DialogBoxParamW skipped");
    return IDOK;
}
static INT_PTR WINAPI h_dbip(HINSTANCE i, LPCDLGTEMPLATEW t, HWND w, DLGPROC f, LPARAM l)
{
    (void)i; (void)t; (void)w; (void)f; (void)l;
    jlog("DialogBoxIndirectParamW skipped");
    return IDOK;
}

static INT_PTR (WINAPI *o_dbpa)(HINSTANCE, LPCSTR, HWND, DLGPROC, LPARAM);
static INT_PTR WINAPI h_dbpa(HINSTANCE i, LPCSTR t, HWND w, DLGPROC f, LPARAM l)
{
    (void)i; (void)t; (void)w; (void)f; (void)l;
    jlog("DialogBoxParamA skipped");
    return IDOK;
}

static DWORD WINAPI ren_thread(LPVOID p)
{
    (void)p;
    for (;;) {
        int found = 0;
        EnumWindows(ren_cb, (LPARAM)&found);
        Sleep(found ? 2000 : 300);
    }
}
#endif

BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID p)
{
    (void)p;
    if (r == DLL_PROCESS_ATTACH) {
        char exe[MAX_PATH];
        DisableThreadLibraryCalls(h);
        g_inst = h;
        proxy_init();
        GetModuleFileNameA(NULL, exe, MAX_PATH);
        if (!strstr(exe, "Syberia3.exe")) return TRUE;
        jlog("s3jp start");
        if (MH_Initialize() == MH_OK &&
            MH_CreateHookApi(L"kernel32", "GetProcAddress", h_gpa, (LPVOID *)&o_gpa) == MH_OK &&
            MH_EnableHook(MH_ALL_HOOKS) == MH_OK)
            jlog("GetProcAddress hooked");
#ifdef S3JP_TEST
        MH_CreateHookApi(L"user32", "DialogBoxParamW", h_dbp, (LPVOID *)&o_dbp);
        MH_CreateHookApi(L"user32", "DialogBoxIndirectParamW", h_dbip, (LPVOID *)&o_dbip);
        MH_CreateHookApi(L"user32", "DialogBoxParamA", h_dbpa, (LPVOID *)&o_dbpa);
        MH_EnableHook(MH_ALL_HOOKS);
        CreateThread(NULL, 0, ren_thread, NULL, 0, NULL);
#endif
    }
    return TRUE;
}
