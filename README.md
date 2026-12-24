# ArcadeOS

Sistema de emulação arcade bare-metal para Raspberry Pi 3 Model B (ARM32),
desenvolvido em C++ sobre o [Circle](https://github.com/rsta2/circle),
tendo como alvo principal o core `mame2003-plus`.

## Estado atual

- Inicialização bare-metal ARM32 (`kernel8-32.img`) com resolução automática até **1080p@60Hz** (RGB565 double-buffer + VSync via `C2DGraphics`).
- Subsistema de áudio bare-metal (`CAudioManager`) com saída selecionável **HDMI / PWM (P2 3.5mm)** em 48 kHz Stereo S16LE e teste sonoro (chime).
- Camada host **`libretro`** (`arcadeos/retro/`) pronta para `mame2003-plus`, com core interativo de validação a 60 Hz (`TESTE LIBRETRO (60Hz)` — vídeo RGB565, áudio S16LE, input P1/P2 e retorno limpo com `ESC` ou segurar `START` por 3s).
- Montagem de cartão SD/FAT (`EMMC` + FatFs) e varredura recursiva de diretórios.
- Leitura da Central Directory de arquivos `.zip`, tabela CRC-32 rápida e extração em streaming de entradas `STORE` (método 0) e `DEFLATE` (método 8, RFC 1951 freestanding).
- Fila de eventos de entrada (`CInputManager`) com barreiras de memória e mapeamento agnóstico de ações (`TInputAction`: teclado, HAT, botões padrão/genéricos e analógico com deadzone/histerese).
- UI gráfica em framebuffer (`CMenuManager`) com navegador paginado de arquivos `.zip` na tela `JOGOS`, visualização das entradas internas, verificação de integridade (descompressão + CRC-32 + tempo em ms) e tela `CONFIGURACOES` para áudio.
- Painel gráfico de diagnósticos (5 linhas recentes + barra inferior com resumo ZIP e status do áudio).
- Linkagem do core `libmame2003_plus_libretro.a` (via `circle-stdlib`/newlib) é o próximo passo.

## Estrutura

- `arcadeos/`: código-fonte do ArcadeOS.
  - `audio/`: gerenciador de áudio HDMI/PWM e teste sonoro (`audiomanager.*`).
  - `input/`: gerenciador de eventos (`inputmanager.*`) e mapeador de ações (`inputaction.h`).
  - `menu/`: UI gráfica, navegador de ROMs e configurações (`menumanager.*`).
  - `retro/`: ABI `libretro` (`libretro.h`), host `CRetroHost` (`retro_host.*`) e core de teste 60 Hz (`test_core.*`).
  - `video/`: paleta da UI (`ui_palette.h`) e blit RGB565 com aspect ratio (`video_blit.h`).
  - `inflate.*`: descompressor DEFLATE (RFC 1951) freestanding sem alocação dinâmica.
  - `zipreader.*`: leitor/validador de arquivos ZIP e extrator `STORE`/`DEFLATE`.
  - `config.txt`: configuração de boot para Raspberry Pi 3B ARM32 (até 1080p, `hdmi_drive=2`, `gpu_mem=128`).
- `patches/`: patch mínimo para compilar o `mame2003-plus-libretro` bare-metal ARM32 com `SLJIT` (`mame2003-plus-arcadeos.patch`).
- `circle/`: dependência Circle, incluída como submódulo Git.

## Hardware alvo

- Raspberry Pi 3 Model B (ARM32 / `arm_64bit=0`).
- Teclado USB e até 2 gamepads USB.
- Cartão SD formatado em FAT32.

## Compilação

### 1. Clonar com o submódulo Circle

```bash
git clone --recurse-submodules https://github.com/Infinito-139/ArcadeOS.git
cd ArcadeOS
```

Se já clonou sem submódulos:

```bash
git submodule update --init --recursive
```

### 2. Configurar e compilar o Circle (RPi 3B, ARM32)

Requer a toolchain `arm-none-eabi-gcc` e `make`:

```bash
cd circle
./configure -r 3 -p arm-none-eabi-
./makeall
make -C lib/sound
make -C addon/SDCard
make -C addon/fatfs
cd ..
```

### 3. Compilar o ArcadeOS

Build leve (sem core MAME embutido, inclui o core de teste 60 Hz):

```bash
cd arcadeos
make
```

Build completo com **`mame2003-plus`** (usando `circle-stdlib` + `mame2003-plus-libretro` ao lado do repositório em `scratch/`):

```bash
cd arcadeos
make clean && make MAME2003PLUS=1
```

O binário gerado é `arcadeos/kernel8-32.img`.

Para incluir o autoteste de extração ZIP (`SD:/roms/stored-test.zip`) no boot:

```bash
make clean && make SELFTEST=1
```

### 4. Preparar o cartão SD

Copie para a partição FAT32 de boot do Raspberry Pi 3B:
- Os arquivos de firmware do Raspberry Pi (`bootcode.bin`, `start.elf`, `fixup.dat` — disponíveis em `circle/boot/`).
- `arcadeos/kernel8-32.img`
- `arcadeos/config.txt`

## Licença

Este projeto faz link estático com o Circle e é distribuído sob a licença **GNU General Public License v3.0** — veja [LICENSE](LICENSE).
