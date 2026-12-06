param([Parameter(Mandatory = $true)][string]$BinaryPath)
$ErrorActionPreference = 'Stop'
try {
    $name = 'DillonBastanPluginUpdater'
    $path = '"' + $BinaryPath + '"'
    $service = Get-Service -Name $name -ErrorAction SilentlyContinue
    if ($null -eq $service) {
        New-Service -Name $name -BinaryPathName $path -StartupType Automatic -DisplayName 'Dillon Bastan Plugin Updater' | Out-Null
    } else {
        $result = Get-CimInstance Win32_Service -Filter "Name='$name'" |
            Invoke-CimMethod -MethodName Change -Arguments @{ PathName = $path; StartMode = 'Automatic' }
        if ($result.ReturnValue -ne 0) { throw "Service configuration failed: $($result.ReturnValue)" }
    }
    exit 0
} catch {
    Write-Error $_
    exit 1
}
