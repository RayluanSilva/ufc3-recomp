# Monta o APK (sem Gradle): javac + d8 (SDL + nossas classes), aapt2, libs, zipalign 16 KB, apksigner.
#   powershell -File tools\android\build_apk.ps1 [-Install]
# -Release 0.2.10 = a versao publicada (o launcher compara com a do GitHub); sem ela o APK e "0.1.<codigo>", mais velho que toda release.
param([switch]$Install, [int]$VersionCode = 0, [string]$Release = '')
$ErrorActionPreference = 'Continue'   # PS 5.1: stderr de ferramenta nativa nao pode virar erro fatal
$Root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$Tc   = Join-Path (Split-Path -Parent $Root) 'toolchain'
$Sdk  = if ($env:ANDROID_SDK_ROOT) { $env:ANDROID_SDK_ROOT } else { "$env:LOCALAPPDATA\Android\Sdk" }
$BT   = Get-ChildItem "$Sdk\build-tools" -Directory | Sort-Object { [version]$_.Name } | Select-Object -Last 1 | % FullName
$Jar  = "$Sdk\platforms\android-36\android.jar"
$Jdk  = if ($env:JAVA_HOME) { $env:JAVA_HOME } else { (Get-ChildItem 'C:\Program Files\Microsoft' -Directory -Filter 'jdk-21*' | Select-Object -First 1).FullName }
$env:JAVA_HOME = $Jdk
$Adb  = "$Sdk\platform-tools\adb.exe"
$Llvm = "$Tc\android-ndk-r29\toolchains\llvm\prebuilt\windows-x86_64"
$obj  = "$Root\out\android\apk-obj"
$apk  = "$Root\out\android\ufc3.apk"
$ks   = "$Root\android\ufc3-debug.jks"
# MIUI/HyperOS guarda o icone por versionCode: um numero novo a cada build (minutos desde 2026-01-01).
if ($VersionCode -lt 1) { $VersionCode = [int](((Get-Date) - [datetime]'2026-01-01').TotalMinutes) }
$VersionName = if ($Release) { $Release } else { "0.1.$VersionCode" }
$libs = [ordered]@{
    'libc++_shared.so'   = "$Llvm\sysroot\usr\lib\aarch64-linux-android\libc++_shared.so"
    'librexruntime.so'   = "$Tc\rex-android-arm64\lib\librexruntime.so"
    'librexgpu-xenos.so' = "$Tc\rex-android-arm64\lib\librexgpu-xenos.so"
    'libmain.so'         = "$Root\out\android\game-arm64\libmain.so"
    # libadrenotools' hooks (custom Vulkan drivers, src/android_driver.cpp)
    'libhook_impl.so'    = "$Root\out\android\game-arm64\adrenotools\src\hook\libhook_impl.so"
    'libmain_hook.so'    = "$Root\out\android\game-arm64\adrenotools\src\hook\libmain_hook.so"
}
# Mod Undisputed Reborn (aba MODS do launcher): entra no APK quando foi compilado (build_game_android.ps1 -Reborn).
$rebornSo = "$Root\out\android\game-reborn-arm64\libmain_reborn.so"
if (Test-Path $rebornSo) { $libs['libmain_reborn.so'] = $rebornSo } else { "sem o mod Reborn neste APK (libmain_reborn.so nao foi compilada)" }
foreach ($k in $libs.Keys) { if (-not (Test-Path $libs[$k])) { "faltando $k ($($libs[$k]))"; exit 2 } }
function Run([string]$What, [scriptblock]$Cmd) {
    $out = & $Cmd 2>&1
    if ($LASTEXITCODE -ne 0) { "$What falhou (exit $LASTEXITCODE)"; $out | Select-Object -Last 30; exit 1 }
}
$t0 = Get-Date
if (Test-Path $obj) { Remove-Item $obj -Recurse -Force }
foreach ($d in 'classes', 'dex', 'zip\lib\arm64-v8a', 'assets', 'res') { [void](New-Item -ItemType Directory -Force "$obj\$d") }
$sdl = "$Tc\rexglue-sdk-src\thirdparty\sdl3\android-project\app\src\main\java"
@(Get-ChildItem $sdl, "$Root\android\java" -Recurse -Filter *.java | % { '"' + $_.FullName.Replace('\', '/') + '"' }) | Set-Content "$obj\sources.txt" -Encoding ascii
Run 'javac' { & "$Jdk\bin\javac.exe" --release 11 -encoding UTF-8 -nowarn -classpath $Jar -d "$obj\classes" "@$obj\sources.txt" }
Run 'jar'   { & "$Jdk\bin\jar.exe" cf "$obj\classes.jar" -C "$obj\classes" . }
if (Test-Path "$Root\android\assets") { Copy-Item "$Root\android\assets\*" "$obj\assets\" -Recurse -Force }  # a capa do launcher
Copy-Item "$Root\LICENSE-wwe2k14-recomp.txt" "$obj\assets\" -ErrorAction SilentlyContinue
Run 'd8'    { & "$BT\d8.bat" --release --min-api 29 --lib $Jar --output "$obj\dex" "$obj\classes.jar" }

# Icone: android\icon.png se existir, senao um gerado (fundo preto, "UFC 3" em vermelho).
Add-Type -AssemblyName System.Drawing
$iconFile = "$Root\android\icon.png"
foreach ($d in @(@('mdpi', 48), @('hdpi', 72), @('xhdpi', 96), @('xxhdpi', 144), @('xxxhdpi', 192))) {
    [void](New-Item -ItemType Directory -Force "$obj\res\mipmap-$($d[0])")
    $n = $d[1]; $bmp = [System.Drawing.Bitmap]::new($n, $n); $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.InterpolationMode = 'HighQualityBicubic'; $g.SmoothingMode = 'AntiAlias'; $g.TextRenderingHint = 'AntiAliasGridFit'
    if (Test-Path $iconFile) { $img = [System.Drawing.Image]::FromFile($iconFile); $g.DrawImage($img, 0, 0, $n, $n); $img.Dispose() }
    else {
        $g.Clear([System.Drawing.Color]::FromArgb(15, 15, 15))
        $f1 = [System.Drawing.Font]::new('Arial Black', [float]($n * 0.30), [System.Drawing.FontStyle]::Bold, [System.Drawing.GraphicsUnit]::Pixel)
        $f2 = [System.Drawing.Font]::new('Arial', [float]($n * 0.17), [System.Drawing.FontStyle]::Bold, [System.Drawing.GraphicsUnit]::Pixel)
        $sf = [System.Drawing.StringFormat]::new(); $sf.Alignment = 'Center'
        $g.DrawString('UFC', $f1, [System.Drawing.Brushes]::Red, [System.Drawing.RectangleF]::new(0, $n * 0.18, $n, $n * 0.4), $sf)
        $g.DrawString('UNDISPUTED 3', $f2, [System.Drawing.Brushes]::White, [System.Drawing.RectangleF]::new(-$n * 0.2, $n * 0.58, $n * 1.4, $n * 0.3), $sf)
    }
    $g.Dispose(); $bmp.Save("$obj\res\mipmap-$($d[0])\ic_launcher.png", [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
}
Run 'aapt2 compile' { & "$BT\aapt2.exe" compile --dir "$obj\res" -o "$obj\res.zip" }
Run 'aapt2 link' { & "$BT\aapt2.exe" link --manifest "$Root\android\AndroidManifest.xml" -I $Jar --min-sdk-version 29 `
    --target-sdk-version 36 --version-code "$VersionCode" --version-name "$VersionName" -A "$obj\assets" -R "$obj\res.zip" `
    --auto-add-overlay --debug-mode -o "$obj\base.apk" }
Copy-Item "$obj\dex\classes.dex" "$obj\zip\classes.dex"
foreach ($k in $libs.Keys) { Run "strip $k" { & "$Llvm\bin\llvm-strip.exe" --strip-debug -o "$obj\zip\lib\arm64-v8a\$k" $libs[$k] } }
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$zip = [System.IO.Compression.ZipFile]::Open("$obj\base.apk", [System.IO.Compression.ZipArchiveMode]::Update)
try {
    foreach ($f in Get-ChildItem "$obj\zip" -Recurse -File) {
        $name = $f.FullName.Substring("$obj\zip\".Length).Replace('\', '/')
        [void][System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $f.FullName, $name, [System.IO.Compression.CompressionLevel]::Optimal)
    }
} finally { $zip.Dispose() }
Run 'zipalign' { & "$BT\zipalign.exe" -f -P 16 4 "$obj\base.apk" "$obj\aligned.apk" }
if (-not (Test-Path $ks)) {
    Run 'keytool' { & "$Jdk\bin\keytool.exe" -genkeypair -keystore $ks -storepass android -keypass android -alias ufc3 `
        -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=ufc3 debug, O=ufc3-recomp" }
    "chave de debug criada: $ks"
}
Run 'apksigner' { & "$BT\apksigner.bat" sign --ks $ks --ks-pass pass:android --ks-key-alias ufc3 --out $apk "$obj\aligned.apk" }
"apk: {0:N1} MB  {1}  versionCode {2}  versao {4}  ({3} s)" -f ((Get-Item $apk).Length / 1MB), $apk, $VersionCode, [int]((Get-Date) - $t0).TotalSeconds, $VersionName
if ($Install) { & $Adb install -r $apk; exit $LASTEXITCODE }
