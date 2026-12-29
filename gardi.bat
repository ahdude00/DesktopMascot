@echo off
rem Gardi'yi derler ve calistirir. Cift tiklaman yeterli.
rem   gardi.bat          derle ve calistir
rem   gardi.bat temiz    once build klasorunu siler, bastan derler
rem Qt baska bir yerdeyse once: set QT_KLASOR=D:\Qt\6.8.0\msvc2022_64
setlocal EnableExtensions
cd /d "%~dp0"
title Gardi

rem ---- CMake
set "CMAKE="
for %%C in (cmake.exe) do if not "%%~$PATH:C"=="" set "CMAKE=%%~$PATH:C"
if not defined CMAKE if exist "%ProgramFiles%\CMake\bin\cmake.exe" set "CMAKE=%ProgramFiles%\CMake\bin\cmake.exe"
set "VSDIR="
set "VSKUR=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
if exist "%VSKUR%\vswhere.exe" (
    pushd "%VSKUR%"
    for /f "delims=" %%V in ('vswhere.exe -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath') do set "VSDIR=%%V"
    popd
)
if not defined CMAKE if defined VSDIR if exist "%VSDIR%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" set "CMAKE=%VSDIR%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if not defined CMAKE for %%D in (C D) do if exist "%%D:\Qt\Tools\CMake_64\bin\cmake.exe" set "CMAKE=%%D:\Qt\Tools\CMake_64\bin\cmake.exe"
if not defined CMAKE (
    echo CMake bulunamadi. Visual Studio Installer'dan "C++ ile masaustu gelistirme" is yukunu kur.
    goto hata
)

if /i "%~1"=="temiz" if exist "build\CMakeCache.txt" (
    echo build klasoru siliniyor...
    taskkill /im Gardi.exe /f >nul 2>&1
    rmdir /s /q build
)

rem ---- Ayri depodaki baglanti parcasi (gardi-link)
if exist ".git" git submodule update --init >nul 2>&1
if not exist "gardi-link\CMakeLists.txt" (
    echo gardi-link klasoru bos. Git kurulu ve internet acikken su komutu calistir:
    echo    git submodule update --init
    goto hata
)

rem ---- Ilk kurulum: Qt'yi bul, projeyi hazirla
if exist "build\CMakeCache.txt" goto derle
set "QT=%QT_KLASOR%"
rem Qt dogrudan bir klasore kurulmus olabilir (C:\Qt6 gibi) ya da surum klasorleri icinde durur (C:\Qt\6.x)
if not defined QT for %%D in (C D) do if exist "%%D:\Qt6\lib\cmake\Qt6Multimedia\Qt6MultimediaConfig.cmake" set "QT=%%D:\Qt6"
if not defined QT call :qtbul "%USERPROFILE%\Qt"
if not defined QT call :qtbul "D:\Qt"
if not defined QT call :qtbul "C:\Qt"
if not defined QT if not defined Qt6_DIR if not defined CMAKE_PREFIX_PATH (
    echo Qt 6 bulunamadi. Qt kurucusundan MSVC 64-bit paketini ve "Qt Multimedia" eklentisini kur.
    echo Baska bir klasordeyse soyle calistir:
    echo    set QT_KLASOR=D:\Qt\6.8.0\msvc2022_64
    echo    gardi.bat
    goto hata
)
if not defined VSDIR (
    echo Visual Studio'nun C++ araclari bulunamadi. Visual Studio Installer'dan
    echo "C++ ile masaustu gelistirme" is yukunu kur.
    goto hata
)
if defined QT echo Qt: %QT%
if defined QT (
    "%CMAKE%" -S . -B build -A x64 "-DCMAKE_PREFIX_PATH=%QT%"
) else (
    "%CMAKE%" -S . -B build -A x64
)
if errorlevel 1 (
    if exist "build\CMakeCache.txt" del "build\CMakeCache.txt"
    echo Proje hazirlanamadi, ayrintisi yukarida.
    goto hata
)

:derle
rem ---- Ninja ya da NMake ile hazirlanmis bir build varsa derleyici ortami gerekir
set "GEN="
for /f "tokens=2 delims==" %%G in ('findstr /b /c:"CMAKE_GENERATOR:INTERNAL" build\CMakeCache.txt') do set "GEN=%%G"
set "VCGEREK="
if /i "%GEN:~0,5%"=="Ninja" set "VCGEREK=1"
if /i "%GEN:~0,5%"=="NMake" set "VCGEREK=1"
if defined VCGEREK if not defined VCINSTALLDIR if defined VSDIR if exist "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul

rem Calisan Gardi exe dosyasini kilitler: once kapat
taskkill /im Gardi.exe /f >nul 2>&1
echo Derleniyor... (ilk seferde birkac dakika surebilir)
"%CMAKE%" --build build --config Release --parallel
if errorlevel 1 (
    echo Derleme basarisiz, hatalar yukarida.
    goto hata
)

rem ---- Calistir
set "EXE="
for %%E in ("build\bin\Release\Gardi.exe" "build\bin\Gardi.exe") do if not defined EXE if exist %%E set "EXE=%%~fE"
if not defined EXE (
    echo Derleme bitti ama Gardi.exe bulunamadi.
    goto hata
)
for %%E in ("%EXE%") do set "KLASOR=%%~dpE"
start "" "%EXE%"
echo.
echo Gardi calisiyor: %EXE%
echo Claude Code hook'lari icin: %KLASOR%gardi-notify.exe
timeout /t 6 >nul 2>&1
exit /b 0

:hata
echo.
pause
exit /b 1

rem Verilen klasordeki 6.x surumlerinden Multimedia'si olan sonuncuyu QT'ye yazar
:qtbul
if not exist "%~1\" exit /b 0
pushd "%~1"
for /d %%Q in (6.*) do (
    if exist "%%Q\msvc2019_64\lib\cmake\Qt6Multimedia\Qt6MultimediaConfig.cmake" set "QT=%~1\%%Q\msvc2019_64"
    if exist "%%Q\msvc2022_64\lib\cmake\Qt6Multimedia\Qt6MultimediaConfig.cmake" set "QT=%~1\%%Q\msvc2022_64"
)
popd
exit /b 0
