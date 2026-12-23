# UFC Undisputed 3 no Android

**UFC Undisputed 3** (Xbox 360) rodando direto no celular, sem emulador: o código do jogo foi recompilado para Android,
com imagem em Vulkan e controles na tela feitos para a luta.

### [⬇ Baixar a versão mais nova](https://github.com/RayluanSilva/ufc3-recomp/releases/latest)

> **Você precisa do seu próprio UFC Undisputed 3 de Xbox 360** (o disco, sem atualização). Nenhum arquivo do jogo nem de mod
> vem com o app ou com este repositório.

*[In English](#in-english)*

![Tela inicial do launcher com o Undisputed Reborn ligado](docs/img/inicio-reborn.jpg)

## O que ele faz

- **30 ou 60 fps**, com resolução de 360p a 1440p e resolução dinâmica para segurar o fps nas cenas pesadas.
- **Botões de luta com gestos**: toque para golpear, arraste para o golpe técnico ou para mudar a altura. Dá para mover e
  redimensionar cada botão. Controle físico também funciona.
- **Undisputed Reborn 1.2**: ligue e desligue o mod na tela inicial. Outros mods que só trocam arquivos também funcionam.
- **Modo economia** para esquentar menos e gastar menos bateria.
- **Saves protegidos**: exporte, importe e volte para uma cópia automática.
- **DLC**: adicione os seus próprios pacotes.
- **Atualização pelo próprio app**: ele avisa quando sai versão nova, baixa e abre a instalação. Os saves e as opções continuam.
- Launcher em português e inglês.

| Gráficos | Controles |
|---|---|
| ![Página de gráficos](docs/img/graficos.jpg) | ![Página de controles](docs/img/controles.jpg) |

Os botões da luta, no jogo original e no Reborn:

![Botões da luta em vermelho e em dourado](docs/img/botoes.jpg)

## Do que você precisa

- Um celular **arm64** com **Android 10** ou mais novo.
- O seu jogo como imagem de disco (**.iso**) ou como pasta extraída (com o `default.xex` e a pasta `DAT`).
- Espaço livre para o jogo extraído. Durante a extração, o .iso e a pasta ocupam espaço ao mesmo tempo.

O desenvolvimento é feito em um POCO F8 Pro. Em outros aparelhos o desempenho e a imagem podem ser diferentes.

## Como instalar

1. Baixe o arquivo `.apk` da [versão mais nova](https://github.com/RayluanSilva/ufc3-recomp/releases/latest) e instale. O Android
   pede para permitir a instalação de fora da loja.
2. Abra o app, entre em **Jogo** e toque em **ESCOLHER ARQUIVO DO JOGO (.ISO)**. O launcher extrai o jogo.
   Se preferir, copie a pasta já extraída pelo USB para o caminho que aparece nessa página.
3. Toque em **JOGAR**.

### Undisputed Reborn (opcional)

1. Copie a pasta do mod (versão 1.2, cerca de 28 GB) para o celular. Ela vem dos autores do mod, não daqui.
2. Em **Mods**, toque em **ESCOLHER A PASTA DO MOD**.
3. Use a chave **Undisputed Reborn** na tela inicial para trocar entre o mod e o jogo original.

O Reborn tem saves próprios, funciona só offline e não usa os pacotes de DLC.

## Dúvidas comuns

**Está lento ou esquentando.** Em Gráficos, ligue o **Modo economia**. Se ainda pesar, baixe a resolução para 540p.

**A imagem está com defeito.** Desligue o que você mudou em Gráficos. Em celulares com GPU Adreno, você também pode importar outro
driver de vídeo na mesma página.

**Os botões não estão onde eu quero.** Em Controles, toque em **MOVER OS CONTROLES**.

**Vou perder meu save ao atualizar?** Não, se instalar por cima. Desinstalar o app apaga os saves: exporte antes, na página **Saves**.

**Encontrei um problema.** Abra uma [issue](https://github.com/RayluanSilva/ufc3-recomp/issues) com o modelo do celular, a versão do app e o
que estava acontecendo na hora. Não envie arquivos do jogo.

## In English

UFC Undisputed 3 (Xbox 360) running natively on Android (arm64, Android 10 or newer) through static recompilation, not emulation.
You need your own copy of the game (the disc, without the title update): no game or mod files are included.

1. Install the `.apk` from the [latest release](https://github.com/RayluanSilva/ufc3-recomp/releases/latest).
2. Open the app, go to **Game** and pick your `.iso`. The launcher extracts it.
3. Press **PLAY**.

The launcher is in English on phones that are not set to Portuguese. To report a problem, open an
[issue](https://github.com/RayluanSilva/ufc3-recomp/issues) with your phone model and the app version.

## Para programadores

Este repositório tem só o código do port, feito com o [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk). O que há em cada pasta e como
compilar está em [docs/COMPILAR.md](docs/COMPILAR.md).

## Licença

O código do port segue a licença BSD 3-Clause em `LICENSE-wwe2k14-recomp.txt` (base vinda do port de WWE 2K14/2K15).
UFC Undisputed 3 e suas marcas pertencem aos respectivos donos; este projeto não é afiliado a eles.
O launcher e o port partem do wwe2k14-recomp, de Jarrodfeng. A capa do Undisputed Reborn é dos autores do mod.
