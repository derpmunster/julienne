# Gives a throwaway Windows machine a virtual sound card, VB-CABLE (https://vb-audio.com/Cable/), whose
# output comes back in through its input, and lets programs use the microphone. That is all that
# tahdistin_card_tests needs. It installs a driver without asking: never run it on a PC you use.
$ErrorActionPreference = 'Stop'

$cable = "$env:RUNNER_TEMP\cable"
Invoke-WebRequest https://download.vb-audio.com/Download_CABLE/VBCABLE_Driver_Pack46.zip -OutFile "$cable.zip"
if ((Get-FileHash "$cable.zip").Hash -ne 'BC44E8974191A5A2427D6C979E2DAB08DBB09925F3F435DFA2F0BA3E45B6EB90') {
    throw 'This is another version than the one that was tried.'
}
Expand-Archive "$cable.zip" $cable

# Otherwise Windows asks in a window whether to trust who signed the driver.
$trusted = [Security.Cryptography.X509Certificates.X509Store]::new('TrustedPublisher', 'LocalMachine')
$trusted.Open('ReadWrite')
$trusted.Add((Get-AuthenticodeSignature "$cable\vbaudio_cable64_win10.cat").SignerCertificate)
$trusted.Close()

Set-Service audiosrv -StartupType Automatic
Start-Service audiosrv
$setup = Start-Process "$cable\VBCABLE_Setup_x64.exe" '-i -h' -WorkingDirectory $cable -PassThru
if (-not $setup.WaitForExit(90000)) { $setup.Kill(); throw 'Its setup hangs.' }
Start-Sleep 5

foreach ($root in 'HKLM:', 'HKCU:') {
    $microphone = "$root\SOFTWARE\Microsoft\Windows\CurrentVersion\CapabilityAccessManager\ConsentStore\microphone"
    foreach ($key in $microphone, "$microphone\NonPackaged") {
        if (-not (Test-Path $key)) { New-Item $key -Force | Out-Null }
        Set-ItemProperty $key Value Allow
    }
}
