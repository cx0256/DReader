@echo off
setlocal
pushd "%~dp0"

set "VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VCVARS%" (
    for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2^>nul`) do (
        if exist "%%i\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%%i\VC\Auxiliary\Build\vcvars64.bat"
    )
)
if not exist "%VCVARS%" (
    echo [ERROR] MSVC 2022 vcvars64.bat not found.
    popd
    exit /b 1
)

call "%VCVARS%" >nul
if errorlevel 1 (
    popd
    exit /b 1
)

if not exist build mkdir build

echo [1/2] Compiling resources (dreader.ico + manifest)...
rc /nologo /fo build\resource.res res\resource.rc
if errorlevel 1 (
    popd
    exit /b 1
)

echo [2/2] Compiling static single-file C++20 Win32 DReader.exe ...
cl /nologo /utf-8 /std:c++20 /O2 /MT /W3 /EHsc /DNOMINMAX /DUNICODE /D_UNICODE /DNDEBUG ^
    /Fo:build\ ^
    src\main.cpp ^
    src\config.cpp ^
    src\bookmark.cpp ^
    src\storage.cpp ^
    src\encoding.cpp ^
    src\epub.cpp ^
    src\book.cpp ^
    src\drawer.cpp ^
    src\dialogs.cpp ^
    src\main_window.cpp ^
    build\resource.res ^
    /link /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF /OUT:build\DReader.exe ^
    user32.lib gdi32.lib shell32.lib comdlg32.lib comctl32.lib advapi32.lib ole32.lib

if errorlevel 1 (
    popd
    exit /b 1
)

echo.
echo [OK] Build succeeded: %~dp0build\DReader.exe
dir build\DReader.exe
popd
endlocal
