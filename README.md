# ufc3-recomp

Port de **UFC Undisputed 3** (Xbox 360) para **Android (arm64)** por recompilação estática com o
[ReXGlue SDK](https://github.com/rexglue/rexglue-sdk), com renderização em Vulkan.

Este repositório contém **apenas o código do port**. Ele **não inclui** nenhum arquivo do jogo, nem o código
gerado a partir do executável. Para usar, você precisa da sua própria cópia legal do jogo.

## O que tem aqui

| Pasta | Conteúdo |
|---|---|
| `src/` | Código do port: hooks do jogo, resolução abaixo de 720p, 30/60 fps por tela, sombras, navegação por telas, DLC, estatísticas |
| `android/` | App Android: launcher (opções, em português e inglês: textos em `Lang.java`, conferidos por `tools/android/check_lang.py`), atividade do jogo, controles na tela (2 esquemas: luta e menus/telas) |
| `tools/android/` | Scripts de build (jogo, APK) e gerador da skin dos botões (`make_skin.py`) |
| `tools/reborn/` | Preparação do mod Undisputed Reborn para o codegen (junta os patches ao executável do mod) |
| `config/` | Dicas para o codegen do ReXGlue |
| `patches/rexglue-sdk.patch` | Alterações feitas no SDK (Android, áudio, Vulkan, diagnósticos) |
| `patches/ffmpeg.patch` | Alterações no FFmpeg do SDK (`thirdparty/FFmpeg`): quadros XMA completos |
| `thirdparty/libadrenotools` | Submódulo: drivers Vulkan customizados (Adreno) |

## O que NÃO está incluído

- `default.xex` e a pasta `DAT` do jogo (coloque em `game_data/extracted/`)
- `generated/` (código C++ gerado do executável: rode o codegen localmente)
- Capa do jogo (`android/assets/cover.jpg`, `android/icon.png`): opcional; sem ela o build gera um ícone simples
- Chave de assinatura (`android/ufc3-debug.jks`): o build cria uma chave de debug automaticamente

## Build (Windows, para Android)

1. Clone com submódulos: `git clone --recursive https://github.com/RayluanSilva/ufc3-recomp`
2. SDK: clone o `rexglue-sdk` no commit base `f5337cd` em `../toolchain/rexglue-sdk-src` e aplique
   `git apply patches/rexglue-sdk.patch`; depois, em `thirdparty/FFmpeg`, `git apply patches/ffmpeg.patch` (decodificador XMA)
3. Toolchain em `../toolchain/` (LLVM, CMake, Ninja, Android NDK r29, JDK, build-tools) e build do SDK:
   `toolchain/build_sdk_android.ps1`
4. Jogo em `game_data/extracted/` (pasta com `default.xex` e `DAT/`) e codegen do ReXGlue com `ufc3_manifest.toml`
5. `tools/android/build_game_android.ps1` e depois `tools/android/build_apk.ps1 -Install`
6. Copie os arquivos do jogo para o aparelho com `tools/android/push_game.ps1`
7. Opcional, AutoFDO: com uma luta rodando no aparelho (o build instalado deve ser o de `out/android`), rode
   `python -I tools/android/make_autofdo.py`. Ele grava `profiles/ufc3.afdo`, que o
   `build_game_android.ps1 -Reconfigure` seguinte usa para otimizar o código do jogo.

8. Opcional, mod Undisputed Reborn 1.2 (aba MODS do launcher; os arquivos do mod não estão aqui): com a pasta do mod e os
   `*.patch.toml` dele, rode `python -I tools/reborn/prepare.py <pasta do mod> <pasta dos patches>`, depois
   `build_game_android.ps1 -Reborn` e `build_apk.ps1`. O APK leva as duas bibliotecas e o launcher escolhe qual usar.
   Sem recompilar nada, a aba MODS também aceita mods só de arquivos: a pasta completa do jogo com o `default.xex` original,
   ou só os arquivos trocados (uma pasta `DAT`), que ela junta ao jogo extraído por atalhos, sem copiar.

Requer Android 10 (API 29) ou mais novo, arm64.

## Licença

O código do port segue a licença BSD 3-Clause em `LICENSE-wwe2k14-recomp.txt` (base vinda do port de WWE 2K14/2K15).
UFC Undisputed 3 e suas marcas pertencem aos respectivos donos; este projeto não é afiliado a eles.
