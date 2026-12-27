param(
    [string]$AndroidSdk = 'D:\Tools\Android\Sdk',
    [string]$RustToolchain = 'D:\Tools\Rust\rustup\toolchains\stable-x86_64-pc-windows-gnu',
    [switch]$SkipRust,
    [switch]$Release
)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$rustDir = Join-Path $root 'rust'
$prebuiltDir = Join-Path $root 'app\src\main\cpp\prebuilt\arm64-v8a'
$distDir = Join-Path $root 'dist'
[IO.Directory]::CreateDirectory($prebuiltDir) | Out-Null
[IO.Directory]::CreateDirectory($distDir) | Out-Null

if (-not $SkipRust) {
    $priorRustc = $env:RUSTC
    try {
        $env:RUSTC = Join-Path $RustToolchain 'bin\rustc.exe'
        & (Join-Path $RustToolchain 'bin\cargo.exe') build --offline --release --target aarch64-linux-android --lib `
            --manifest-path (Join-Path $rustDir 'Cargo.toml') `
            --config (Join-Path $rustDir '.cargo\config.toml')
        if ($LASTEXITCODE -ne 0) { throw 'Rust Android build failed' }
    } finally {
        $env:RUSTC = $priorRustc
    }
    Copy-Item -LiteralPath (Join-Path $rustDir 'target\aarch64-linux-android\release\libsony_editor_codec.a') `
        -Destination (Join-Path $prebuiltDir 'libsony_editor_codec.a') -Force
}

$env:JAVA_HOME = Join-Path $AndroidSdk 'jdk-17.0.20.1+1'
$env:ANDROID_HOME = $AndroidSdk
$env:ANDROID_SDK_ROOT = $AndroidSdk

Push-Location $root
try {
    if ($Release) {
        & .\gradlew.bat --console=plain :app:testDebugUnitTest :app:assembleRelease
        if ($LASTEXITCODE -ne 0) { throw 'Gradle release build failed' }
        $signedApk = Join-Path $root 'app\build\outputs\apk\release\app-release.apk'
        if (Test-Path -LiteralPath $signedApk) {
            $apkSrc = $signedApk
            $apkDst = Join-Path $distDir 'sony-heif-editor-0.1.0-arm64-release.apk'
        } else {
            $apkSrc = Join-Path $root 'app\build\outputs\apk\release\app-release-unsigned.apk'
            $apkDst = Join-Path $distDir 'sony-heif-editor-0.1.0-arm64-release-unsigned.apk'
            Write-Warning 'No release signing config found (sony-heif-editor/signing.properties or SONY_EDITOR_KEYSTORE_* env vars); output is unsigned.'
        }
    } else {
        & .\gradlew.bat --console=plain :app:testDebugUnitTest :app:assembleDebug
        if ($LASTEXITCODE -ne 0) { throw 'Gradle debug build failed' }
        $apkSrc = Join-Path $root 'app\build\outputs\apk\debug\app-debug.apk'
        $apkDst = Join-Path $distDir 'sony-heif-editor-0.1.0-arm64-debug.apk'
    }
    Copy-Item -LiteralPath $apkSrc -Destination $apkDst -Force
    Get-FileHash -LiteralPath $apkDst -Algorithm SHA256 | Format-List Path, Hash
} finally {
    Pop-Location
}
