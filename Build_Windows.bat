@echo off
setlocal
cd /d "%~dp0"
rem Run in x64 Intel oneAPI + Visual Studio developer command prompt.
for %%I in (cmake ninja ifx cl) do (
  where %%I >nul 2>&1 || (echo Missing %%I. See README for prerequisites. & exit /b 1)
)
if not exist "cea-3.3.4\CMakeLists.txt" (
  cmake -E tar xf cea-3.3.4.zip || exit /b 1
)
set "DIST=%CD%\dist_windows"
set "PREFIX=%DIST%\cea"
cmake -S cea-3.3.4 -B build_windows_cea -G Ninja -DCMAKE_C_COMPILER=cl -DCMAKE_Fortran_COMPILER=ifx -DCMAKE_BUILD_TYPE=Release -DCEA_BUILD_TESTING=OFF -DCEA_ENABLE_BIND_C=ON -DCEA_ENABLE_BIND_PYTHON=OFF -DCEA_ENABLE_BIND_MATLAB=OFF "-DCMAKE_INSTALL_PREFIX=%PREFIX%" || exit /b 1
cmake --build build_windows_cea || exit /b 1
cmake --install build_windows_cea || exit /b 1
cmake -S api_worker -B build_windows_worker -G Ninja -DCMAKE_CXX_COMPILER=cl -DCMAKE_BUILD_TYPE=Release -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded "-DCEA_ROOT=%PREFIX%" "-DCMAKE_INSTALL_PREFIX=%PREFIX%" || exit /b 1
cmake --build build_windows_worker || exit /b 1
cmake --install build_windows_worker || exit /b 1
if exist "%PREFIX%\lib\*.dll" copy /Y "%PREFIX%\lib\*.dll" "%PREFIX%\bin\" >nul || exit /b 1
copy /Y cea-3.3.4\LICENSE.txt "%PREFIX%\LICENSE.txt" >nul || exit /b 1
copy /Y cea-3.3.4\NOTICE.txt "%PREFIX%\NOTICE.txt" >nul || exit /b 1
cmake -S . -B build_windows_app -G "Visual Studio 17 2022" -A x64 -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded "-DARRCEA_TEST_WORKER=%PREFIX%\bin\arrcea_api_worker.exe" "-DARRCEA_TEST_CLI=%PREFIX%\bin\cea.exe" "-DARRCEA_TEST_DATA=%PREFIX%\data" || exit /b 1
cmake --build build_windows_app --config Release || exit /b 1
ctest --test-dir build_windows_app -C Release --output-on-failure || exit /b 1
cmake --install build_windows_app --config Release --prefix "%DIST%" || exit /b 1
pushd "%DIST%" || exit /b 1
cmake -E tar cf "%DIST%/../arrCEA-windows-x64.zip" --format=zip -- arrCEA.exe arrcea_batch.exe cea README.md LICENSE NOTICE.md docs examples tools
set "PACKAGE_STATUS=%ERRORLEVEL%"
popd
if not "%PACKAGE_STATUS%"=="0" exit /b %PACKAGE_STATUS%
cmake "-DARCHIVE=%CD%\arrCEA-windows-x64.zip" "-DWORK_DIR=%CD%\build_windows_app\package_check_%RANDOM%_%RANDOM%" -P tools/Verify_Distribution.cmake || exit /b 1
echo Installed arrCEA and CEA in dist_windows. Created arrCEA-windows-x64.zip.
