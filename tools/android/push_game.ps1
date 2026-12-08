# Copia o jogo (game_data\extracted = default.xex, DAT, ...) para Android/data/com.recomp.ufc3/files/game no celular.
# O app precisa ter sido aberto uma vez (ou instalado) para a pasta existir; o adb push cria o resto.
#   powershell -File tools\android\push_game.ps1
$ErrorActionPreference = 'Continue'
$Root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$Sdk  = if ($env:ANDROID_SDK_ROOT) { $env:ANDROID_SDK_ROOT } else { "$env:LOCALAPPDATA\Android\Sdk" }
$Adb  = "$Sdk\platform-tools\adb.exe"
$src  = (Get-Item "$Root\game_data\extracted").Target
if (-not $src) { $src = "$Root\game_data\extracted" }
$dst  = "/sdcard/Android/data/com.recomp.ufc3/files/game"
& $Adb shell mkdir -p $dst
$t0 = Get-Date
foreach ($item in Get-ChildItem $src) {
    "push $($item.Name)..."
    & $Adb push $item.FullName "$dst/" | Select-Object -Last 1
}
# Arquivos enviados pelo adb ficam com dono shell (uid 2000, modo 660): o app (outro uid) nao le e o SDK diz
# "Entrypoint XEX not found". Liberar leitura para todos resolve.
& $Adb shell chmod -R a+rX $dst
"pronto em $([int]((Get-Date) - $t0).TotalSeconds) s"
& $Adb shell du -sh $dst
