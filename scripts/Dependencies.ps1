function Resolve-PicVaultSdk {
    param([string]$QtRoot, [string]$OpenSSLRoot, [switch]$CheckCryptoOnly)

    if (-not $OpenSSLRoot) { $OpenSSLRoot = $env:OPENSSL_ROOT_DIR }
    if (-not $OpenSSLRoot) {
        $candidates = @(
            if ($env:CONDA_PREFIX) { Join-Path $env:CONDA_PREFIX 'Library' }
            Get-Command openssl.exe -CommandType Application -All -ErrorAction SilentlyContinue |
                ForEach-Object { Split-Path (Split-Path $_.Source) }
            Join-Path $env:ProgramFiles 'OpenSSL-Win64'
        )
        $OpenSSLRoot = $candidates | Where-Object {
            (Test-Path -LiteralPath "$_\include\openssl\evp.h") -and
            (Test-Path -LiteralPath "$_\bin\libcrypto-3-x64.dll")
        } | Select-Object -First 1
    }
    if (-not $OpenSSLRoot -or -not (Test-Path -LiteralPath "$OpenSSLRoot\include\openssl\evp.h") -or
        -not (Test-Path -LiteralPath "$OpenSSLRoot\bin\libcrypto-3-x64.dll")) {
        throw 'OpenSSL 3 x64 SDK missing. Specify -OpenSSLRoot or OPENSSL_ROOT_DIR (the folder containing include, lib and bin).'
    }
    $OpenSSLRoot = (Get-Item -LiteralPath $OpenSSLRoot).FullName
    if (-not $CheckCryptoOnly) {
        if (-not $QtRoot) { $QtRoot = $env:QT_ROOT_DIR }
        if (-not $QtRoot) {
            $qtPaths = Get-Command qtpaths6.exe,qtpaths.exe,qmake.exe -CommandType Application -All -ErrorAction SilentlyContinue
            $QtRoot = $qtPaths | ForEach-Object { Split-Path (Split-Path $_.Source) } |
                Where-Object { (Split-Path $_ -Leaf) -eq 'msvc2022_64' -and
                    (Test-Path -LiteralPath "$_\lib\cmake\Qt6\Qt6Config.cmake") } |
                Select-Object -First 1
        }
        if (-not $QtRoot) {
            # 只檢查本機固定磁碟的 Qt 標準目錄，不遞迴搜尋整顆磁碟。
            $QtRoot = [IO.DriveInfo]::GetDrives() |
                Where-Object { $_.DriveType -eq 'Fixed' -and $_.IsReady } |
                ForEach-Object { Get-Item -Path (Join-Path $_.Name 'Qt\6.*\msvc2022_64') -ErrorAction SilentlyContinue } |
                Where-Object { $_.Parent.Name -match '^6\.\d+\.\d+$' -and
                    (Test-Path -LiteralPath "$($_.FullName)\lib\cmake\Qt6\Qt6Config.cmake") } |
                Sort-Object { [version]$_.Parent.Name } -Descending |
                Select-Object -First 1 -ExpandProperty FullName
        }
        if (-not $QtRoot -or -not (Test-Path -LiteralPath "$QtRoot\lib\cmake\Qt6\Qt6Config.cmake")) {
            throw 'Qt 6 MSVC x64 SDK missing. Specify -QtRoot or QT_ROOT_DIR pointing to the msvc2022_64 directory.'
        }
        $QtRoot = (Get-Item -LiteralPath $QtRoot).FullName
    }
    [pscustomobject]@{ Qt = $QtRoot; OpenSSL = $OpenSSLRoot }
}
