# Only for this pull request: updates the real 0.1.2, and clicks through Setup with a picture of every page.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing, System.Windows.Forms
$setup = "$PWD\Tahdistin-Windows-x64-Setup.exe"
$silent = '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART'
$dll = "$env:ProgramFiles\Image-Line\FL Studio 2026\Plugins\Fruity\Effects\Tahdistin\Tahdistin_x64.dll"
$app = "$env:ProgramFiles\Tahdistin"
function Gone { for ($k = 0; $k -lt 40 -and (Test-Path $app); $k++) { Start-Sleep -Milliseconds 250 } }
New-Item -ItemType Directory -Force "$env:ProgramFiles\Image-Line\FL Studio 2026\Plugins\Fruity\Effects", "$env:ProgramFiles\Image-Line\FL Studio 2025\Plugins\Fruity\Effects" | Out-Null
Invoke-WebRequest https://github.com/derpmunster/julienne/releases/download/dev/Tahdistin-Windows-x64-Setup.exe -OutFile real.exe
"real old: $((Get-Item real.exe).VersionInfo.FileVersion), exit $((Start-Process "$PWD\real.exe" $silent -Wait -PassThru).ExitCode), app $(Test-Path "$app\Tahdistin.exe"), dll $((Get-Item $dll).Length)"
"new over it: exit $((Start-Process $setup $silent -Wait -PassThru).ExitCode), app $(Test-Path "$app\Tahdistin.exe"), dll $((Get-Item $dll).Length)"
"removed: exit $((Start-Process "$app\unins000.exe" $silent -Wait -PassThru).ExitCode)"; Gone
"left: $(Test-Path $app) $(Test-Path $dll)"
$shell = New-Object -ComObject WScript.Shell
$script:n = 0
function Shot { Start-Sleep -Milliseconds 1200
    $b = [Windows.Forms.Screen]::PrimaryScreen.Bounds; $p = New-Object Drawing.Bitmap $b.Width, $b.Height
    $g = [Drawing.Graphics]::FromImage($p); $g.CopyFromScreen(0, 0, 0, 0, $p.Size); $script:n++; $p.Save("$PWD\setup-$script:n.png") }
function Press([string] $keys) { [void] $shell.AppActivate('Tahdistin 0.'); Start-Sleep -Milliseconds 300; [Windows.Forms.SendKeys]::SendWait($keys) }
Start-Process $setup; Start-Sleep 6; Shot            # welcome
Press '%n'; Shot; Press '%a'; Press '%n'; Shot       # license, components
Press '%n'; Shot; Press '%n'; Shot                   # FL Studio, ready
Press '%i'; Start-Sleep 10; Shot                     # finished
Press '%f'; Start-Sleep 6; Shot
"program after Setup: $(@(Get-Process Tahdistin -ErrorAction SilentlyContinue).Count)"
Get-Process Tahdistin -ErrorAction SilentlyContinue | Stop-Process -Force
foreach ($f in Get-ChildItem setup-*.png) {
    $m = New-Object IO.MemoryStream; $i = [Drawing.Image]::FromFile($f.FullName); $i.Save($m, [Drawing.Imaging.ImageFormat]::Jpeg)
    $t = [Convert]::ToBase64String($m.ToArray())
    for ($k = 0; $k -lt $t.Length; $k += 4000) { Write-Host "PIC $($f.BaseName) $($t.Substring($k, [Math]::Min(4000, $t.Length - $k)))" }
}
exit 0
