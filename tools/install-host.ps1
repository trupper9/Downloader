<#
Registra (ou remove, com -Uninstall) o host de native messaging do Downloader no Chrome e no Edge,
só para o usuário atual (HKCU). Depois carregue a pasta "extension" como extensão sem pacote.
#>
param(
    [switch]$Uninstall,
    [string]$BinDir = (Join-Path $PSScriptRoot '..\bin\x64\Release')
)

$hostName = 'com.downloader.host'
$extensionId = 'mfeciionjbclfpmmcmofhgpgapegicoc'
$registryRoots = @(
    'HKCU:\Software\Google\Chrome\NativeMessagingHosts',
    'HKCU:\Software\Microsoft\Edge\NativeMessagingHosts'
)

if ($Uninstall) {
    foreach ($root in $registryRoots) {
        Remove-Item -Path (Join-Path $root $hostName) -ErrorAction SilentlyContinue
    }
    Write-Host 'Host removido do Chrome e do Edge.'
    return
}

$hostExe = Resolve-Path (Join-Path $BinDir 'DownloaderHost.exe') -ErrorAction Stop
$manifestPath = Join-Path (Split-Path $hostExe) "$hostName.json"
$manifest = [ordered]@{
    name            = $hostName
    description     = 'Ponte entre a extensão e o Downloader'
    path            = $hostExe.Path
    type            = 'stdio'
    allowed_origins = @("chrome-extension://$extensionId/")
}
$manifest | ConvertTo-Json | Set-Content -Path $manifestPath -Encoding utf8

foreach ($root in $registryRoots) {
    $key = New-Item -Path (Join-Path $root $hostName) -Force
    Set-ItemProperty -Path $key.PSPath -Name '(default)' -Value $manifestPath
}
Write-Host "Host registrado: $manifestPath"
Write-Host "Extensão esperada: $extensionId (carregue a pasta extension sem pacote)"
