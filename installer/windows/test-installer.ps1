# Installs, updates and removes the finished Windows installer on a throwaway machine and checks
# what is there after each step. It writes to Program Files: never run it on a PC you use.
param(
    [Parameter(Mandatory)] [string] $Setup,      # the installer
    [Parameter(Mandatory)] [string] $OldSetup,   # the same, built with a lower version number
    [Parameter(Mandatory)] [string] $Version,
    [Parameter(Mandatory)] [string] $FlHost,     # the plugin's stand-in for FL Studio
    [string] $Name = 'Julienne',
    [string] $Kind = 'Generators',               # the folder of FL Studio it belongs in
    [switch] $HasApp                             # Setup has a program too, and the old one hasn't
)
$ErrorActionPreference = 'Stop'

$app = "$env:ProgramFiles\$Name"
$imageLine = "$env:ProgramFiles\Image-Line"
$fl = @("$imageLine\FL Studio 2025", "$imageLine\FL Studio 2026")
$folders = $fl | ForEach-Object { "$_\Plugins\Fruity\$Kind\$Name" }
$plugins = $folders | ForEach-Object { "$_\${Name}_x64.dll" }
$guide = "$env:ProgramData\Microsoft\Windows\Start Menu\Programs\$Name User's Guide.lnk"
$exe = "$app\$Name.exe"
$programs = @($exe, "$env:ProgramData\Microsoft\Windows\Start Menu\Programs\$Name.lnk")
$parts = if ($HasApp) { @('app', 'plugin') } else { @('plugin') }
$id = [regex]::Match((Get-Content -Raw "$PSScriptRoot\$Name.iss"), 'PluginId "\{(\{.+?\})"').Groups[1].Value
$uninstallKey = "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\${id}_is1"
$failed = 0

function Check([bool] $ok, [string] $what) {
    if ($ok) { Write-Host "  ok    $what" } else { Write-Host "::error::$what"; $script:failed++ }
}
function Run([string] $exe, [string[]] $arguments) {
    (Start-Process -FilePath $exe -ArgumentList $arguments -Wait -PassThru).ExitCode
}
function Install([string] $exe, [string[]] $more = @()) {
    $log = "$env:RUNNER_TEMP\install.log"
    $code = Run $exe (@('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/LOG=`"$log`"") + $more)
    if ($code -ne 0) { Get-Content $log | Select-Object -Last 15 | Write-Host }
    $code
}
function Remove-Plugin {
    $code = Run "$app\unins000.exe" @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART')
    # The uninstaller hands over to a copy of itself, which takes a moment to clear the last files.
    for ($k = 0; $k -lt 40 -and (Test-Path $app); $k++) { Start-Sleep -Milliseconds 250 }
    $code
}
function CheckAll([string] $wanted, [string[]] $has = $parts) {
    foreach ($f in @("$app\$Name Users Guide.pdf", $guide, "$app\LICENSE.txt", "$app\THIRD_PARTY_NOTICES.txt")) { Check (Test-Path -LiteralPath $f -PathType Leaf) $f }
    foreach ($f in $plugins) { Check ((Test-Path -LiteralPath $f) -eq ($has -contains 'plugin')) "$(if ($has -contains 'plugin') { 'there' } else { 'not there' }): $f" }
    foreach ($f in $programs) { Check ((Test-Path -LiteralPath $f) -eq ($has -contains 'app')) "$(if ($has -contains 'app') { 'there' } else { 'not there' }): $f" }
    $entry = Get-ItemProperty $uninstallKey
    Check ($entry.DisplayName -eq $Name -and $entry.DisplayVersion -eq $wanted) "listed in Windows as $($entry.DisplayName) $($entry.DisplayVersion)"
}
function CheckNothing {
    foreach ($f in @($app, $guide, $uninstallKey) + $programs + $folders) { Check (-not (Test-Path -LiteralPath $f)) "gone: $f" }
}

foreach ($f in $fl) { New-Item -ItemType Directory -Force "$f\Plugins\Fruity\$Kind" | Out-Null }

Write-Host '== A clean machine'
Check ((Install $Setup) -eq 0) 'installs without a question'
CheckAll $Version
& $FlHost $plugins[1] | Select-Object -Last 2 | Write-Host
Check ($LASTEXITCODE -eq 0) 'the installed plugin works in the test host'
Check ((Remove-Plugin) -eq 0) 'removes itself without a question'
CheckNothing

Write-Host '== Over a copy made by hand from a zip'
New-Item -ItemType Directory -Force $folders[1] | Out-Null
Set-Content $plugins[1] 'an old one'
Check ((Install $Setup) -eq 0) 'installs'
CheckAll $Version
Check ((Get-Item $plugins[1]).Length -gt 100000) 'the old one is replaced'
Check ((Remove-Plugin) -eq 0) 'removes itself'
CheckNothing

Write-Host '== Over an earlier version'
Check ((Install $OldSetup) -eq 0) 'the earlier one installs'
CheckAll '0.0.1' @('plugin')
Check ((Install $Setup) -eq 0) 'the new one installs over it'
CheckAll $Version

Write-Host '== While FL Studio has it open'
$holder = [IO.File]::Open($plugins[0], 'Open', 'Read', 'Read')
$code = Install $OldSetup @('/NOCLOSEAPPLICATIONS')
$holder.Close()
Check ($code -ne 0) "stops (exit code $code)"
Check ((Get-ItemProperty $uninstallKey).DisplayVersion -eq $Version) 'the installed version is still the same'
Check ((Remove-Plugin) -eq 0) 'removes itself'
CheckNothing

if ($HasApp) {
    foreach ($part in 'app', 'plugin') {
        Write-Host "== Only the $part"
        Check ((Install $Setup @("/COMPONENTS=$part")) -eq 0) 'installs'
        CheckAll $Version @($part)
        Check ((Install $Setup) -eq 0) 'installs again, without being told what'
        CheckAll $Version @($part)
        Check ((Install $Setup @('/COMPONENTS=app,plugin')) -eq 0) 'adds the other one'
        CheckAll $Version
        Check ((Install $Setup @("/COMPONENTS=$part")) -eq 0) 'installs only that one again'
        CheckAll $Version
        Check ((Remove-Plugin) -eq 0) 'removes itself'
        CheckNothing
    }

    Write-Host '== While the program is open'
    # Two seconds of a tone, so that there is a take to keep.
    $take = "$env:RUNNER_TEMP\a take.wav"
    $to = [IO.BinaryWriter]::new([IO.File]::Create($take))
    $to.Write([Text.Encoding]::ASCII.GetBytes('RIFF')); $to.Write([int] (36 + 176400)); $to.Write([Text.Encoding]::ASCII.GetBytes('WAVEfmt '))
    $to.Write([int] 16); $to.Write([int16] 1); $to.Write([int16] 1); $to.Write([int] 44100); $to.Write([int] 88200); $to.Write([int16] 2); $to.Write([int16] 16)
    $to.Write([Text.Encoding]::ASCII.GetBytes('data')); $to.Write([int] 176400)
    for ($k = 0; $k -lt 88200; $k++) { $to.Write([int16] (8000 * [Math]::Sin($k * 0.03))) }
    $to.Close()
    $kept = "$env:LOCALAPPDATA\$Name\Latest take\Latest take.tahdistin"
    Check (-not (Test-Path $kept)) 'nobody has a take here'
    function Open([string[]] $file) {
        $p = if ($file) { Start-Process $exe -ArgumentList $file -PassThru } else { Start-Process $exe -PassThru }
        for ($k = 0; $k -lt 80 -and -not $p.HasExited -and $p.MainWindowHandle -eq 0; $k++) { Start-Sleep -Milliseconds 250; $p.Refresh() }
        Check (-not $p.HasExited -and $p.MainWindowHandle -ne 0) 'the installed program opens'
        $p
    }
    Check ((Install $Setup) -eq 0) 'installs'
    $program = (Open "`"$take`"")[-1]
    for ($k = 0; $k -lt 80 -and -not (Test-Path $kept); $k++) { Start-Sleep -Milliseconds 250 }
    $code = Install $Setup @('/NOCLOSEAPPLICATIONS')
    Check ($code -ne 0 -and -not $program.HasExited) "stops, and leaves the program open (exit code $code)"
    $code = Remove-Plugin
    Check ($code -ne 0 -and -not $program.HasExited) "doesn't remove it either (exit code $code)"
    CheckAll $Version
    Check ((Install $Setup) -eq 0) 'installs when it may close the program'
    Check ($program.WaitForExit(5000)) 'which closed'
    CheckAll $Version
    Check (Test-Path $kept) 'and kept its take'
    $size = (Get-Item $kept).Length
    $program = (Open)[-1]
    $program.CloseMainWindow() | Out-Null
    Check ($program.WaitForExit(10000)) 'the new one closes too'
    # Windows, or a virus scanner, may hold the program for a moment after it was closed.
    $holding = "$env:RUNNER_TEMP\holding"
    $holder = Start-Process powershell -PassThru -ArgumentList '-NoProfile', '-Command', "`"`$f = [IO.File]::Open('$exe', 'Open', 'Read', 'Read'); Set-Content '$holding' 1; Start-Sleep 2; `$f.Close()`""
    for ($k = 0; $k -lt 120 -and -not (Test-Path $holding); $k++) { Start-Sleep -Milliseconds 250 }
    Check ((Test-Path $holding) -and -not $holder.HasExited) 'something still holds it for two seconds'
    Check ((Remove-Plugin) -eq 0) 'removes itself'
    CheckNothing
    Check ((Test-Path $kept) -and (Get-Item $kept).Length -ge $size) 'the latest take is still there'
    Remove-Item -Recurse -Force "$env:LOCALAPPDATA\$Name"

    Write-Host '== With nothing ticked'
    Check ((Install $Setup @('/COMPONENTS=""')) -ne 0) 'stops'
    CheckNothing
}

Write-Host '== Without FL Studio'
Remove-Item -Recurse -Force $imageLine
if ($HasApp) {
    Check ((Install $Setup) -eq 0) 'installs the program'
    CheckAll $Version @('app')
    Check ((Remove-Plugin) -eq 0) 'removes itself'
    CheckNothing
    Check ((Install $Setup @('/COMPONENTS=app,plugin')) -ne 0) 'stops when the plugin is ticked, because there is nowhere to put it'
} else {
    Check ((Install $Setup) -ne 0) 'stops, because there is nowhere to put it'
}
CheckNothing

Write-Host '== FL Studio in an unusual place'
$odd = "$env:RUNNER_TEMP\My FL"
New-Item -ItemType Directory -Force "$odd\Plugins\Fruity\$Kind" | Out-Null
Check ((Install $Setup @("/FL=`"$odd`"")) -eq 0) 'installs'
Check (Test-Path "$odd\Plugins\Fruity\$Kind\$Name\${Name}_x64.dll") 'the plugin is there'
Check ((Remove-Plugin) -eq 0) 'removes itself'
Check (-not (Test-Path "$odd\Plugins\Fruity\$Kind\$Name")) 'and is gone'

if ($failed) { Write-Host "$failed checks failed"; exit 1 }
Write-Host 'The Windows installer passed every check.'
