@echo off
setlocal EnableExtensions

cd /d "%~dp0"
if errorlevel 1 (
    echo [ERROR] Cannot open the project directory.
    exit /b 1
)

set "BUILD_DIR=%~dp0build"
set "BUILD_JOBS=4"
set "BG3_BUILD_JOLT=OFF"

if not "%BG3_BUILD_JOBS_OVERRIDE%"=="" set "BUILD_JOBS=%BG3_BUILD_JOBS_OVERRIDE%"
if not "%BG3_BUILD_JOLT_OVERRIDE%"=="" set "BG3_BUILD_JOLT=%BG3_BUILD_JOLT_OVERRIDE%"

where cmake >nul 2>nul
if errorlevel 1 (
    echo [ERROR] CMake was not found. Install CMake 3.24 or newer and add it to PATH.
    exit /b 1
)

where git >nul 2>nul
if errorlevel 1 (
    echo [ERROR] Git was not found. Install Git and add it to PATH.
    exit /b 1
)

if defined VULKAN_SDK if exist "%VULKAN_SDK%\Bin" set "PATH=%VULKAN_SDK%\Bin;%PATH%"
where glslangValidator >nul 2>nul
if errorlevel 1 (
    echo [ERROR] glslangValidator was not found.
    echo Install the official Vulkan SDK and make sure VULKAN_SDK\Bin is in PATH.
    exit /b 1
)

echo.
echo === Bird Game 3: configure ===
echo Build directory: "%BUILD_DIR%"
echo Configuration: Release
echo Jolt dependency: %BG3_BUILD_JOLT%
echo Parallel jobs: %BUILD_JOBS%
echo.

cmake -S "%~dp0" -B "%BUILD_DIR%" ^
    -DCMAKE_BUILD_TYPE=Release ^
    -DBG3_BUILD_GAME=ON ^
    -DBG3_BUILD_TOOLS=ON ^
    -DBG3_BUILD_TESTS=ON ^
    -DBG3_BUILD_JOLT=%BG3_BUILD_JOLT%
if errorlevel 1 goto :configure_failed

echo.
echo === Bird Game 3: build ===
cmake --build "%BUILD_DIR%" --config Release --parallel %BUILD_JOBS% --target birdgame
if errorlevel 1 goto :build_failed

set "GAME_EXE=%BUILD_DIR%\Release\birdgame.exe"
if not exist "%GAME_EXE%" set "GAME_EXE=%BUILD_DIR%\birdgame.exe"
if not exist "%GAME_EXE%" (
    echo [ERROR] Build completed but birdgame.exe was not found.
    exit /b 1
)

echo.
echo === Starting Bird Game 3 ===
echo Executable: "%GAME_EXE%"
echo.

"%GAME_EXE%" %*
set "GAME_EXIT_CODE=%ERRORLEVEL%"
exit /b %GAME_EXIT_CODE%

:configure_failed
echo.
echo [ERROR] CMake configuration failed. Check the Vulkan SDK, compiler and Git installation.
exit /b 1

:build_failed
echo.
echo [ERROR] Compilation failed. See the compiler output above.
exit /b 1
