@echo off
setlocal EnableExtensions

rem Set UE_ENGINE_ROOT to override the local Unreal Engine installation.
if not defined UE_ENGINE_ROOT set "UE_ENGINE_ROOT=C:\Program Files\Epic Games\UE_5.8"
set "RUN_UAT=%UE_ENGINE_ROOT%\Engine\Build\BatchFiles\RunUAT.bat"
set "PROJECT=%~dp0TndaFighter.uproject"
set "RESULT=1"

if not exist "%RUN_UAT%" (
    echo [ERROR] RunUAT.bat not found: "%RUN_UAT%"
    goto Done
)
if not exist "%PROJECT%" (
    echo [ERROR] Project not found: "%PROJECT%"
    goto Done
)

set "TIMESTAMP="
for /f %%T in ('powershell.exe -NoProfile -Command "Get-Date -Format yyyyMMddHHmm"') do set "TIMESTAMP=%%T"
if not defined TIMESTAMP (
    echo [ERROR] Could not generate the timestamp.
    goto Done
)
set "OUTPUT=%~dp0Build\Development-%TIMESTAMP%"
if exist "%OUTPUT%" (
    echo [ERROR] Output already exists: "%OUTPUT%"
    echo Wait until the next minute before packaging again.
    goto Done
)

echo Packaging Win64 Development to "%OUTPUT%"
call "%RUN_UAT%" BuildCookRun -project="%PROJECT%" -noP4 -platform=Win64 -clientconfig=Development -build -cook -stage -pak -iostore -package -archive -archivedirectory="%OUTPUT%" -prereqs -utf8output -unattended
set "RESULT=%ERRORLEVEL%"
if not "%RESULT%"=="0" goto Failed
echo [OK] Package ready: "%OUTPUT%"
goto Done

:Failed
echo [ERROR] Packaging failed with exit code %RESULT%.

:Done
if /I not "%~1"=="--no-pause" pause
exit /b %RESULT%
