package com.recomp.ufc3;

import android.app.Activity;
import android.content.Context;

import java.util.HashMap;
import java.util.Locale;
import java.util.Map;

// The app's own texts (launcher, in-game dialog, touch controls) in English. The code has them in Portuguese; t() gives the
// text for the language chosen, f() does the same for a sentence with %s in it. A text missing here is shown in Portuguese:
// tools/android/check_lang.py lists those. The game's own language is another choice (user_language).
final class Lang {
    static final String PREF = "launcher_lang";  // auto, pt, en
    private static volatile boolean english;
    private static final Map<String, String> EN = new HashMap<>();

    private Lang() {}

    static void init(Activity a) {
        String l = a.getSharedPreferences(LauncherActivity.PREFS, Context.MODE_PRIVATE).getString(PREF, "auto");
        english = l.equals("en") || l.equals("auto") && !Locale.getDefault().getLanguage().equals("pt");
    }

    static String t(String s) {
        if (!english || s == null) return s;
        String e = EN.get(s);
        return e != null ? e : s;
    }

    static String[] t(String[] s) {
        String[] out = new String[s.length];
        for (int i = 0; i < s.length; i++) out[i] = t(s[i]);
        return out;
    }

    static String f(String s, Object... args) {
        Object[] a = new Object[args.length];
        for (int i = 0; i < a.length; i++) a[i] = args[i] instanceof String ? t((String) args[i]) : args[i];
        return String.format(Locale.ROOT, t(s), a);
    }

    private static void p(String pt, String en) { EN.put(pt, en); }

    static {
        // Frame
        p("Recompilação para Android", "Recompiled for Android");
        p("JOGAR", "PLAY");
        p("Baseado no wwe2k14-recomp de Jarrodfeng. UFC Undisputed 3 pertence aos seus donos: use o seu próprio disco.",
                "Based on wwe2k14-recomp by Jarrodfeng. UFC Undisputed 3 belongs to its owners: use your own disc.");
        p("O jogo não chegou a rodar com o driver %s: voltei para o driver do celular.", "The game did not get to run with the driver %s: back to the phone's driver.");
        p("Mod ligado: %s", "Mod on: %s");
        p("Mod ligado, mas a pasta dele não está acessível (MODS)", "Mod on, but its folder cannot be reached (MODS)");
        p("Arquivos do jogo: pasta extraída", "Game files: extracted folder");
        p("Arquivos do jogo: %s", "Game files: %s");
        p("Arquivos do jogo: %s (USB)", "Game files: %s (USB)");
        p("arquivo escolhido", "chosen file");
        p("arquivo", "file");
        p("Escolha os arquivos do jogo para jogar", "Choose the game files to play");
        p("  ·  DLC: %s pacote(s)", "  ·  DLC: %s pack(s)");

        // Game files
        p("SEU JOGO", "YOUR GAME");
        p("Pronto: pasta do jogo extraída\nEm %s", "Ready: extracted game folder\nIn %s");
        p("Pronto: %s\nO arquivo que você escolheu. O app mantém a permissão para lê-lo.", "Ready: %s\nThe file you chose. The app keeps the permission to read it.");
        p("Pronto: %s\nImagem de disco (.iso) da pasta do USB (abaixo).", "Ready: %s\nDisc image (.iso) from the USB folder (below).");
        p("Nenhum arquivo do jogo ainda", "No game files yet");
        p("O seu próprio UFC Undisputed 3 de Xbox 360 (o disco, sem atualização), como imagem de disco (.iso) ou a pasta extraída (com o default.xex e a pasta DAT). Nada do jogo vem com o app.\n"
                + "Um .iso escolhido aqui (XISO ou a imagem completa do disco) é extraído pelo próprio launcher para a pasta do jogo.",
                "Your own UFC Undisputed 3 for Xbox 360 (the disc, without the update), as a disc image (.iso) or the extracted folder (with default.xex and the DAT folder). Nothing of the game comes with the app.\n"
                + "An .iso chosen here (XISO or the full disc image) is extracted by the launcher into the game folder.");
        p("ESCOLHER ARQUIVO DO JOGO (.ISO)", "CHOOSE THE GAME FILE (.ISO)");
        p("EXTRAIR %s", "EXTRACT %s");
        p("ESQUECER O ARQUIVO ESCOLHIDO", "FORGET THE CHOSEN FILE");
        p("OU COPIE PELO USB", "OR COPY OVER USB");
        p("Ligue o celular num PC e copie o .iso (ou o conteúdo da pasta do jogo extraída) para:", "Connect the phone to a PC and copy the .iso (or the content of the extracted game folder) to:");
        p("Um arquivo escolhido vale primeiro; sem ele, o app procura nessa pasta.", "A chosen file comes first; without one, the app looks in this folder.");
        p("Extrair %s?", "Extract %s?");
        p("O launcher extrai a imagem de disco para a pasta do jogo (o mesmo formato da pasta extraída, com o default.xex e a pasta DAT). "
                + "Precisa de espaço livre do tamanho do jogo (~7 GB). Depois você pode apagar o .iso.",
                "The launcher extracts the disc image into the game folder (the same layout as the extracted folder, with default.xex and the DAT folder). "
                + "It needs free space for the whole game (~7 GB). You can delete the .iso afterwards.");
        p("EXTRAIR", "EXTRACT");
        p("Agora não", "Not now");
        p("Apagar %s?", "Delete %s?");
        p("O jogo já está extraído e roda da pasta. O .iso não é mais necessário e ocupa %s.", "The game is extracted and runs from the folder. The .iso is no longer needed and takes %s.");
        p("APAGAR", "DELETE");
        p("Manter", "Keep");
        p("Lendo %s...", "Reading %s...");
        p("Extraindo o jogo", "Extracting the game");
        p("CANCELAR", "CANCEL");
        p("Cancelando...", "Cancelling...");
        p("%s não é uma imagem de Xbox 360 reconhecida; o jogo vai tentar abri-lo assim mesmo.", "%s is not a known Xbox 360 image; the game will try to open it anyway.");
        p("%s não tem o default.xex: não parece ser o disco do jogo.", "%s has no default.xex: it does not look like the game's disc.");
        p("espaço insuficiente: precisa de %.1f GB, livre %.1f GB", "not enough space: needs %.1f GB, %.1f GB free");
        p("%d%%  (%.1f de %.1f GB)\n%s", "%d%%  (%.1f of %.1f GB)\n%s");
        p("Jogo extraído: %s arquivos", "Game extracted: %s files");
        p("Extração cancelada", "Extraction cancelled");
        p("Falhou: %s", "Failed: %s");
        p("Espere a cópia anterior terminar", "Wait for the previous copy to finish");
        p("Espere a cópia terminar", "Wait for the copy to finish");
        p("Escolha os arquivos do jogo primeiro (Jogo)", "Choose the game files first (Game)");
        p("imagem danificada (pastas demais)", "damaged image (too many folders)");
        p("imagem danificada (tabela fora do arquivo)", "damaged image (table outside the file)");
        p("imagem danificada (nome fora da tabela)", "damaged image (name outside the table)");
        p("imagem incompleta: %s passa do fim do arquivo", "incomplete image: %s goes past the end of the file");
        p("não deu para criar %s", "could not create %s");
        p("fim inesperado da imagem em %s", "unexpected end of the image in %s");
        p("não deu para mover %s", "could not move %s");
        p("fim inesperado da imagem", "unexpected end of the image");

        // Graphics
        p("RESOLUÇÃO", "RESOLUTION");
        p("Resolução", "Resolution");
        p("Tamanho em que o jogo desenha; a imagem é ampliada até a tela. Abaixo de 720p fica mais leve "
                + "(540p: GPU de ~21 para ~18 ms na luta), acima fica mais nítido e bem mais pesado. 1080p = 540p desenhado em dobro.",
                "The size the game draws at; the picture is scaled up to the screen. Below 720p is lighter "
                + "(540p: GPU from ~21 to ~18 ms in a fight), above is sharper and much heavier. 1080p = 540p drawn doubled.");
        p("Snapdragon Game Super Resolution: amplia a imagem até a tela com mais nitidez que um esticar simples.", "Snapdragon Game Super Resolution: scales the picture up to the screen sharper than a plain stretch.");
        p("Nitidez do SGSR", "SGSR sharpness");
        p("Quanto o SGSR realça as bordas. Mais alto = mais nítido, e pode serrilhar.", "How much SGSR brings out the edges. Higher = sharper, and may look jagged.");
        p("Suave", "Soft");
        p("Padrão", "Default");
        p("Forte", "Strong");
        p("Máxima", "Maximum");
        p("TELA", "SCREEN");
        p("Proporção", "Aspect ratio");
        p("Barras pretas = 16:9 do jogo com bordas nas laterais. Esticar = preenche a tela toda (deforma um pouco).", "Black bars = the game's 16:9 with borders on the sides. Stretch = fills the whole screen (slightly distorted).");
        p("Barras pretas", "Black bars");
        p("Esticar", "Stretch");
        p("Taxa de atualização da tela", "Screen refresh rate");
        p("60 Hz = cada quadro do jogo fica o mesmo tempo na tela (mais liso; o jogo é 60 fps). "
                + "120 Hz / Automático = a tela do celular decide, pode dar tremidas.",
                "60 Hz = every frame of the game stays the same time on the screen (smoother; the game is 60 fps). "
                + "120 Hz / Automatic = the phone's screen decides, it may judder.");
        p("Automático", "Automatic");
        p("Sincronia vertical (V-Sync)", "Vertical sync (V-Sync)");
        p("Desligada pode dar mais quadros por segundo, com cortes na imagem (tearing).", "Off may give more frames per second, with tearing.");
        p("JOGO", "GAME");
        p("Taxa de quadros", "Frame rate");
        p("60 = a do jogo. 30 = o modo 30 fps do próprio jogo, em velocidade normal (o mesmo das cinemáticas "
                + "do Xbox 360): mais estável e mais leve para a GPU e a bateria. A seleção de lutador e a criação de "
                + "lutador ficam a 60 (lá as animações só andam na velocidade certa a 60).",
                "60 = the game's own. 30 = the game's own 30 fps mode, at normal speed (the one of the Xbox 360 "
                + "cutscenes): steadier and lighter on the GPU and the battery. Fighter select and fighter creation "
                + "stay at 60 (their animations only run at the right speed at 60).");
        p("Sombras", "Shadows");
        p("Desligadas = sem os mapas de sombra dos lutadores. Na luta a GPU gasta ~9 ms a menos por quadro (720p: ~25 -> ~16 ms) "
                + "(medido no POCO F8 Pro). Os lutadores ficam um pouco mais claros. O resto da imagem não muda.",
                "Off = no shadow maps for the fighters. In a fight the GPU takes ~9 ms less per frame (720p: ~25 -> ~16 ms) "
                + "(measured on a POCO F8 Pro). The fighters look slightly brighter. The rest of the picture does not change.");
        p("Ligadas", "On");
        p("Desligadas", "Off");
        p("RENDERIZADOR", "RENDERER");
        p("O TRUE NATIVE completo: o jogo entrega o desenho direto ao renderizador (gancho na camada D3D do jogo, como no 2K15), "
                + "sem passar pelo processador de comandos do Xbox 360. Menos trabalho de GPU e CPU.",
                "The full TRUE NATIVE: the game hands its drawing straight to the renderer (hooks in the game's D3D layer, as in 2K15), "
                + "without the Xbox 360 command processor. Less GPU and CPU work.");
        p("Resolve nativo (experimental)", "Native resolve (experimental)");
        p("As cópias da imagem renderizada para texturas (reflexos, telões, efeitos) "
                + "saem direto da imagem da GPU para a textura, numa passada só, sem a cópia intermediária e sem recarregar a textura. "
                + "Menos trabalho para a GPU. Primeira versão: se alguma textura ficar errada, desligue.",
                "Copies of the rendered picture into textures (reflections, arena screens, effects) "
                + "go straight from the GPU image to the texture in one pass, without the copy in between and without loading the texture again. "
                + "Less work for the GPU. First version: if a texture looks wrong, turn it off.");
        p("Resolução dinâmica", "Dynamic resolution");
        p("Com o TRUE NATIVE: quando a GPU passa de 80% do tempo do quadro, a luta é desenhada um pouco menor (até 75% de cada lado) "
                + "e volta ao tamanho cheio quando a GPU folga. Segura o fps e a temperatura nas cenas pesadas.",
                "With TRUE NATIVE: when the GPU goes over 80% of the frame time, the fight is drawn a little smaller (down to 75% of each side) "
                + "and returns to full size when the GPU has room. Holds the fps and the temperature in heavy scenes.");
        p("FILTRO DE TEXTURAS", "TEXTURE FILTER");
        p("Filtro de texturas", "Texture filter");
        p("Padrão = o do próprio jogo. 8x e 16x deixam o octógono e o chão mais nítidos de longe.", "Default = the game's own. 8x and 16x make the octagon and the floor sharper at a distance.");
        p("IDIOMA", "LANGUAGE");
        p("Idioma do launcher", "Launcher language");
        p("Automático = português num celular em português, inglês nos outros.", "Automatic = Portuguese on a phone set to Portuguese, English on the others.");
        p("Português (Brasil)", "Português (Brasil)");  // each language by its own name
        p("Idioma do jogo", "Game language");
        p("Automático = o do celular, se o jogo tiver (senão inglês).", "Automatic = the phone's, if the game has it (otherwise English).");
        p("Inglês", "English");
        p("Francês", "French");
        p("Alemão", "German");
        p("Espanhol", "Spanish");
        p("Italiano", "Italian");
        p("Português", "Portuguese");
        p("DESEMPENHO", "PERFORMANCE");
        p("Ajustes de desempenho", "Performance settings");
        p("As otimizações de GPU e de envio de quadros do port do WWE 2K15 (as que não dependem do jogo). Desligue só para testar.", "The GPU and frame delivery optimizations of the WWE 2K15 port (the ones that do not depend on the game). Turn off only to test.");
        p("Dica de desempenho para a CPU", "CPU performance hint");
        p("Avisa o Android (ADPF) quais threads do jogo são pesadas e a meta de fps (30 ou 60, a que o jogo está usando), para ele subir o clock na hora certa.",
                "Tells Android (ADPF) which game threads are heavy and the fps target (30 or 60, the one in use), so it raises the clock at the right time.");
        p("Mostrar FPS na tela", "Show FPS on screen");
        p("Barra no topo, ao centro: FPS, uso da CPU e da GPU (%) e a RAM usada pelo jogo, durante o jogo.", "Bar at the top centre: FPS, CPU and GPU use (%) and the RAM the game uses, while playing.");
        p("Registro de desempenho (CSV)", "Performance log (CSV)");
        p("Grava FPS e tempo de quadro a cada segundo em Android/data/com.recomp.ufc3/files/logs/perf.csv.", "Writes FPS and frame time every second to Android/data/com.recomp.ufc3/files/logs/perf.csv.");
        p("DRIVER DE VÍDEO", "GRAPHICS DRIVER");
        p("INÍCIO", "START");
        p("Abrir direto no jogo", "Start the game directly");
        p("O app abre o jogo sem passar por esta tela. No jogo, Voltar → \"Voltar para o launcher\" traz você de volta.", "The app opens the game without this screen. In the game, Back → \"Back to the launcher\" returns here.");
        p("AINDA NÃO DISPONÍVEL NO UFC 3", "NOT AVAILABLE IN UFC 3 YET");
        p("Do launcher do 2K15 ainda faltam, porque dependem de endereços do próprio jogo que precisam ser achados no UFC 3:\n"
                + "• Profundidade de campo e densidade da plateia\n"
                + "• Controles por tela (botões com o nome da ação em cada tela)\n"
                + "• Drivers de vídeo embutidos no app (importe um .zip de driver acima: Turnip / AdrenoTools)",
                "Still missing from the 2K15 launcher, because they depend on addresses of the game itself that must be found in UFC 3:\n"
                + "• Depth of field and crowd density\n"
                + "• Controls per screen (buttons with the action's name on each screen)\n"
                + "• Graphics drivers built into the app (import a driver .zip above: Turnip / AdrenoTools)");
        p("Do celular", "Phone's own");
        p("Driver de vídeo", "Graphics driver");
        p("Do celular = o driver Adreno do sistema. Um driver importado (Turnip/Mesa, pacotes do AdrenoTools) "
                + "pode render mais ou corrigir gráficos. Se o jogo fechar com ele, o launcher volta sozinho para o do celular.",
                "Phone's own = the system's Adreno driver. An imported driver (Turnip/Mesa, AdrenoTools packages) "
                + "may be faster or fix graphics. If the game closes with it, the launcher goes back to the phone's by itself.");
        p("IMPORTAR DRIVER (.ZIP OU .SO)", "IMPORT A DRIVER (.ZIP OR .SO)");
        p("APAGAR O DRIVER ESCOLHIDO", "DELETE THE CHOSEN DRIVER");
        p("Escolha acima o driver importado que quer apagar", "Choose above the imported driver to delete");
        p("Driver apagado", "Driver deleted");
        p("Importando o driver...", "Importing the driver...");
        p("Não deu para criar a pasta de drivers", "Could not create the drivers folder");
        p("Nenhum driver (.so) em %s", "No driver (.so) in %s");
        p("Vários .so em %s e nenhum meta.json dizendo qual é o driver", "Several .so files in %s and no meta.json saying which one is the driver");
        p("%s: o meta.json dele aponta %s, que não está no pacote", "%s: its meta.json points to %s, which is not in the package");
        p("%s não é um driver: escolha um .zip de driver ou um .so", "%s is not a driver: choose a driver .zip or a .so");
        p("Não deu para guardar o driver", "Could not store the driver");
        p("Driver adicionado e escolhido: %s", "Driver added and chosen: %s");
        p("Não deu para ler %s: %s", "Could not read %s: %s");
        p("é pequeno demais para ser uma biblioteca", "is too small to be a library");
        p("não é uma biblioteca (sem cabeçalho ELF)", "is not a library (no ELF header)");
        p("não é uma biblioteca de 64 bits", "is not a 64-bit library");
        p("não é para celulares ARM de 64 bits", "is not for 64-bit ARM phones");
        p("não é uma biblioteca compartilhada", "is not a shared library");

        // Touch controls
        p("MOSTRAR CONTROLES NA TELA", "SHOW TOUCH CONTROLS");
        p("Mostrar", "Show");
        p("Automático = somem enquanto um controle físico estiver conectado.", "Automatic = hidden while a physical controller is connected.");
        p("Sempre", "Always");
        p("Desligado", "Off");
        p("Um controle de Xbox desenhado sobre o jogo: analógicos, direcional, A B X Y, bumpers, gatilhos, clique dos analógicos e Start / Back no alto.",
                "An Xbox controller drawn over the game: sticks, D-pad, A B X Y, bumpers, triggers, stick clicks and Start / Back at the top.");
        p("APARÊNCIA", "LOOK");
        p("Skin dos botões", "Button skin");
        p("Octógono UFC = botões em octógono com um ícone de MMA para cada golpe. Com o Undisputed Reborn ligado, eles ficam dourados. Minha imagem = o arquivo skin.png "
                + "(1280 x 2560, no formato das outras skins) na pasta Android/data/com.recomp.ufc3/files. Vale com \"Botões por tela\" ligado.",
                "UFC octagon = octagonal buttons with an MMA icon for each strike. With Undisputed Reborn on, they turn gold. My picture = the file skin.png "
                + "(1280 x 2560, laid out like the other skins) in the folder Android/data/com.recomp.ufc3/files. Works with \"Buttons per screen\" on.");
        p("Clássica", "Classic");
        p("Octógono UFC", "UFC octagon");
        p("Minha imagem", "My picture");
        p("Tamanho", "Size");
        p("Opacidade", "Opacity");
        p("Vibrar ao tocar", "Vibrate on touch");
        p("Uma vibração curta a cada botão.", "A short vibration for each button.");
        p("Botões por tela", "Buttons per screen");
        p("Cada tela mostra só os botões que usa, com ícones próprios: luta, menus, pausa, "
                + "cinemáticas, seleção de lutador e criação de lutador. Desligado = todos os botões sempre.",
                "Each screen shows only the buttons it uses, with its own icons: fight, menus, pause, "
                + "cutscenes, fighter select and fighter creation. Off = all the buttons, always.");
        p("Gestos na luta", "Fight gestures");
        p("Golpes: toque = golpe, arrastar para baixo = golpe técnico, arrastar para cima = altura. "
                + "Um botão DEFESA: segurar = defesa alta, arrastar para baixo = defesa baixa. Técnico, defesa baixa e direcional "
                + "saem da tela (voltam com OCULTAR em Mover os controles). Desligado = os botões de antes.",
                "Strikes: tap = strike, drag down = technical strike, drag up = height. "
                + "One GUARD button: hold = high guard, drag down = low guard. Technical, low guard and the D-pad "
                + "leave the screen (HIDE in Move the controls brings them back). Off = the buttons from before.");
        p("POSIÇÕES", "POSITIONS");
        p("MOVER OS CONTROLES", "MOVE THE CONTROLS");
        p("PÔR OS CONTROLES DE VOLTA", "RESET THE CONTROLS");
        p("Controles de volta aos lugares padrão", "Controls back in their default places");
        p("Não deu para mudar os controles", "Could not change the controls");
        p("Você está arrumando os botões do Undisputed Reborn. Os do jogo original não mudam. Enquanto você não salvar botões para o Reborn, ele usa os do original.",
                "You are arranging the Undisputed Reborn buttons. The original game's do not change. Until you save buttons for Reborn, it uses the original's.");
        p("USAR OS BOTÕES DO JOGO ORIGINAL", "USE THE ORIGINAL GAME'S BUTTONS");
        p("O Reborn agora usa os botões do jogo original", "Reborn now uses the original game's buttons");
        p("Arraste um controle para onde o polegar quer (A B X Y andam juntos); toque num controle e deslize a barra acima dele para mudar o tamanho. No jogo: Voltar → Mover controles faz o mesmo.",
                "Drag a control to where your thumb wants it (A B X Y move together); tap a control and slide the bar above it to change its size. In the game: Back → Move controls does the same.");
        p("COMPLETO", "FULL");
        p("LUTA", "FIGHT");
        p("PAUSA", "PAUSE");
        p("CINEMÁTICAS", "CUTSCENES");
        p("SELEÇÃO", "SELECT");
        p("CRIAR LUTADOR", "CREATE FIGHTER");
        p("GIRAR", "ROTATE");
        p("GIRAR / ZOOM", "ROTATE / ZOOM");
        p("SALVAR", "SAVE");
        p("PADRÃO", "DEFAULT");
        p("TELA: %s  ▶", "SCREEN: %s  ▶");
        p("MOSTRAR BOTÃO", "SHOW BUTTON");
        p("OCULTAR BOTÃO", "HIDE BUTTON");
        p("TÉCNICO", "TECHNICAL");
        p("ALTURA", "HEIGHT");
        p("DEF. BAIXA", "LOW GUARD");
        p("ARRASTE PARA MOVER, TOQUE PARA MUDAR O TAMANHO", "DRAG TO MOVE, TAP TO CHANGE THE SIZE");
        p("Continuar jogando", "Keep playing");
        p("Mover controles", "Move controls");
        p("Voltar para o launcher", "Back to the launcher");
        p("Sair", "Quit");
        p("Sair do jogo? O que não foi salvo será perdido.", "Quit the game? Anything not saved will be lost.");

        // DLC
        p("CONTEÚDO PARA DOWNLOAD", "DOWNLOADABLE CONTENT");
        p("Usar DLC", "Use DLC");
        p("Os pacotes abaixo carregam com o jogo. Na primeira vez que um pacote entra, o jogo demora um pouco mais para abrir (ele é desempacotado uma vez).",
                "The packs below load with the game. The first time a pack goes in, the game takes a little longer to open (it is unpacked once).");
        p("ADICIONAR ARQUIVOS DE DLC", "ADD DLC FILES");
        p("Escolha os pacotes como estão no HD do console (copiados com o FATXplorer, por exemplo: os arquivos da pasta Content\\0000000000000000\\5451087D\\00000002).",
                "Choose the packs as they are on the console's HD (copied with FATXplorer, for example: the files in the folder Content\\0000000000000000\\5451087D\\00000002).");
        p("Ou copie pelo USB para essa pasta e toque em PROCURAR DE NOVO:", "Or copy them over USB to this folder and tap SEARCH AGAIN:");
        p("PROCURAR DE NOVO", "SEARCH AGAIN");
        p("PACOTES", "PACKS");
        p("Nenhum pacote ainda.", "No packs yet.");
        p("Ligado", "On");
        p("REMOVER", "REMOVE");
        p("Pacote removido", "Pack removed");
        p("Copiando %s pacote(s)...", "Copying %s pack(s)...");
        p("%s pacote(s) adicionado(s)", "%s pack(s) added");

        // Saves
        p("SEU SAVE", "YOUR SAVE");
        p("Nenhum save ainda (o jogo cria um na primeira vez que salva).", "No save yet (the game makes one the first time it saves).");
        p("%s arquivos, %s", "%s files, %s");
        p("EXPORTAR SAVE (.ZIP)", "EXPORT SAVE (.ZIP)");
        p("Nenhum save para exportar", "No save to export");
        p("IMPORTAR SAVE (.ZIP)", "IMPORT SAVE (.ZIP)");
        p("Importar troca o save atual; o antigo fica ao lado como cópia de segurança (user.before_import).", "Importing replaces the current save; the old one stays beside it as a backup (user.before_import).");
        p("CÓPIAS ANTES DO JOGAR", "COPIES BEFORE PLAY");
        p("Nenhuma ainda: uma cópia do save é guardada a cada JOGAR quando ele mudou (duas cópias, no máximo 64 MB).", "None yet: a copy of the save is kept at each PLAY when it changed (two copies, 64 MB at most).");
        p("Cópia %s (a mais nova)", "Copy %s (the newest)");
        p("Cópia %s", "Copy %s");
        p("RESTAURAR ESTA CÓPIA", "RESTORE THIS COPY");
        p("TOQUE DE NOVO PARA RESTAURAR A CÓPIA %s", "TAP AGAIN TO RESTORE COPY %s");
        p("Restaurando...", "Restoring...");
        p("Cópia restaurada", "Copy restored");
        p("Restaurar guarda o save atual ao lado como user.before_restore.", "Restoring keeps the current save beside it as user.before_restore.");
        p("Exportando o save...", "Exporting the save...");
        p("Save exportado (%s arquivos)", "Save exported (%s files)");
        p("Importando o save...", "Importing the save...");
        p("Save importado (%s arquivos)", "Save imported (%s files)");
        p("caminho inválido no .zip: %s", "invalid path in the .zip: %s");
        p("não deu para separar o save atual", "could not set the current save aside");
        p("não deu para pôr o save novo (o antigo está em %s)", "could not put the new save in place (the old one is in %s)");

        // Mods
        p("MOD ESCOLHIDO", "CHOSEN MOD");
        p("Nenhuma pasta escolhida", "No folder chosen");
        p("Ligado: o JOGAR abre o mod", "On: PLAY opens the mod");
        p("Desligado: o JOGAR abre o jogo original", "Off: PLAY opens the original game");
        p("A pasta não está acessível", "The folder cannot be reached");
        p("Jogar com o mod", "Play with the mod");
        p("Usar os saves do jogo original", "Use the original game's saves");
        p("Desligado, o mod tem saves próprios. Ligue só se o mod não mexe em lutadores nem na carreira (texturas, músicas, menus).",
                "Off, the mod has its own saves. Turn on only if the mod does not touch fighters or the career (textures, music, menus).");
        p("ESCOLHER OUTRA PASTA", "CHOOSE ANOTHER FOLDER");
        p("ESCOLHER A PASTA DO MOD", "CHOOSE THE MOD'S FOLDER");
        p("Basta a pasta do mod: copie para o celular e escolha ela aqui. O app descobre o tipo e liga. Nada é copiado nem alterado, e o jogo original continua como está.",
                "The mod's folder is enough: copy it to the phone and choose it here. The app finds out its kind and turns it on. Nothing is copied or changed, and the original game stays as it is.");
        p("• %s (pasta com o default.xex e a DAT, ~28 GB): não precisa do jogo original.\n", "• %s (folder with default.xex and DAT, ~28 GB): does not need the original game.\n");
        p("• %s: este APK foi montado sem o código dele.\n", "• %s: this APK was built without its code.\n");
        p("• Jogo modificado, com o default.xex original: a pasta inteira.\n"
                + "• Só os arquivos trocados (uma pasta DAT ou o que vai dentro dela): precisa do seu jogo extraído em Jogo.\n"
                + "Outros mods que mudam o default.xex não funcionam: o código deles precisa ser recompilado no PC.",
                "• A modified game with the original default.xex: the whole folder.\n"
                + "• Only the changed files (a DAT folder or what goes inside it): needs your game extracted in Game.\n"
                + "Other mods that change default.xex do not work: their code has to be recompiled on a PC.");
        p("Textos que o mod só mudou em inglês (nomes de lutadores, por exemplo) aparecem também no idioma escolhido para o jogo, no texto do mod.",
                "Texts the mod changed only in English (fighter names, for example) also show in the language chosen for the game, as the mod wrote them.");
        p("O %s tem saves próprios e não usa os pacotes de DLC. Só funciona offline. Nada do mod vem com o app: use a sua cópia, dos autores dele.",
                "%s has its own saves and does not use the DLC packs. It only works offline. Nothing of the mod comes with the app: use your own copy, from its authors.");
        p("Copie a pasta do mod para dentro desta e toque em PROCURAR (assim não precisa de permissão):", "Copy the mod's folder into this one and tap SEARCH (no permission needed this way):");
        p("PROCURAR", "SEARCH");
        p("ESQUECER ESTA PASTA", "FORGET THIS FOLDER");
        p("Permitir acesso à pasta do mod", "Allow access to the mod's folder");
        p("Para ler os arquivos do mod direto da pasta, sem copiar 28 GB, o Android exige o \"acesso a todos os arquivos\". "
                + "Ligue a chave na próxima tela e volte. O app só lê a pasta escolhida.",
                "To read the mod's files straight from the folder, without copying 28 GB, Android requires \"all files access\". "
                + "Turn the switch on in the next screen and come back. The app only reads the chosen folder.");
        p("ABRIR", "OPEN");
        p("Conferindo o mod...", "Checking the mod...");
        p("%s: pronto e ligado", "%s: ready and on");
        p("A pasta do mod não está acessível: escolha de novo ou desligue o mod", "The mod's folder cannot be reached: choose it again or turn the mod off");
        p("Juntando o mod ao jogo...", "Joining the mod with the game...");
        p("Escolha uma pasta do armazenamento do celular ou do cartão SD", "Choose a folder in the phone's storage or on the SD card");
        p("Este APK foi montado sem o código do %s", "This APK was built without the code of %s");
        p("Jogo modificado (pasta completa)", "Modified game (whole folder)");
        p("Mod de arquivos (%s arquivo(s) do jogo trocado(s))", "Files mod (%s game file(s) replaced)");
        p("O app não consegue ler %s", "The app cannot read %s");
        p("Essa pasta só tem os arquivos trocados pelo mod.", "This folder only has the files the mod changes.");
        p("Não achei um default.xex com a pasta DAT em %s.", "No default.xex with a DAT folder in %s.");
        p(" Para usar um mod só de arquivos, extraia antes o seu jogo em Jogo.", " To use a files-only mod, first extract your game in Game.");
        p("Não reconheci um mod em %s: não tem o default.xex com a pasta DAT, nem arquivos com o nome dos arquivos do jogo",
                "No mod found in %s: it has no default.xex with a DAT folder, and no files named like the game's");
        p("O default.xex dessa pasta tem um código que este app não conhece (não é o do jogo original nem o do %s). "
                + "Mod que muda o código precisa ser recompilado no PC para uma versão nova do app.",
                "The default.xex in this folder has code this app does not know (neither the original game's nor %s's). "
                + "A mod that changes the code has to be recompiled on a PC for a new version of the app.");
        p("A cópia está incompleta: falta %s", "The copy is incomplete: %s is missing");
        // Update
        p("ATUALIZAÇÃO", "UPDATE");
        p("Início", "Home");
        p("Jogo", "Game");
        p("Gráficos", "Graphics");
        p("Controles", "Controls");
        p("Mods", "Mods");
        p("Atualização", "Update");
        p("ESCOLHER O JOGO", "CHOOSE THE GAME");
        p("ECONOMIA", "BATTERY SAVER");
        p("Modo economia", "Battery saver");
        p("Para o celular esquentar menos e a bateria durar mais. Ligado, o jogo roda a 30 fps, sem sombras, com a tela a 60 Hz, resolução de no máximo 720p, resolução dinâmica e o filtro de texturas padrão. Estas opções abaixo ficam guardadas e voltam a valer ao desligar. Vale a partir do próximo JOGAR.", "For a cooler phone and a longer battery. When on, the game runs at 30 fps, without shadows, with the screen at 60 Hz, at most 720p, dynamic resolution and the default texture filter. Those options below are kept and apply again when you turn it off. It takes effect the next time you press PLAY.");
        p("Para aliviar ainda mais, escolha uma resolução menor (540p, por exemplo): o modo economia respeita.", "To lighten it further, pick a lower resolution (540p, for example): battery saver keeps it.");
        p("  ·  Modo economia ligado", "  ·  Battery saver on");
        p("VERSÃO", "VERSION");
        p("Instalada: %s", "Installed: %s");
        p("PROCURAR ATUALIZAÇÃO", "CHECK FOR AN UPDATE");
        p("Avisar quando houver versão nova", "Tell me about new versions");
        p("Ao abrir, o launcher pergunta ao GitHub qual é a última versão e mostra as novidades. Nada do celular é enviado.", "When it opens, the launcher asks GitHub for the latest version and shows what is new. Nothing about the phone is sent.");
        p("O app baixa a versão nova do GitHub, confere o arquivo e abre o instalador do Android. Os saves e as opções continuam. Na primeira vez o Android pede para permitir a instalação por este app.", "The app downloads the new version from GitHub, checks the file and opens Android's installer. Saves and options stay. The first time, Android asks you to allow installs by this app.");
        p("ATUALIZAR PARA A v%s", "UPDATE TO v%s");
        p("Procurando atualização...", "Checking for an update...");
        p("Você já tem a última versão (%s)", "You have the latest version (%s)");
        p("Atualizar para a v%s?", "Update to v%s?");
        p("Download de %d MB. Se o jogo estiver aberto, ele fecha na instalação.", "%d MB download. If the game is open, it closes during the install.");
        p("ATUALIZAR", "UPDATE");
        p("Baixando...", "Downloading...");
        p("Atualizando para a v%s", "Updating to v%s");
        p("%d%%  (%.1f de %.1f MB)", "%d%%  (%.1f of %.1f MB)");
        p("Abrindo o instalador do Android...", "Opening Android's installer...");
        p("Atualização cancelada", "Update cancelled");
        p("O Android não instalou: %s", "Android did not install it: %s");
        p("a versão publicada não tem o .apk", "the published version has no .apk");
        p("espaço insuficiente no celular", "not enough space on the phone");
        p("o arquivo baixado veio com defeito, tente de novo", "the downloaded file is damaged, try again");
        p("o arquivo baixado não é deste app", "the downloaded file is not this app");
        p("a versão instalada já é mais nova", "the installed version is already newer");
    }
}
