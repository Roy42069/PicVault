param([string]$QtRoot, [string]$OpenSSLRoot, [switch]$Hdd)
. (Join-Path $PSScriptRoot '..\scripts\Dependencies.ps1')
$sdk = Resolve-PicVaultSdk -QtRoot $QtRoot -OpenSSLRoot $OpenSSLRoot
# 只在測速期間加入 Qt 和 OpenSSL 路徑，結束後還原呼叫端的環境。
$old = $env:Path
try {
    $env:Path = "$($sdk.Qt)\bin;$($sdk.OpenSSL)\bin;$old"
    $options = @()
    if ($Hdd) { $options += "--hdd" }
    & "$PSScriptRoot\..\build\msvc\Release\speed.exe" @options
    if ($LASTEXITCODE) { throw 'Speed test failed' }
} finally {
    $env:Path = $old
}
