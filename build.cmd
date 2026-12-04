@echo off
rem Builds TeXJopan.exe with MinGW-w64 GCC (e.g. winget install BrechtSanders.WinLibs.POSIX.UCRT)
rem Third-party sources: third_party\scintilla (Scintilla 5.6.9), third_party\lexilla (Lexilla 5.5.5)
setlocal enabledelayedexpansion
cd /d "%~dp0"

where g++ >nul 2>nul
if errorlevel 1 (
  if exist "%LOCALAPPDATA%\Microsoft\WinGet\Packages\BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe\mingw64\bin\g++.exe" (
    set "PATH=%LOCALAPPDATA%\Microsoft\WinGet\Packages\BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe\mingw64\bin;%PATH%"
  ) else (
    echo g++ not found. Install MinGW-w64, e.g.: winget install BrechtSanders.WinLibs.POSIX.UCRT
    exit /b 1
  )
)

set SCI=third_party\scintilla
set LEX=third_party\lexilla
set INC=-I%SCI%\include -I%SCI%\src -I%LEX%\include -I%LEX%\lexlib
if not exist build\sci mkdir build\sci

rem ---- Scintilla + Lexilla (LaTeX lexer only) as a static library, built once ----
if not exist build\libscintilla.a (
  echo Building Scintilla / Lexilla ...
  set OBJS=
  for %%f in (%SCI%\src\*.cxx %SCI%\win32\HanjaDic.cxx %SCI%\win32\ListBox.cxx %SCI%\win32\PlatWin.cxx %SCI%\win32\ScintillaWin.cxx %SCI%\win32\SurfaceD2D.cxx %SCI%\win32\SurfaceGDI.cxx %LEX%\lexlib\*.cxx %LEX%\lexers\LexLaTeX.cxx) do (
    g++ -std=c++20 -O2 -DNDEBUG -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 %INC% -c %%f -o build\sci\%%~nf.o || exit /b 1
    set OBJS=!OBJS! build\sci\%%~nf.o
  )
  ar rcs build\libscintilla.a !OBJS! || exit /b 1
)

rem MinGW links its own default manifest; shadow it with an empty object so ours is the only one.
if not exist build\default-manifest.o (
  type nul > build\empty.c
  gcc -c build\empty.c -o build\default-manifest.o || exit /b 1
)
windres -i src\app.rc -O coff -o build\app.res.o || exit /b 1
g++ -Bbuild\ -std=c++20 -O2 -Wall -Wno-unknown-pragmas -municode -mwindows -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 %INC% ^
  -static -static-libgcc -static-libstdc++ ^
  src\main.cpp src\editor.cpp src\detailpopup.cpp src\latexdocs.cpp src\tabbar.cpp src\pdfview.cpp src\process.cpp src\logparse.cpp src\util.cpp build\app.res.o ^
  build\libscintilla.a ^
  -o TeXJopan.exe ^
  -lcomctl32 -lgdiplus -lole32 -loleaut32 -luuid -lshlwapi -lcomdlg32 -lshell32 -luxtheme -ldwmapi -limm32 -lgdi32 -ladvapi32 -lmsimg32 || exit /b 1
echo Built %~dp0TeXJopan.exe
