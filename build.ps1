param(
    [string]$QtRoot = $env:QT_ROOT_DIR,
    [string]$OpenSSLRoot = $env:OPENSSL_ROOT_DIR,
    [switch]$CheckCryptoOnly,
    [switch]$Package
)
$ErrorActionPreference = 'Stop'
$cmakeDir = 'C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin'
if (-not (Test-Path "$cmakeDir\cmake.exe")) {
    $cmakeDir = Split-Path (Get-Command cmake.exe).Source
}
if (-not $OpenSSLRoot) { $OpenSSLRoot = 'D:\download\Miniconda3\Library' }
$buildDir = Join-Path $PSScriptRoot 'build\msvc'
$configure = @('-G','Visual Studio 17 2022','-A','x64','-DBUILD_TESTING=ON',"-DOPENSSL_ROOT_DIR=$OpenSSLRoot")
$originalPath = $env:Path
$originalPluginPath = $env:QT_PLUGIN_PATH
try {
    $env:Path = "$OpenSSLRoot\bin;$originalPath"
    # 僅檢查加密函式庫時使用獨立建置目錄，避免影響完整版本的 CMake 快取。
    if ($CheckCryptoOnly) {
        $buildDir = Join-Path $PSScriptRoot 'build\crypto'
        $configure += '-DPICVAULT_CHECK_CRYPTO_ONLY=ON'
    } else {
        if (-not $QtRoot) {
            $QtRoot = Get-Item -Path 'D:\Qt\6.*\msvc2022_64','C:\Qt\6.*\msvc2022_64' -ErrorAction SilentlyContinue |
                Where-Object { $_.Parent.Name -match '^6\.\d+\.\d+$' } |
                Sort-Object { [version]$_.Parent.Name } -Descending |
                Select-Object -First 1 -ExpandProperty FullName
        }
        if (-not $QtRoot -or -not (Test-Path "$QtRoot\lib\cmake\Qt6\Qt6Config.cmake")) {
            throw 'Qt 6 MSVC x64 SDK missing. Pass -QtRoot pointing to the msvc2022_64 directory.'
        }
        $env:Path = "$QtRoot\bin;$env:Path"
        $configure += "-DCMAKE_PREFIX_PATH=$QtRoot"
        $configure += "-DQt6_DIR=$QtRoot\lib\cmake\Qt6"
    }
    & "$cmakeDir\cmake.exe" -S $PSScriptRoot -B $buildDir @configure
    if ($LASTEXITCODE) { throw 'Configuration failed' }
    & "$cmakeDir\cmake.exe" --build $buildDir --config Release --parallel 1 -- /nr:false
    if ($LASTEXITCODE) { throw 'Build failed' }
    & "$cmakeDir\ctest.exe" --test-dir $buildDir -C Release --output-on-failure --no-tests=error
    if ($LASTEXITCODE) { throw 'Test failed' }
    if ($Package -and -not $CheckCryptoOnly) {
        $dist = Join-Path $PSScriptRoot 'dist'
        $bin = Join-Path $dist 'bin'
        & "$cmakeDir\cmake.exe" --install $buildDir --config Release --prefix $dist
        if ($LASTEXITCODE) { throw 'Install failed' }
        & "$QtRoot\bin\windeployqt.exe" --release --no-translations --no-compiler-runtime --no-opengl-sw "$bin\PicVault.exe"
        if ($LASTEXITCODE) { throw 'Qt deployment failed' }
        Copy-Item -LiteralPath "$OpenSSLRoot\bin\libcrypto-3-x64.dll" -Destination $bin
        Copy-Item -LiteralPath "$QtRoot\plugins\platforms\qoffscreen.dll" -Destination "$bin\platforms"
        Set-Content -LiteralPath "$bin\qt.conf" -Value '[Paths]','Prefix=.' -Encoding ascii
        $crt = Get-Item 'C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Redist\MSVC\*\x64\Microsoft.VC143.CRT' |
            Sort-Object FullName -Descending | Select-Object -First 1
        if (-not $crt) { throw 'Visual C++ runtime not found' }
        Copy-Item -Path "$($crt.FullName)\*.dll" -Destination $bin
        # 限制搜尋路徑，檢查部署目錄能否在沒有開發環境的情況下自行啟動。
        $env:Path = "$env:SystemRoot\System32;$env:SystemRoot"
        $env:QT_PLUGIN_PATH = "$bin"
        $result = Start-Process -FilePath "$bin\PicVault.exe" -ArgumentList '-platform','offscreen','--self-test' -WorkingDirectory $bin -WindowStyle Hidden -PassThru
        if (-not $result.WaitForExit(30000)) {
            $result.Kill()
            throw 'Package self-test timeout'
        }
        if ($result.ExitCode) { throw "Package self-test failed: $($result.ExitCode)" }
        Write-Output 'Packaged PicVault self-test passed'
    }
} finally {
    $env:Path = $originalPath
    $env:QT_PLUGIN_PATH = $originalPluginPath
}
