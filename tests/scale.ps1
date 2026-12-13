param([string]$QtRoot='D:\Qt\6.8.3\msvc2022_64')
$old = $env:Path
try {
    $env:Path = "$QtRoot\bin;D:\download\Miniconda3\Library\bin;$old"
    & "$PSScriptRoot\..\build\msvc\Release\scale.exe" -platform offscreen -o "$PSScriptRoot\..\build\scale.txt,txt"
    $code = $LASTEXITCODE
    Get-Content "$PSScriptRoot\..\build\scale.txt"
    if ($code) { throw 'Scale test failed' }
} finally {
    $env:Path = $old
}
