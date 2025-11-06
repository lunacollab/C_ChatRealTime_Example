@echo off
echo Installing dependencies with vcpkg...
vcpkg install --triplet x64-windows

if exist build rmdir /s /q build
mkdir build
cd build

if "%CMAKE_TOOLCHAIN_FILE%"=="" (
    for /f "tokens=*" %%i in ('where vcpkg 2^>nul') do (
        set VCPKG_EXE=%%i
        goto found
    )
    echo INFO: vcpkg not found in PATH, trying to use global integration...
    goto cmake_build
    :found
    for %%j in ("%VCPKG_EXE%") do set VCPKG_DIR=%%~dpj
    set CMAKE_TOOLCHAIN_FILE=%VCPKG_DIR%scripts\buildsystems\vcpkg.cmake
)

:cmake_build
where mingw32-make >nul 2>&1
if %ERRORLEVEL% EQU 0 (
    set CMAKE_MAKE_PROGRAM=mingw32-make
) else (
    where make >nul 2>&1
    if %ERRORLEVEL% EQU 0 (
        set CMAKE_MAKE_PROGRAM=make
    )
)

if "%CMAKE_TOOLCHAIN_FILE%"=="" (
    cmake .. -G "Visual Studio 17 2022" -A x64
) else (
    cmake .. -G "Visual Studio 17 2022" -A x64 -DCMAKE_TOOLCHAIN_FILE=%CMAKE_TOOLCHAIN_FILE%
)
if %ERRORLEVEL% EQU 0 (
    cmake --build . --config Release
)
cd ..
