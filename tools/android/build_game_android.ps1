# Compila libmain.so (o jogo recompilado + app) para Android arm64.
#   powershell -File tools\android\build_game_android.ps1 [-Jobs 3] [-Reconfigure]
# PC com 8 GB de RAM: mantenha -Jobs baixo (3).
# -Reconfigure refaz a configuração do zero (cmake --fresh): use ao mudar flags, API ou o perfil AutoFDO.
# AutoFDO: se profiles\ufc3.afdo existir (tools\android\make_autofdo.py), o código é compilado com ele.
# -Reborn compila a variante do mod Undisputed Reborn (libmain_reborn.so); antes rode tools\reborn\prepare.py.
param([int]$Jobs = 3, [switch]$Reconfigure, [switch]$Reborn)
$ErrorActionPreference = 'Continue'
$Root  = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$Tc    = Join-Path (Split-Path -Parent $Root) 'toolchain'
. "$Tc\env.ps1"
$sdk   = "$Tc\rex-android-arm64"
$build = "$Root\out\android\$(if ($Reborn) { 'game-reborn-arm64' } else { 'game-arm64' })"
$log   = "$Root\out\android\$(if ($Reborn) { 'game_reborn_build.log' } else { 'game_build.log' })"
$rebornCmake = if ($Reborn) { 'ON' } else { 'OFF' }; $rebornArg = @(); if ($Reborn) { $rebornArg = @('--reborn') }
[void](New-Item -ItemType Directory -Force "$Root\out\android")
$t0 = Get-Date
"== game android $(Get-Date -Format 'yyyy-MM-dd HH:mm')" | Out-File $log
if ($Reconfigure -or -not (Test-Path "$build\CMakeCache.txt")) {
    # armv8.2-a: o APK roda em qualquer arm64 de API 29+; -mtune agenda o código para os núcleos Oryon (8 Elite)
    # sem usar instruções que celulares mais antigos não têm.
    $flags = "-march=armv8.2-a -mtune=oryon-1"
    $afdo = "$Root\profiles\ufc3.afdo"
    $afdoArg = ''; if (Test-Path $afdo) { $afdoArg = $afdo -replace '\\','/'; "AutoFDO: $afdo" | Tee-Object -FilePath $log -Append }
    $fresh = @(); if (Test-Path "$build\CMakeCache.txt") { $fresh = @('--fresh') }
    cmake @fresh -S $Root -B $build -G Ninja "-DCMAKE_MAKE_PROGRAM=$Tc\ninja\ninja.exe" `
        "-DCMAKE_TOOLCHAIN_FILE=$env:ANDROID_NDK_ROOT\build\cmake\android.toolchain.cmake" -DANDROID_ABI=arm64-v8a `
        -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_shared -DCMAKE_BUILD_TYPE=Release `
        "-DCMAKE_C_FLAGS=$flags" "-DCMAKE_CXX_FLAGS=$flags" "-DCMAKE_POLICY_VERSION_MINIMUM=3.5" `
        "-DCMAKE_PREFIX_PATH=$sdk" "-DCMAKE_FIND_ROOT_PATH=$sdk" -DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF `
        "-DUFC3_REBORN=$rebornCmake" "-DUFC3_PC_REXGLUE=$env:REXGLUE_FORK" "-DUFC3_AFDO_PROFILE=$afdoArg" *>&1 | Out-File $log -Append
    if ($LASTEXITCODE -ne 0) { "configure falhou ($LASTEXITCODE), log: $log"; Get-Content $log | Select-String 'CMake Error' -Context 0,4 | Select-Object -First 10; exit 1 }
}
# The codegen first (nothing to do when it is up to date): it writes the files the next step changes.
cmake --build $build --target ufc3_codegen *>&1 | Out-File $log -Append
if ($LASTEXITCODE -ne 0) { "codegen falhou, log: $log"; exit 1 }
# Render below 720p: the GPU-size readers of the device go to the real back buffer (see the script).
python -I "$Root\tools\patch_render_size.py" @rebornArg *>&1 | Tee-Object -FilePath $log -Append
if ($LASTEXITCODE -ne 0) { "patch_render_size falhou"; exit 1 }
cmake --build $build --target ufc3 -j $Jobs *>&1 | Out-File $log -Append
$code = $LASTEXITCODE
"game android exit: $code  tempo: $([int]((Get-Date) - $t0).TotalSeconds)s  log: $log"
Get-Content $log | Select-String ': error|FAILED|undefined symbol|error:' | Select-Object -First 25 | % { $_.Line.Substring(0, [Math]::Min(300, $_.Line.Length)) }
$so = "$build\$(if ($Reborn) { 'libmain_reborn.so' } else { 'libmain.so' })"
if (Test-Path $so) { "$(Split-Path -Leaf $so): {0:N1} MB" -f ((Get-Item $so).Length / 1MB) }
exit $code
