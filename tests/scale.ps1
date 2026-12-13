param([string]$QtRoot, [string]$OpenSSLRoot)
. (Join-Path $PSScriptRoot '..\scripts\Dependencies.ps1')
$sdk = Resolve-PicVaultSdk -QtRoot $QtRoot -OpenSSLRoot $OpenSSLRoot
$old = $env:Path
try {
    $env:Path = "$($sdk.Qt)\bin;$($sdk.OpenSSL)\bin;$old"
    # 以離屏模式測量大量圖片的載入時間，將完整輸出留在建置目錄。
    & "$PSScriptRoot\..\build\msvc\Release\scale.exe" -platform offscreen -o "$PSScriptRoot\..\build\scale.txt,txt"
    $code = $LASTEXITCODE
    Get-Content "$PSScriptRoot\..\build\scale.txt"
    if ($code) { throw 'Scale test failed' }
} finally {
    $env:Path = $old
}
