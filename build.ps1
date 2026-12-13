param(
    [string]$QtRoot,
    [string]$OpenSSLRoot,
    [switch]$CheckCryptoOnly,
    [switch]$Package,
    [string]$CMakeDir = $env:CMAKE_BIN_DIR,
    [string]$VisualStudioRoot = $env:VSINSTALLDIR
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'scripts\Dependencies.ps1')
$sdk = Resolve-PicVaultSdk -QtRoot $QtRoot -OpenSSLRoot $OpenSSLRoot -CheckCryptoOnly:$CheckCryptoOnly
$QtRoot = $sdk.Qt
$OpenSSLRoot = $sdk.OpenSSL
if (-not $VisualStudioRoot) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path -LiteralPath $vswhere) {
        $VisualStudioRoot = & $vswhere -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    }
}
if (-not $VisualStudioRoot -or -not (Test-Path -LiteralPath "$VisualStudioRoot\VC\Tools\MSVC")) {
    throw 'Visual Studio 2022 C++ tools missing. Specify -VisualStudioRoot or VSINSTALLDIR.'
}
$VisualStudioRoot = (Get-Item -LiteralPath $VisualStudioRoot).FullName
if (-not $CMakeDir) {
    $cmake = Get-Command cmake.exe -CommandType Application -ErrorAction SilentlyContinue
    if ($cmake) { $CMakeDir = Split-Path $cmake.Source }
    else { $CMakeDir = Join-Path $VisualStudioRoot 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin' }
}
if (-not (Test-Path -LiteralPath "$CMakeDir\cmake.exe") -or -not (Test-Path -LiteralPath "$CMakeDir\ctest.exe")) {
    throw 'CMake and CTest missing. Specify -CMakeDir or CMAKE_BIN_DIR.'
}
$buildDir = Join-Path $PSScriptRoot 'build\msvc'
$configure = @('-G','Visual Studio 17 2022','-A','x64','-DBUILD_TESTING=ON',"-DOPENSSL_ROOT_DIR=$OpenSSLRoot")
$configure += "-DCMAKE_GENERATOR_INSTANCE=$VisualStudioRoot"
$originalPath = $env:Path
$originalPluginPath = $env:QT_PLUGIN_PATH
try {
    $env:Path = "$OpenSSLRoot\bin;$originalPath"
    # 僅檢查加密函式庫時使用獨立建置目錄，避免影響完整版本的 CMake 快取。
    if ($CheckCryptoOnly) {
        $buildDir = Join-Path $PSScriptRoot 'build\crypto'
        $configure += '-DPICVAULT_CHECK_CRYPTO_ONLY=ON'
    } else {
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
        $crt = Get-Item -Path "$VisualStudioRoot\VC\Redist\MSVC\*\x64\Microsoft.VC143.CRT" -ErrorAction SilentlyContinue |
            Sort-Object { [version]$_.Parent.Parent.Name } -Descending | Select-Object -First 1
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
