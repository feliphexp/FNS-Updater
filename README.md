<div align="center">
  <img src="resources/gui_icon.png" alt="FNS Updater Logo" width="160" style="border-radius: 24px;" />

  # FNS Updater

  **Atualizador All-in-One para Nintendo Switch com visual Roxo (`Midnight Violet`), criado por FNS Oficial.**

  ![Nintendo Switch](https://img.shields.io/badge/Nintendo%20Switch-Homebrew-7C3AED?style=for-the-badge&logo=nintendoswitch&logoColor=white)
  ![License](https://img.shields.io/badge/License-GPL--3.0-9333EA?style=for-the-badge)
  ![Author](https://img.shields.io/badge/Criador-FNS%20Oficial-C084FC?style=for-the-badge)
  ![Version](https://img.shields.io/badge/Versão-v3.5.0-6D28D9?style=for-the-badge)

</div>

---

## Sobre o FNS Updater

O **FNS Updater** é um homebrew para **Nintendo Switch** (Atmosphère) desenvolvido por **FNS Oficial** (`feliphexp`), com interface em paleta **roxa moderna** (`Midnight Violet` / `Neon Amethyst`), dashboard unificado com telemetria do console e fluxo dedicado de **migração segura CNX ↔ Kefir** com verificação TLS/SHA-256, auditoria do par `fusee.bin` + `package3` (`PK31`/`FSS0`), transações retomáveis com journal A/B e recuperação offline pelo **Hekate**.

---

## Migração Segura CNX ↔ Kefir (Escopo e Segurança)

> **Escopo:** **FNS-Pack** (`feliphexp/FNS-Pack`), **CNX** (`CostelaCNX/CNX`) e **Kefir** (`rashevskyv/kefir`) estáveis, em consoles com **emuMMC existente** (por arquivos ou por partição). A migração atua **apenas nos arquivos gerenciados do microSD** — atualizações de HOS, Daybreak, AutoRCM, escrita de NAND e alterações de partição ficam fora desse fluxo.

### Garantias Implementadas

1. **Seleção Autenticada e TLS Estrito:**
   - Todos os pedidos de rede do fluxo de pacotes CFW usam `CURLOPT_SSL_VERIFYPEER=1L`, `CURLOPT_SSL_VERIFYHOST=2L`, bundle CA Mozilla NSS embutido no ROMFS (`romfs:/certs/cacert.pem`, origem e licença MPL-2.0 documentadas em [`resources/certs/README.txt`](resources/certs/README.txt)) e redirecionamentos HTTPS restritos passo-a-passo ao GitHub e seu CDN de releases.
   - Sem tentativa insegura em caso de certificado inválido, hostname incorreto ou CA indisponível.
   - Exige release estável (bloqueia `draft` e `prerelease`), asset exato (`CNX.<tag>.zip` ou `kefir<tag>.zip`), correspondência única (bloqueia ambiguidade) e campo `digest` `sha256:<64 hex>` validado na API antes de promover `download.part` → `package.zip`.
2. **Validação do Par `fusee.bin` + `package3` (`PK31`/`FSS0`):**
   - Lê a tabela `PK31`/`FSS0` de `atmosphere/package3` com checagem estrita de limites e compara o SHA-256 do componente `fusee` embutido com `bootloader/payloads/fusee.bin` (detecta inclusive `package3` antigo com tamanho idêntico de **8.388.608 bytes** e impede misturar a variante de **8 GB** do Kefir com a padrão).
   - Aplica política estrita de ZIP (normalização de caminho, rejeição de caminhos absolutos, `..`, symlinks, duplicatas, colisões case-insensitive em FAT32 e colisões com áreas protegidas).
3. **Preservação da emuMMC, Bootloader e Dados do Usuário:**
   - Preserva `emuMMC/` (incluindo `emuMMC/emummc.ini`, setor/caminho e `nintendo_path`), `Nintendo/`, `JKSV/`, saves, `switch/FNS-Updater/`, `config/fns-updater/`, `/_fns_backup_cfw/` (backup legado somente leitura), `payload.bin`, `boot.dat`, `boot.ini`, `bootloader/update.bin`, `bootloader/hekate_ipl.ini`, Hekate/Nyx, entradas Stock e o recuperador offline `bootloader/payloads/fns_recovery.bin`.
   - Módulos/KIPs incompatíveis entram em **quarentena com seus `boot2.flag` preservados** no backup verificado da transação (`sdmc:/config/fns-updater/tx/<tx_id>/backup/`).
   - Cria exclusivamente a entrada de teste em `bootloader/ini/fns_test_emummc.ini` (aplicada por último, sem autoboot):
     ```ini
     [FNS - Testar emuMMC]
     pkg3=atmosphere/package3
     emummcforce=1
     cal0blank=1
     ```
4. **Perfis Verificados de Referência:**
   - **`fns-pack-1.0.0-ams-1.12.3-pkg3`** / **`fns-pack-1.0.0-pkg3`** — `feliphexp/FNS-Pack` (`FNS-Pack-1.0.0-AMS-1.12.3.zip` / `FNS-Pack-1.0.0.zip`, AMS `1.12.3` com splash IA `"FNS Pack"`, Hekate PT-BR v6.5.5, CardsNX v2.2, 90DNS Tester, Exosphere + DNS.MITM, rota `pkg3=` + `emummcforce=1`).
   - **`cnx-23.5.0-3-pkg3`** — `CostelaCNX/CNX` tag `23.5.0-3` (`CNX.23.5.0-3.zip`, AMS `1.12.2`, HOS `<= 23.5.0`, rota `pkg3=` + `emummcforce=1`).
   - **`kefir-943-pkg3`** — `rashevskyv/kefir` tag `943` (`kefir943.zip` padrão 4 GB, AMS `1.12.3`, HOS `<= 23.6.0`, rota `pkg3=` + `emummcforce=1`; não promove `hekate_ipl_.ini` nem dispara scripts do TegraExplorer; em HOS `> 23.5.0` exige preparação separada do Hekate/`emummc.kipm` adaptado antes da migração).

---

## Fluxo de Recuperação pelo Hekate (Mesmo sem Atmosphère)

> **Estado do Gate de Segurança:** A **Preparação + Auditoria + Diagnóstico** já funcionam no FNS-Updater, mas a **Aplicação permanece bloqueada** até que o binário compilado do recuperador (`resources/fns_recovery.bin`, via `devkitARM`) seja gerado e a matriz de validação em console real (Erista V1 e Mariko/OLED/Lite, emuMMC por arquivos e por partição) seja concluída.

Quando habilitado após validação em hardware:

1. **Preparar no FNS-Updater:** selecione o perfil verificado em **Pacotes CFW**. O FNS baixa para `sdmc:/config/fns-updater/tx/<tx_id>/download.part`, valida tamanho + SHA-256 + ZIP + `PK31`/`fusee` e cria o plano (`plan.tsv` / `plan.json`), o backup verificado por SHA-256 e o journal dual (`journal_a.json` / `journal_b.json`). O cartão ativo permanece intacto e você pode cancelar nessa fase.
2. **Abrir o Recuperador no Hekate:** reinicie para o **Hekate**, acesse **Payloads** e selecione **`fns_recovery.bin`**.
   - O recuperador valida o journal A/B (sequência + checksum SHA-256), `plan.tsv`, a lista permitida do perfil e todos os SHA-256 do backup antes de tocar no microSD.
   - **Vol+**: aplicar a migração preparada (sincronizando com `f_sync()` a cada passo e gravando `bootloader/ini/fns_test_emummc.ini` por último).
   - **Vol-**: restaurar o pacote anterior de forma **idempotente** (repõe originais e `boot2.flag`, remove arquivos criados só pela migração, preserva alterações conflitantes do usuário em `tx/conflicts/` e revalida todos os SHA-256 antes de marcar `restaurado`).
   - **Power**: voltar ao menu do Hekate sem alterar nada.
3. **Iniciar em Teste pelo Hekate:** no Hekate, abra **More Configs → `[FNS - Testar emuMMC]`**.
4. **Se falhar ou interromper no meio (queda de energia / erro no Atmosphère):** volte ao **Hekate → Payloads → `fns_recovery.bin`** e pressione **Vol-** para restaurar o pacote anterior — o processo não depende do Homebrew Menu nem do Atmosphère.

### Como Conferir a emuMMC Antes de Confirmar a Troca

Antes de clicar em **Confirmar Troca** no FNS-Updater:
1. No Home Menu do Switch, abra **Configurações do Console → Console**.
2. Confira a linha **Versão atual do sistema** — ela **DEVE** terminar com a letra **`E`** (exemplo: `23.5.0|AMS 1.12.3|E`), confirmando que você está na **emuMMC** (e **não** `S` de sysMMC).
3. Verifique se seus jogos instalados, saves (JKSV/jogos) e álbum aparecem normalmente.
4. Abra o **FNS-Updater**, confira que o estado exibe **Pronto para testar** e confirme explicitamente a troca.
5. Somente após o estado passar para **Troca confirmada** (ou **Pacote anterior restaurado**) o FNS-Updater libera a opção manual de apagar o backup da transação em **Ferramentas**.

### Limites de Hardware e Reinício

- **Consoles com modchip (Mariko / OLED / Lite):** o reinício só alcança o Hekate se o modchip e `/payload.bin` estiverem intactos; o modelo consultado via `setsysGetProductModel` sozinho não confirma o funcionamento do modchip.
- **Switch Erista V1 sem modchip:** com o console ligado, o reinício usa `reboot_to_payload`; porém, após **desligamento completo**, pode continuar sendo necessário um **injetor RCM externo** (PC/celular/dongle).
- **Falha física do microSD:** nenhuma recuperação em software substitui outro meio físico caso o cartão apresente defeito de hardware.

---

## Demais Funcionalidades Preservadas

- **Painel Inicial (`Hero Card`)** com telemetria em tempo real (HOS, AMS/NAND, pacote, modelo, número de série, DNS.MITM, temperatura/bateria, IP, biblioteca e crash reports).
- **Homebrews FNS Oficial** (`FNS-TV`, `FNS-Doctor`, `FNS-Album`, `FNS-DVR`, `FNS-Deck`, `SwitchPresence-OVL`, `CardsNX`, `Nextendo`).
- **Status Nextendo**, **Trapaças (Cheats)**, **Saves (JKSV)**, **Firmwares (Daybreak)**, **Traduções & Mods**.
- **Ferramentas:** teste de saúde do cartão microSD (32 MB), gerenciador de sysmodules (`boot2.flag`), estado da migração/backups verificados e visualizador do log estruturado (`/config/fns-updater/last_update.log`).

---

## Como Compilar e Testar

### Requisitos
- [devkitPro](https://devkitpro.org/) com `devkitA64`, `libnx` e portlibs Switch (`switch-curl`, `switch-zlib`, `switch-mbedtls`, `switch-glfw`, `switch-glm`, `switch-mesa`, `switch-glad`).
- `devkitARM` para compilar de forma reproduzível o recuperador offline `app-rcm` → `resources/fns_recovery.bin` (+ `resources/fns_recovery.sha256`).

### Build do FNS-Updater (`.nro`) e Recuperador (`fns_recovery.bin`)
```bash
# Com devkitA64 (e devkitARM instalado para gerar resources/fns_recovery.bin)
make -j$(nproc)
```
No Windows com caminho contendo espaços:
```bat
subst Z: "C:\caminho\para\FNS-Updater"
C:\devkitPro\msys2\usr\bin\bash.exe -l "/z/build_fns.sh"
subst Z: /D
```

### Suíte de Testes Automatizados
```bash
# Testes end-to-end (TLS local openssl/curl, ZIPs reais CNX/Kefir, PK31/8GB/mesmo-tamanho, journal A/B, crash/double-restore, sintaxe C11 do recuperador)
python tests/run_verification_tests.py

# Suíte C++ contra os módulos de produção (em qualquer host com g++/clang++ + zlib + nlohmann/json)
g++ -std=c++20 -Iinclude -Ilib/borealis/library/include/borealis/extern/nlohmann \
    tests/test_migration_suite.cpp source/package3_verify.cpp source/safe_zip.cpp \
    source/boot_profiles.cpp source/migration_tx.cpp -lz -o test_migration_suite
./test_migration_suite
```

---

## Créditos e Licença

Este projeto é distribuído sob a licença **GPL-3.0** (veja [LICENSE](LICENSE)). O bundle CA incluído em `resources/certs/cacert.pem` deriva do Mozilla NSS sob licença **MPL-2.0** (veja [`resources/certs/README.txt`](resources/certs/README.txt)).

- **FNS Oficial (`feliphexp`)** — Criação do FNS Updater, design roxo, logo com I.A., catálogo Homebrews FNS e fluxo transacional de migração segura.
- **CostelaCNX & coldmvm** — [CNX](https://github.com/CostelaCNX/CNX) / [CNX-Updater](https://github.com/CostelaCNX/CNX-Updater).
- **HamletDuFromage** — [aio-switch-updater](https://github.com/HamletDuFromage/aio-switch-updater).
- **rashevskyv** — [Kefir](https://github.com/rashevskyv/kefir).
- **CTCaer** — [Hekate / BDK](https://github.com/CTCaer/hekate).
- **natinusala** — Biblioteca de interface [Borealis](https://github.com/natinusala/borealis).
