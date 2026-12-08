<div align="center">
  <img src="resources/gui_icon.png" alt="FNS Updater Logo" width="160" style="border-radius: 24px;" />

  # FNS Updater

  **Atualizador All-in-One para Nintendo Switch com visual Roxo (`Midnight Violet`), criado por FNS Oficial.**

  ![Nintendo Switch](https://img.shields.io/badge/Nintendo%20Switch-Homebrew-7C3AED?style=for-the-badge&logo=nintendoswitch&logoColor=white)
  ![License](https://img.shields.io/badge/License-GPL--3.0-9333EA?style=for-the-badge)
  ![Author](https://img.shields.io/badge/Criador-FNS%20Oficial-C084FC?style=for-the-badge)
  ![Version](https://img.shields.io/badge/Versão-v2.1.0-6D28D9?style=for-the-badge)

</div>

---

## Sobre o FNS Updater

O **FNS Updater** é um homebrew para **Nintendo Switch** (Atmosphère) desenvolvido por **FNS Oficial** (`feliphexp`), com interface redesenhada do zero em paleta **roxa moderna** (`Midnight Violet` / `Neon Amethyst`), fundo em gradiente, logo exclusiva feita com I.A. e painel inicial com informações do console em tempo real.

Ele reúne em um só lugar a atualização direta dos pacotes **Kefir** e **Oh! Qué Bacán**, além de uma aba dedicada para baixar e atualizar todos os **Homebrews criados por FNS Oficial**, firmwares oficiais, traduções e modificações.

---

## Funcionalidades

- **Painel Inicial (`Hero Card`)**
  - Exibe logo feita com I.A. e status do console em tempo real: **Firmware**, **Atmosphère / NAND**, **Revisão (Erista V1 ou Mariko / OLED / Lite)** e **espaço livre no microSD**.
- **Pacotes CFW — Kefir & Oh! Qué Bacán**
  - **Kefir (`rashevskyv/kefir`)**: lista as versões mais recentes diretamente das releases oficiais do GitHub, com tamanho em MB e changelog completo.
  - **Oh! Qué Bacán (`ohquebacan/OQB-HATS-PACK`)**: lista os pacotes oficiais (HATS Pack padrão, Overclock, Nexus Bacán) com notas de versão.
  - Suporte a verificação de `payload.bin` em consoles Mariko/OLED/Lite, instalação limpa opcional e reinício para payload.
- **Homebrews FNS Oficial (Aba Exclusiva)**
  - Download e instalação em 1 clique diretamente das releases do GitHub (`github.com/feliphexp`), com detecção automática de quais já estão instalados (`★ Instalado`):
    - **FNS-TV** — IPTV para Nintendo Switch
    - **FNS-Doctor** — Diagnóstico inteligente de crashes Atmosphère + overlay Tesla
    - **FNS-Album** — Servidor Web Local e Galeria Wi-Fi do Álbum
    - **FNS-DVR** — Cliente ONVIF, RTSP, PTZ analógico e DVR Intelbras
    - **FNS-Deck** — Controle Macro Deck em PT-BR
- **Trapaças (Cheats) — Instalação Inteligente**
  - Integrado ao banco oficial **`HamletDuFromage/switch-cheats-db`** (Cheats padrão EdiZon/Breeze + patches de **60 FPS, Resolução e Gráficos**).
  - Filtra e extrai automaticamente **apenas para os jogos instalados no seu Switch** (`/atmosphere/contents/<TID>/cheats/`), além de oferecer opção para remover todas as trapaças com 1 clique.
- **Saves (JKSV) — +200 Saves Completos**
  - Integrado ao catálogo comunitário **`ohquebacan/Partidas`** (saves 100% e DLCs do GBAtemp).
  - Detecta automaticamente seus jogos instalados (destacando-os no topo com `★`), inclui **busca por nome com teclado do Switch** e salva os arquivos `.zip` direto em `/JKSV/<Jogo>/` prontos para restaurar no **JKSV**.
- **Firmwares**
  - Download direto de firmwares para `/firmware/` com atalho integrado para instalar via **Daybreak** e alerta automático de temas customizados.
- **Traduções & Modificações (Mods)**
  - Instalação e remoção rápida de traduções PT-BR e modificações para jogos.
- **Ferramentas**
  - Configurações de internet, navegador web integrado, limpeza de arquivos temporários e histórico de alterações.

---

## Instalação no Nintendo Switch

1. Baixe o arquivo **`FNS-Updater.nro`** na aba [Releases](https://github.com/feliphexp/FNS-Updater/releases).
2. Copie o arquivo para o seu cartão microSD em:
   ```text
   sdmc:/switch/FNS-Updater/FNS-Updater.nro
   ```
3. Abra o **Homebrew Menu** (recomendado segurar **`R`** ao abrir um jogo para rodar em modo completo) e inicie o **FNS Updater**.

> **Recomendação:** Para evitar corrompimento de dados no Nintendo Switch, utilize sempre o cartão microSD formatado em **FAT32** (evite exFAT).

---

## Como Compilar

### Requisitos
- [devkitPro](https://devkitpro.org/) com `devkitA64`, `libnx` e portlibs Switch (`switch-curl`, `switch-zlib`, `switch-mbedtls`, `switch-glfw`, `switch-glm`, `switch-mesa`, `switch-glad`).
- Opcional: `devkitARM` para compilar o payload auxiliar `app-rcm`.

### No Windows
Execute o script incluído no repositório:
```bat
build.bat
```

### No Linux / MSYS2
```bash
git clone --recursive https://github.com/feliphexp/FNS-Updater.git
cd FNS-Updater
make -j$(nproc)
```

---

## Créditos e Licença

Este projeto é distribuído sob a licença **GPL-3.0** (veja o arquivo [LICENSE](LICENSE)).

- **FNS Oficial (`feliphexp`)** — Criação do FNS Updater, design roxo, logo com I.A. e catálogo Homebrews FNS.
- **CostelaCNX & coldmvm** — [CNX-Updater](https://github.com/CostelaCNX/CNX-Updater) (código base open-source gentilmente autorizado).
- **HamletDuFromage** — [aio-switch-updater](https://github.com/HamletDuFromage/aio-switch-updater) (aplicação base original).
- **rashevskyv** — [Kefir](https://github.com/rashevskyv/kefir).
- **Oh! Qué Bacán** — [OQB-HATS-PACK](https://github.com/ohquebacan/OQB-HATS-PACK).
- **natinusala** — Biblioteca de interface [Borealis](https://github.com/natinusala/borealis).
- **Team Neptune** — Payload RCM de atualização.
