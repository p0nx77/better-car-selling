@echo off
setlocal
set "vise_project=%~dp0.."
set "vise_sdk=%vise_project%\third-party\vise"
for /f "usebackq delims=" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "vise_vs=%%I"
if not defined vise_vs exit /b 1
call "%vise_vs%\VC\Auxiliary\Build\vcvars64.bat"
if errorlevel 1 exit /b %errorlevel%
cl.exe /nologo /std:c++20 /O2 /W4 /WX /MT /EHsc /I"%vise_sdk%" /Fo"%vise_project%\build\offline-test.obj" /Fe"%vise_project%\build\offline-test.exe" "%~dp0offline-test.cpp"
if errorlevel 1 exit /b %errorlevel%
"%vise_project%\build\offline-test.exe" "%vise_project%\build\Better car selling.asi" "%~1" defaults
if errorlevel 1 exit /b %errorlevel%
"%vise_project%\build\offline-test.exe" "%vise_project%\build\package\plugins\Better car selling.asi" "%~1" packaged
if errorlevel 1 exit /b %errorlevel%
"%vise_project%\build\offline-test.exe" "%vise_project%\build\package\plugins\Better car selling.asi" "%~1" wrapped
if errorlevel 1 exit /b %errorlevel%
"%vise_project%\build\offline-test.exe" "%vise_project%\build\package\plugins\Better car selling.asi" "%~1" wrapped-alt
if errorlevel 1 exit /b %errorlevel%
powershell.exe -NoProfile -Command "$ErrorActionPreference='Stop'; $source=Join-Path $env:vise_project 'build\package\plugins'; $target=Join-Path $env:vise_project 'build\test-pricing-off'; New-Item -ItemType Directory -Force -Path $target | Out-Null; Copy-Item -LiteralPath (Join-Path $source 'Better car selling.asi') -Destination $target -Force; (Get-Content -LiteralPath (Join-Path $source 'Better car selling.ini') -Raw).Replace('RemoveRepeatSaleDepreciation=1','RemoveRepeatSaleDepreciation=0') | Set-Content -LiteralPath (Join-Path $target 'Better car selling.ini') -Encoding ascii"
if errorlevel 1 exit /b %errorlevel%
"%vise_project%\build\offline-test.exe" "%vise_project%\build\test-pricing-off\Better car selling.asi" "%~1" pricing-off
if errorlevel 1 exit /b %errorlevel%
cl.exe /nologo /std:c++20 /O2 /W4 /WX /MT /EHsc /I"%vise_sdk%" /Fo"%vise_project%\build\vehicle-test.obj" /Fe"%vise_project%\build\vehicle-test.exe" "%~dp0vehicle-test.cpp"
if errorlevel 1 exit /b %errorlevel%
"%vise_project%\build\vehicle-test.exe"
exit /b %errorlevel%
