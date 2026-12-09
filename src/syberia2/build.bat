@echo off
rem release: build\winmm.dll / test (build.bat test): build\test\winmm.dll
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars32.bat" >nul
cd /d "%~dp0"
set O=..\build\release
set OUT=..\build\winmm.dll
set DEF=
set EXTRA=
if "%1"=="test" (
  set O=..\build\test
  set OUT=..\build\test\winmm.dll
  set DEF=/DSYB2JP_TEST
  set EXTRA=testio.c
)
if not exist %O% mkdir %O%
rc /nologo /fo %O%\syb2jp.res syb2jp.rc || exit /b 1
cl /nologo /utf-8 /O2 /MT /W3 /LD /D_CRT_SECURE_NO_WARNINGS %DEF% /Fo%O%\ main.c text.c font.c docimg.c tabimg.c bigfile.c proxy.c %EXTRA% %O%\syb2jp.res /Fe%OUT% /link /MAP:%O%\syb2jp.map /DEF:winmm.def kernel32.lib user32.lib gdi32.lib advapi32.lib ole32.lib oleaut32.lib windowscodecs.lib || exit /b 1
