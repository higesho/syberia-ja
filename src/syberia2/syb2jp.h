/* SYB2JP: Syberia II（Steam 版、Virtools）の日本語化 DLL */
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>

extern HMODULE g_self;
extern char g_base[MAX_PATH];   /* ゲームのフォルダ（末尾に \） */
extern int g_baselen;
extern char g_jpdir[MAX_PATH];  /* 訳のフォルダ Syberia2_JP\（末尾に \） */

#ifdef SYB2JP_TEST
void logf_(const char *fmt, ...);
void test_init(void);
void test_syberia_loaded(HMODULE m);
void test_module_loaded(const char *name, HMODULE m);
extern int g_test;
#else
#define logf_(...) ((void)0)
#endif

void patch_bytes(uint32_t at, const void *b, int n);
void hook_jmp(uint32_t at, void *to);
void *make_tramp(uint32_t at, int n);
void *api_hook(const char *dll, const char *fn, void *nf);
const void *res_get(int id, DWORD *size);

/* text.c */
int text_init(void);                  /* 訳ファイルがあるか（組み立ては最初の読み込み時） */
const char *text_redirect(const char *rel);   /* ゲーム相対パス → 差し替え先（なければ 0） */

const char *big_redirect(const char *file);   /* まとめファイルの中の名前 → 差し替え先（なければ 0） */

/* bigfile.c */
void bigfile_init(void);              /* VxBigFile::Find を差し替える */
int syb_extract(const char *name, char *out);   /* まとめファイルから cache\orig へ取り出す */

/* docimg.c */
int docimg_make(const char *name, const char *orig, char *out);   /* 文書画像を描き直す */

/* tabimg.c */
int tabimg_redirect(const char *file, const char *orig, char *out);   /* 手帳タブ・電話の宛先 */

/* font.c */
void font_init(void);
