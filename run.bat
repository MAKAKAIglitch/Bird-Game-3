@echo off
setlocal EnableExtensions

set "EXIT_CODE=1"
set "PROJECT_DIR=%~dp0"
cd /d "%PROJECT_DIR%"
if errorlevel 1 (
    echo [ERROR] Cannot open the project directory:
    echo "%PROJECT_DIR%"
    goto :finish
)

rem Use a dedicated Visual Studio build folder. This avoids reusing a CMake
rem cache created with Ninja, MinGW, or another generator.
set "BUILD_DIR=%PROJECT_DIR%build-win-msvc"
set "BUILD_JOBS=4"
set "BG3_BUILD_JOLT=OFF"

if not "%BG3_BUILD_JOBS_OVERRIDE%"=="" set "BUILD_JOBS=%BG3_BUILD_JOBS_OVERRIDE%"
if not "%BG3_BUILD_JOLT_OVERRIDE%"=="" set "BG3_BUILD_JOLT=%BG3_BUILD_JOLT_OVERRIDE%"

echo.
echo === Checking build tools ===

where cmake >nul 2>nul
if errorlevel 1 (
    echo [ERROR] CMake was not found in PATH.
    echo Install CMake 3.24 or newer and reopen this window.
    goto :finish
)

where git >nul 2>nul
if errorlevel 1 (
    echo [ERROR] Git was not found in PATH.
    echo Install Git for Windows and reopen this window.
    goto :finish
)

rem Add the Vulkan SDK compiler directory when VULKAN_SDK is configured.
if defined VULKAN_SDK if exist "%VULKAN_SDK%\Bin\glslangValidator.exe" set "PATH=%VULKAN_SDK%\Bin;%PATH%"
where glslangValidator >nul 2>nul
if errorlevel 1 (
    echo [ERROR] glslangValidator was not found.
    echo Install the Vulkan SDK and check the VULKAN_SDK environment variable.
    goto :finish
)

echo.
echo === Bird Game 3: configure ===
echo Project: "%PROJECT_DIR%"
echo Build directory: "%BUILD_DIR%"
echo Generator: Visual Studio 17 2022, x64
echo Configuration: Release
echo Jolt dependency: %BG3_BUILD_JOLT%
echo Parallel jobs: %BUILD_JOBS%
echo.

cmake -S "%PROJECT_DIR%" -B "%BUILD_DIR%" ^
    -G "Visual Studio 17 2022" -A x64 ^
    -DBG3_BUILD_GAME=ON ^
    -DBG3_BUILD_TOOLS=OFF ^
    -DBG3_BUILD_TESTS=OFF ^
    -DBG3_BUILD_JOLT=%BG3_BUILD_JOLT%
if errorlevel 1 goto :configure_failed

echo.
echo === Bird Game 3: build ===
cmake --build "%BUILD_DIR%" --config Release --parallel %BUILD_JOBS% --target birdgame
if errorlevel 1 goto :build_failed

set "GAME_EXE=%BUILD_DIR%\Release\birdgame.exe"
if not exist "%GAME_EXE%" (
    echo [ERROR] Build finished, but the expected executable was not found:
    echo "%GAME_EXE%"
    goto :finish
)

echo.
echo === Starting Bird Game 3 ===
echo Executable: "%GAME_EXE%"
echo.

"%GAME_EXE%" %*
set "EXIT_CODE=%ERRORLEVEL%"
if not "%EXIT_CODE%"=="0" (
    echo.
    echo [ERROR] Bird Game 3 exited with code %EXIT_CODE%.
) else (
    echo.
    echo Bird Game 3 closed normally.
)
goto :finish

:configure_failed
echo.
echo [ERROR] CMake configuration failed.
echo Check the compiler, Visual Studio 2022 installation, Vulkan SDK and network connection.
goto :finish

:build_failed
echo.
echo [ERROR] Compilation failed. The compiler diagnostics are shown above.
goto :finish

:finish
echo.
if /I "%BG3_NO_PAUSE%"=="1" (
    echo BG3_NO_PAUSE=1: leaving the terminal without a pause.
) else (
    echo Press any key to close this window...
    pause >nul
)
endlocal & exit /b %EXIT_CODE%
