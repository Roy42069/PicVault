param([string]$QtRoot='D:\Qt\6.8.3\msvc2022_64',
      [string]$OpenSSLRoot='D:\download\Miniconda3\Library')
$old = $env:Path
try {
    $env:Path = "$QtRoot\bin;$OpenSSLRoot\bin;$old"
    & "$PSScriptRoot\..\build\msvc\Release\speed.exe"
    if ($LASTEXITCODE) { throw 'Speed test failed' }
} finally {
    $env:Path = $old
}
