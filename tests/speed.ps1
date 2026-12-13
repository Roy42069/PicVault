param([string]$QtRoot='D:\Qt\6.8.3\msvc2022_64',
      [string]$OpenSSLRoot='D:\download\Miniconda3\Library',
      [switch]$Hdd)
# 只在測速期間加入 Qt 和 OpenSSL 路徑，結束後還原呼叫端的環境。
$old = $env:Path
try {
    $env:Path = "$QtRoot\bin;$OpenSSLRoot\bin;$old"
    $options = @()
    if ($Hdd) { $options += "--hdd" }
    & "$PSScriptRoot\..\build\msvc\Release\speed.exe" @options
    if ($LASTEXITCODE) { throw 'Speed test failed' }
} finally {
    $env:Path = $old
}
