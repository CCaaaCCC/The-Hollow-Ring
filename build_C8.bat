@echo off
setlocal
chcp 65001 >nul

set "VS=C:\Program Files\Microsoft Visual Studio\18\Community"
set "MSB=%VS%\MSBuild\Current\Bin\MSBuild.exe"
set "ROOT=%~dp0"

if not exist "%MSB%" (
    echo [ERROR] MSBuild not found: %MSB%
    echo Edit the VS path at the top of this script.
    pause
    exit /b 1
)

call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul

echo ============================================
echo  Building C8_LitShapes  [Debug x64]
echo  Project: %ROOT%Demos\C8_LitShapes\LitShapes.sln
echo ============================================
"%MSB%" "%ROOT%Demos\C8_LitShapes\LitShapes.sln" -p:Configuration=Debug -p:Platform=x64 -m -v:m -nologo
if errorlevel 1 goto fail

rem Keep the runtime assets in bin\ in case it was cleaned.
if not exist "%ROOT%bin\Shaders" mkdir "%ROOT%bin\Shaders"
if not exist "%ROOT%bin\Models" mkdir "%ROOT%bin\Models"
if not exist "%ROOT%bin\D3D12" mkdir "%ROOT%bin\D3D12"
copy /Y "%ROOT%Shaders\*.hlsl" "%ROOT%bin\Shaders\" >nul
copy /Y "%ROOT%Shaders\*.h" "%ROOT%bin\Shaders\" >nul
copy /Y "%ROOT%Models\skull.txt" "%ROOT%bin\Models\" >nul
if not exist "%ROOT%bin\Models\skull" mkdir "%ROOT%bin\Models\skull"
xcopy /Y /Q "%ROOT%Models\skull\*.txt" "%ROOT%bin\Models\skull\" >nul
if not exist "%ROOT%bin\Models\player" mkdir "%ROOT%bin\Models\player"
xcopy /Y /Q "%ROOT%Models\player\*.txt" "%ROOT%bin\Models\player\" >nul
if not exist "%ROOT%bin\Models\player_skinned" mkdir "%ROOT%bin\Models\player_skinned"
xcopy /Y /Q "%ROOT%Models\player_skinned\*.txt" "%ROOT%bin\Models\player_skinned\" >nul
if not exist "%ROOT%bin\Models\player_skinned_v2" mkdir "%ROOT%bin\Models\player_skinned_v2"
xcopy /Y /Q "%ROOT%Models\player_skinned_v2\*.txt" "%ROOT%bin\Models\player_skinned_v2\" >nul
xcopy /Y /Q /I /E "%ROOT%Models\props\*" "%ROOT%bin\Models\props\" >nul
if not exist "%ROOT%bin\Textures" mkdir "%ROOT%bin\Textures"
copy /Y "%ROOT%Textures\*.png" "%ROOT%bin\Textures\" >nul
xcopy /Y /Q /I "%ROOT%Models\zombie\*.txt" "%ROOT%bin\Models\zombie\" >nul
for %%D in (warden lich boss zombie_v2 lich_v2 boss_v2) do (
    if not exist "%ROOT%bin\Models\%%D" mkdir "%ROOT%bin\Models\%%D"
    xcopy /Y /Q "%ROOT%Models\%%D\*.txt" "%ROOT%bin\Models\%%D\" >nul
)
if not exist "%ROOT%bin\Models\warden_skinned" mkdir "%ROOT%bin\Models\warden_skinned"
xcopy /Y /Q "%ROOT%Models\warden_skinned\*.txt" "%ROOT%bin\Models\warden_skinned\" >nul
set "D3D12BIN=%ROOT%Demos\C8_LitShapes\packages\Microsoft.Direct3D.D3D12.1.610.4\build\native\bin\x64"
if not exist "%D3D12BIN%\D3D12Core.dll" (
    echo [ERROR] NuGet package Microsoft.Direct3D.D3D12 is not restored.
    echo         Missing: %D3D12BIN%\D3D12Core.dll
    echo         Restore packages before building, otherwise the game crashes on startup.
    pause
    exit /b 1
)
copy /Y "%ROOT%External\dxc\bin\x64\dxcompiler.dll" "%ROOT%bin\" >nul
copy /Y "%ROOT%External\dxc\bin\x64\dxil.dll" "%ROOT%bin\" >nul
copy /Y "%D3D12BIN%\D3D12Core.dll" "%ROOT%bin\D3D12\" >nul
copy /Y "%D3D12BIN%\d3d12SDKLayers.dll" "%ROOT%bin\D3D12\" >nul

echo.
echo [OK] Output: %ROOT%bin\LitShapes_debug64.exe
echo Run it from inside the bin folder.
pause
exit /b 0

:fail
echo.
echo [FAILED] See the errors above.
pause
exit /b 1
