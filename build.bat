@echo off
rem Builds ddraw.dll, d3drm.dll and the launcher SuperTaxiDriver.exe (Visual Studio 2022 with C++ and its CMake)
rem and copies them into game\.
setlocal
set CMAKE=cmake
where cmake >nul 2>nul || set CMAKE="C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
%CMAKE% -S "%~dp0wrapper" -B "%~dp0wrapper\build" -A Win32 || exit /b 1
%CMAKE% --build "%~dp0wrapper\build" --config Release -- /m /v:minimal || exit /b 1
if exist "%~dp0game\STDriver.exe" (
    copy /y "%~dp0wrapper\build\ddraw\Release\ddraw.dll" "%~dp0game\" >nul
    copy /y "%~dp0wrapper\build\ddraw\Release\d3drm.dll" "%~dp0game\" >nul
    copy /y "%~dp0wrapper\build\ddraw\Release\SuperTaxiDriver.exe" "%~dp0game\" >nul
    if not exist "%~dp0game\SuperTaxiRevived.ini" copy "%~dp0wrapper\SuperTaxiRevived.ini" "%~dp0game\" >nul
    echo Copied ddraw.dll, d3drm.dll and SuperTaxiDriver.exe into game\
)
