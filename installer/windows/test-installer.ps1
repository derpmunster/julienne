# Installs, updates and removes the finished Windows installer on a throwaway machine and checks
# what is there after each step. It writes to Program Files: never run it on a PC you use.
param(
    [Parameter(Mandatory)] [string] $Setup,      # the installer
    [Parameter(Mandatory)] [string] $OldSetup,   # the same, built with a lower version number
    [Parameter(Mandatory)] [string] $Version,
    [Parameter(Mandatory)] [string] $FlHost,     # the plugin's stand-in for FL Studio
    [string] $Name = 'Julienne',
    [string] $Kind = 'Generators'                # the folder of FL Studio it belongs in
)
$ErrorActionPreference = 'Stop'

$app = "$env:ProgramFiles\$Name"
$imageLine = "$env:ProgramFiles\Image-Line"
$fl = @("$imageLine\FL Studio 2025", "$imageLine\FL Studio 2026")
$folders = $fl | ForEach-Object { "$_\Plugins\Fruity\$Kind\$Name" }
$plugins = $folders | ForEach-Object { "$_\${Name}_x64.dll" }
$guide = "$env:ProgramData\Microsoft\Windows\Start Menu\Programs\$Name User's Guide.lnk"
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
function CheckAll([string] $wanted) {
    foreach ($f in @("$app\$Name Users Guide.pdf", $guide, "$app\LICENSE.txt", "$app\THIRD_PARTY_NOTICES.txt") + $plugins) { Check (Test-Path -LiteralPath $f -PathType Leaf) $f }
    $entry = Get-ItemProperty $uninstallKey
    Check ($entry.DisplayName -eq $Name -and $entry.DisplayVersion -eq $wanted) "listed in Windows as $($entry.DisplayName) $($entry.DisplayVersion)"
}
function CheckNothing {
    foreach ($f in @($app, $guide, $uninstallKey) + $folders) { Check (-not (Test-Path -LiteralPath $f)) "gone: $f" }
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
CheckAll '0.0.1'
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

Write-Host '== Without FL Studio'
Remove-Item -Recurse -Force $imageLine
Check ((Install $Setup) -ne 0) 'stops, because there is nowhere to put it'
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
