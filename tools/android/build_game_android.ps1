# Compila libmain.so (o jogo recompilado + app) para Android arm64.
#   powershell -File tools\android\build_game_android.ps1 [-Jobs 3] [-Reconfigure]
# PC com 8 GB de RAM: mantenha -Jobs baixo (3).
param([int]$Jobs = 3, [switch]$Reconfigure)
$ErrorActionPreference = 'Continue'
$Root  = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$Tc    = Join-Path (Split-Path -Parent $Root) 'toolchain'
. "$Tc\env.ps1"
$sdk   = "$Tc\rex-android-arm64"
$build = "$Root\out\android\game-arm64"
$log   = "$Root\out\android\game_build.log"
[void](New-Item -ItemType Directory -Force "$Root\out\android")
$t0 = Get-Date
"== game android $(Get-Date -Format 'yyyy-MM-dd HH:mm')" | Out-File $log
if ($Reconfigure -or -not (Test-Path "$build\CMakeCache.txt")) {
    $flags = "-march=armv8.2-a"
    cmake -S $Root -B $build -G Ninja "-DCMAKE_MAKE_PROGRAM=$Tc\ninja\ninja.exe" `
        "-DCMAKE_TOOLCHAIN_FILE=$env:ANDROID_NDK_ROOT\build\cmake\android.toolchain.cmake" -DANDROID_ABI=arm64-v8a `
        -DANDROID_PLATFORM=android-28 -DANDROID_STL=c++_shared -DCMAKE_BUILD_TYPE=Release `
        "-DCMAKE_C_FLAGS=$flags" "-DCMAKE_CXX_FLAGS=$flags" "-DCMAKE_POLICY_VERSION_MINIMUM=3.5" `
        "-DCMAKE_PREFIX_PATH=$sdk" "-DCMAKE_FIND_ROOT_PATH=$sdk" -DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF `
        "-DUFC3_PC_REXGLUE=$env:REXGLUE_FORK" *>&1 | Out-File $log -Append
    if ($LASTEXITCODE -ne 0) { "configure falhou ($LASTEXITCODE), log: $log"; Get-Content $log | Select-String 'CMake Error' -Context 0,4 | Select-Object -First 10; exit 1 }
}
# Render below 720p: the GPU-size readers of the device go to the real back buffer (see the script).
python -I "$Root\tools\patch_render_size.py" *>&1 | Tee-Object -FilePath $log -Append
if ($LASTEXITCODE -ne 0) { "patch_render_size falhou"; exit 1 }
cmake --build $build --target ufc3 -j $Jobs *>&1 | Out-File $log -Append
$code = $LASTEXITCODE
"game android exit: $code  tempo: $([int]((Get-Date) - $t0).TotalSeconds)s  log: $log"
Get-Content $log | Select-String ': error|FAILED|undefined symbol|error:' | Select-Object -First 25 | % { $_.Line.Substring(0, [Math]::Min(300, $_.Line.Length)) }
$so = "$build\libmain.so"
if (Test-Path $so) { "libmain.so: {0:N1} MB" -f ((Get-Item $so).Length / 1MB) }
exit $code
