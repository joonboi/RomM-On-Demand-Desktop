param(
    [Parameter(Mandatory = $true)][string]$WinFspMinimum,
    [switch]$Cleanup
)
$ErrorActionPreference = 'Stop'
$reboot = $false
$marker = Join-Path $PSScriptRoot 'restart-required.txt'
if (Test-Path -LiteralPath $marker) { Remove-Item -LiteralPath $marker }
if ($Cleanup) { exit 0 }

function Invoke-VendorInstaller {
    param([string]$Path, [string]$Executable, [string]$Arguments, [int[]]$SuccessCodes)

    $signature = Get-AuthenticodeSignature -FilePath $Path
    if ($signature.Status -ne 'Valid') {
        throw "The signature of $Path could not be verified ($($signature.Status))."
    }
    $process = Start-Process -FilePath $Executable -ArgumentList $Arguments -Verb RunAs -Wait -PassThru
    if ($process.ExitCode -notin $SuccessCodes) {
        throw "$Path failed with exit code $($process.ExitCode)."
    }
    if ($process.ExitCode -eq 3010) { $script:reboot = $true }
}

$redist = Join-Path $PSScriptRoot 'vc_redist.exe'
Invoke-VendorInstaller $redist $redist '/install /quiet /norestart' @(0, 1638, 3010)

$registries = @(
    'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\*',
    'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\*'
)
$installed = Get-ItemProperty -Path $registries -ErrorAction SilentlyContinue |
    Where-Object {
        $_.DisplayName -match '^WinFsp(?: |$)' -and
        $_.DisplayVersion -match '^\d+(\.\d+){2,3}$' -and
        [version]$_.DisplayVersion -ge [version]$WinFspMinimum
    } | Select-Object -First 1
if (-not $installed) {
    $msi = Join-Path $PSScriptRoot 'winfsp.msi'
    Invoke-VendorInstaller $msi "$env:SystemRoot\System32\msiexec.exe" "/i `"$msi`" /qn /norestart" @(0, 3010)
}

if ($reboot) {
    Set-Content -Path $marker -Value 'Restart Windows before launching RomM-On-Demand Desktop.'
    exit 3010
}
