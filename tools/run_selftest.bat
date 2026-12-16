@echo off
rem Runs the headless regression matrix: 3 presets x 3 seeds.
rem Every case must print DETERMINISM / BLOCKTEST / INPUTTEST / M5TEST /
rem M6M7TEST / COMBATTEST / SYNERGYTEST / SHOPTEST / GUARDTEST / THRESHOLDS = PASS.
setlocal EnableDelayedExpansion
chcp 65001 >nul

set "ROOT=%~dp0.."
set "EXE=%ROOT%\bin\LitShapes_debug64.exe"

if not exist "%EXE%" (
    echo [ERROR] Missing %EXE%
    echo Build first: build_C8.bat
    exit /b 1
)

set "FAIL=0"
pushd "%ROOT%\bin"

for %%P in (0 1 2) do (
    for %%S in (20261209 424242 777) do (
        set "LOG=%TEMP%\hollowring_selftest_%%P_%%S.txt"
        "%EXE%" --selftest --seed=%%S --preset=%%P > "!LOG!" 2>&1
        if errorlevel 1 set "FAIL=1"
        echo ---- preset=%%P seed=%%S ----
        findstr /C:"kills=" /C:"DETERMINISM" /C:"BLOCKTEST" /C:"INPUTTEST" /C:"M5TEST" /C:"M6M7TEST" /C:"COMBATTEST" /C:"SYNERGYTEST" /C:"SHOPTEST" /C:"GUARDTEST" /C:"THRESHOLDS" "!LOG!"
    )
)

popd

if "%FAIL%"=="1" (
    echo.
    echo [FAILED] One or more selftest cases failed.
    exit /b 1
)

echo.
echo [OK] Selftest matrix passed: 3 presets x 3 seeds.
exit /b 0
