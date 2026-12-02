param(
    [ValidateSet("v143","v145")]
    [string]$Toolset = "v143"
)
# ============================================================
#  d3d12book 工具集一键切换脚本
#   新电脑(Visual Studio 2022, v143)  : .\fix_toolset.ps1
#   本机(Visual Studio 2026, v145)    : .\fix_toolset.ps1 -Toolset v145
#  附带：把 dxcompiler.dll / dxil.dll 复制到 bin\，保证运行时可用
# ============================================================

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$utf8 = New-Object System.Text.UTF8Encoding($false)

$projects = Get-ChildItem "$root\Demos" -Recurse -Filter *.vcxproj |
    Where-Object { $_.FullName -notmatch "\\packages\\" }

$count = 0
foreach ($p in $projects) {
    $txt = [System.IO.File]::ReadAllText($p.FullName, $utf8)
    $new = $txt -replace "<PlatformToolset>v14[0-9]</PlatformToolset>", "<PlatformToolset>$Toolset</PlatformToolset>"
    if ($new -ne $txt) {
        [System.IO.File]::WriteAllText($p.FullName, $new, $utf8)
        $count++
        Write-Output ("set " + $Toolset + " : " + $p.Name)
    }
}
Write-Output ("Total projects updated: " + $count)

$dxc = "$root\External\dxc\bin\x64"
if (Test-Path "$dxc\dxcompiler.dll") {
    if (-not (Test-Path "$root\bin")) { New-Item -ItemType Directory -Path "$root\bin" | Out-Null }
    Copy-Item "$dxc\dxcompiler.dll" "$root\bin\" -Force
    Copy-Item "$dxc\dxil.dll" "$root\bin\" -Force
    Write-Output "Copied dxcompiler.dll / dxil.dll to bin\"
}
Write-Output "Done. Open any .sln in Visual Studio, select x64, press F5."
