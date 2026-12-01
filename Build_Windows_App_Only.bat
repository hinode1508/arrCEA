@echo off
setlocal
cd /d "%~dp0"
where cmake >nul 2>&1 || (echo CMake not found. Install CMake and Visual Studio C++ build tools. & exit /b 1)
cmake -S . -B build_windows_app_only -G "Visual Studio 17 2022" -A x64 || exit /b 1
cmake --build build_windows_app_only --config Release || exit /b 1
ctest --test-dir build_windows_app_only -C Release --output-on-failure || exit /b 1
cmake --install build_windows_app_only --config Release --prefix "%CD%\dist_windows_app" || exit /b 1
echo Installed arrCEA application in dist_windows_app. Application only; select a separately built CEA executable or API worker.
