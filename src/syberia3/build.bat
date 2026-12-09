@echo off
rem 引数なし: 配布版 ..\build\version.dll ／ build.bat test: 試験版 ..\build\test\version.dll（配布しない）
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "%~dp0"
set M=..\..\Syberia3_Data\Managed
set CSC="C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\Roslyn\csc.exe"
set O=..\build\release
set OUT=..\build\version.dll
set DEF=
set CSDEF=
if "%1"=="test" (
  set O=..\build\test
  set OUT=..\build\test\version.dll
  set DEF=/DS3JP_TEST
  set CSDEF=/define:S3JP_TEST
)
if not exist %O% mkdir %O%
%CSC% /nologo /target:library /optimize+ /nostdlib+ /noconfig /langversion:7.3 %CSDEF% /out:%O%\S3JP.dll /r:%M%\mscorlib.dll /r:%M%\System.dll /r:%M%\System.Core.dll /r:%M%\System.Xml.dll /r:%M%\UnityEngine.dll /r:%M%\UnityEngine.UI.dll /r:%M%\Assembly-CSharp.dll /r:%M%\Assembly-CSharp-firstpass.dll managed\*.cs || exit /b 1
rc /nologo %DEF% /fo %O%\s3jp.res s3jp.rc || exit /b 1
set MH=minhook\src\hook.c minhook\src\buffer.c minhook\src\trampoline.c minhook\src\hde\hde64.c
cl /nologo /utf-8 /O2 /MT /W3 /LD /D_CRT_SECURE_NO_WARNINGS /Iminhook\include %DEF% /Fo%O%\ proxy.c s3jp.c %MH% %O%\s3jp.res /Fe%OUT% /link /DEF:version.def kernel32.lib user32.lib || exit /b 1
