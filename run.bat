@echo off
setlocal EnableExtensions

set "EXIT_CODE=1"
rem Resolve the script directory without a trailing backslash. A trailing
rem backslash inside a quoted CMake -S argument escapes the closing quote on Windows.
for %%I in ("%~dp0.") do set "PROJECT_DIR=%%~fI"
cd /d "%PROJECT_DIR%"
if errorlevel 1 (
    echo [ERROR] Cannot open the project directory:
    echo "%PROJECT_DIR%"
    goto :finish
)

rem Use a dedicated Visual Studio build folder. This avoids reusing a CMake
rem cache created with Ninja, MinGW, or another generator.
set "BUILD_DIR=%PROJECT_DIR%\build-win-msvc"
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

rem Find an existing Vulkan SDK, including installations made after this
rem command window was opened.
call :configure_vulkan_sdk
where glslangValidator >nul 2>nul
if errorlevel 1 (
    call :install_vulkan_sdk
    if errorlevel 1 goto :finish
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

:configure_vulkan_sdk
rem Prefer a working environment variable from the current process.
if defined VULKAN_SDK if exist "%VULKAN_SDK%\Bin\glslangValidator.exe" goto :vulkan_sdk_ready
set "VULKAN_SDK="
if defined VK_SDK_PATH if exist "%VK_SDK_PATH%\Bin\glslangValidator.exe" set "VULKAN_SDK=%VK_SDK_PATH%"
if defined VULKAN_SDK goto :vulkan_sdk_ready

rem The LunarG installer writes VULKAN_SDK at machine scope. Read it again
rem because a running CMD process does not automatically receive new variables.
for /f "tokens=1,2,*" %%A in ('reg query "HKLM\SYSTEM\CurrentControlSet\Control\Session Manager\Environment" /v VULKAN_SDK 2^>nul') do if /I "%%A"=="VULKAN_SDK" set "VULKAN_SDK=%%C"
if defined VULKAN_SDK if exist "%VULKAN_SDK%\Bin\glslangValidator.exe" goto :vulkan_sdk_ready
set "VULKAN_SDK="

rem Fall back to the installer's documented default directory.
for /f "delims=" %%D in ('dir /b /ad /o-n "C:\VulkanSDK" 2^>nul') do (
    if not defined VULKAN_SDK if exist "C:\VulkanSDK\%%D\Bin\glslangValidator.exe" set "VULKAN_SDK=C:\VulkanSDK\%%D"
)

:vulkan_sdk_ready
if defined VULKAN_SDK if exist "%VULKAN_SDK%\Bin\glslangValidator.exe" set "PATH=%VULKAN_SDK%\Bin;%PATH%"
exit /b 0

:install_vulkan_sdk
where winget >nul 2>nul
if errorlevel 1 (
    echo [ERROR] glslangValidator was not found and WinGet is unavailable.
    echo Install the official LunarG Vulkan SDK from:
    echo https://vulkan.lunarg.com/sdk/home
    exit /b 1
)

echo.
echo The Vulkan SDK is missing. Bird Game 3 needs its headers, loader
echo development files and glslangValidator to build the game.
echo The official SDK download is about 300 MB and needs roughly 1 GB of disk space.
echo WinGet installs the machine-wide SDK and may request administrator approval.
echo.
choice /C YN /N /M "Install the official Vulkan SDK now? [Y/N]: "
if errorlevel 2 (
    echo.
    echo Vulkan SDK installation skipped.
    exit /b 1
)

echo.
echo === Installing Vulkan SDK from the WinGet package source ===
winget install --exact --id KhronosGroup.VulkanSDK --accept-source-agreements --accept-package-agreements
if errorlevel 1 (
    echo.
    echo [ERROR] Vulkan SDK installation failed or was cancelled.
    echo You can install it manually from https://vulkan.lunarg.com/sdk/home
    exit /b 1
)

call :configure_vulkan_sdk
where glslangValidator >nul 2>nul
if errorlevel 1 (
    echo.
    echo [ERROR] The SDK installer finished, but glslangValidator is still unavailable.
    echo Restart Windows or install the SDK manually from https://vulkan.lunarg.com/sdk/home
    exit /b 1
)

echo Vulkan SDK detected: "%VULKAN_SDK%"
exit /b 0
