param([string]$QtRoot='D:\Qt\6.8.3\msvc2022_64')
$old = $env:Path
try {
    $env:Path = "$QtRoot\bin;D:\download\Miniconda3\Library\bin;$old"
    # 以離屏模式測量大量圖片的載入時間，將完整輸出留在建置目錄。
    & "$PSScriptRoot\..\build\msvc\Release\scale.exe" -platform offscreen -o "$PSScriptRoot\..\build\scale.txt,txt"
    $code = $LASTEXITCODE
    Get-Content "$PSScriptRoot\..\build\scale.txt"
    if ($code) { throw 'Scale test failed' }
} finally {
    $env:Path = $old
}
