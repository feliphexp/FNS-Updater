#pragma once
/*
FNS UPDATER - CONFIGURACAO PRINCIPAL
Criador: FNS Oficial (github.com/feliphexp)
Baseado em CNX-Updater (CostelaCNX) & aio-switch-updater (HamletDuFromage)
*/
constexpr const char BRAND_ARTICLE[] = "o";
constexpr const char BRAND_FULL_NAME[] = "FNS Oficial";
constexpr const char BRAND_FACEBOOK_GROUP[] = "github.com/feliphexp";
constexpr const char APP_FULL_NAME[] = "FNS Updater";
constexpr const char APP_SHORT_NAME[] = "FNS Updater";
constexpr const char BASE_FOLDER_NAME[] = "fns";
constexpr const char GITHUB_USER[] = "feliphexp";
constexpr const bool SHOW_GNX = false;

/*
FONTES DE PACOTES CFW (FNS-PACK, KEFIR & CNX) E HOMEBREWS FNS
*/
constexpr const char FNS_PACK_RELEASES_URL[] = "https://api.github.com/repos/feliphexp/FNS-Pack/releases?per_page=5";
constexpr const char FNS_PACK_MANIFEST_PATH[] = "/config/fns-pack/manifest.json";
constexpr const char KEFIR_RELEASES_URL[] = "https://api.github.com/repos/rashevskyv/kefir/releases?per_page=5";
constexpr const char OQB_RELEASES_URL[] = "https://api.github.com/repos/ohquebacan/OQB-HATS-PACK/releases?per_page=8";
constexpr const char HATS_RELEASES_URL[] = "https://api.github.com/repos/sthetix/HATS/releases?per_page=5";
constexpr const char CNX_RELEASES_URL[] = "https://api.github.com/repos/CostelaCNX/CNX/releases?per_page=5";
constexpr const char FNS_REPO_LATEST_URL[] = "https://api.github.com/repos/feliphexp/{}/releases/latest";
constexpr const char FNS_USER_REPOS_URL[] = "https://api.github.com/users/feliphexp/repos?per_page=100";
constexpr const char SWITCH_DIR_PATH[] = "/switch/";
constexpr const char HOMEBREW_ZIP_PATH[] = "/config/{}-updater/homebrew.zip";

/*
FONTES DE TRAPACAS (CHEATS) E SAVES (JKSV)
*/
constexpr const char CHEATS_DB_COMPLETE_URL[] = "https://github.com/HamletDuFromage/switch-cheats-db/releases/latest/download/contents_complete.zip";
constexpr const char CHEATS_DB_STANDARD_URL[] = "https://github.com/HamletDuFromage/switch-cheats-db/releases/latest/download/contents.zip";
constexpr const char CHEATS_DB_GFX_URL[] = "https://github.com/HamletDuFromage/switch-cheats-db/releases/latest/download/contents_60fps-res-gfx.zip";
constexpr const char CHEATS_DB_VERSION_URL[] = "https://github.com/HamletDuFromage/switch-cheats-db/releases/latest/download/VERSION";
constexpr const char CHEATS_ZIP_PATH[] = "/config/{}-updater/cheats.zip";
constexpr const char SAVES_CATALOG_URL[] = "https://raw.githubusercontent.com/ohquebacan/OQB-HATS-PACK/main/partidas.json";
constexpr const char JKSV_DIR_PATH[] = "/JKSV/";

/*
CARDSNX (ad3333m/CardsNX) - MENU HOME CUSTOMIZADO
*/
constexpr const char CARDSNX_FULL_ZIP_URL[] = "https://github.com/ad3333m/CardsNX/releases/latest/download/CardsNX-full.zip";
constexpr const char CARDSNX_NRO_URL[] = "https://github.com/ad3333m/CardsNX/releases/latest/download/CardsNX.nro";
constexpr const char CARDSNX_TOGGLE_URL[] = "https://github.com/ad3333m/CardsNX/releases/latest/download/NXToggle.nro";

/*
NEXTENDO NETWORK (Prelude-Nextendo)
*/
constexpr const char NEXTENDO_RELEASES_API[] = "https://git.nextendo.network/api/v1/repos/NextendoNetwork/Prelude-Nextendo/releases?limit=1";
constexpr const char NEXTENDO_FALLBACK_URL[] = "https://git.nextendo.network/NextendoNetwork/Prelude-Nextendo/releases/download/v5.0.2/nextendo.nro";
constexpr const char NEXTENDO_STATUS_API[] = "https://nextendo.network/api/online-counts";

/*
DO NOT CHANGE THESE CONSTANTS UNLESS YOU KNOW WHAT YOU'RE DOING
*/

constexpr const bool DEBUG = false;

constexpr const char CFW_ROOT_PATH[] = "/apgtmppackfolder";
constexpr const char ROOT_PATH[] = "/";
constexpr const char DOWNLOAD_PATH[] = "/config/{}-updater/";
constexpr const char CONFIG_PATH[] = "/config/{}-updater/";

constexpr const char RCM_PAYLOAD_PATH[] = "romfs:/app_rcm.bin";
constexpr const char FNS_RECOVERY_ROMFS_PATH[] = "romfs:/fns_recovery.bin";
constexpr const char FNS_RECOVERY_SD_PATH[] = "/bootloader/payloads/fns_recovery.bin";
constexpr const char FNS_CA_BUNDLE_PATH[] = "romfs:/certs/cacert.pem";
constexpr const char FNS_TX_ROOT_DIR[] = "/config/fns-updater/tx";
constexpr const char FNS_ACTIVE_TX_FILE[] = "/config/fns-updater/tx/active_tx.txt";
constexpr const char FNS_LAST_UPDATE_LOG[] = "/config/fns-updater/last_update.log";
constexpr const char FNS_LEGACY_BACKUP_DIR[] = "/_fns_backup_cfw";
constexpr const char FNS_TEST_BOOT_INI_REL[] = "bootloader/ini/fns_test_emummc.ini";
constexpr const char FNS_TEST_BOOT_SECTION[] = "FNS - Testar emuMMC";
// Permanece false ate validacao real em console (Erista V1 + Mariko/OLED/Lite + emuMMC arquivo/particao)
// e compilacao/verificacao do recuperador offline fns_recovery.bin em devkitARM.
constexpr const bool FNS_MIGRATION_HARDWARE_VALIDATED = false;
constexpr const char MARIKO_PAYLOAD_PATH[] = "/payload.bin";
constexpr const char MARIKO_PAYLOAD_PATH_TEMP[] = "/payload.bin.apg";

constexpr const char APP_URL[] = "https://github.com/{}/FNS-Updater/releases/latest/download/FNS-Updater.zip";
constexpr const char APP_INFO[] = "https://api.github.com/repos/{}/FNS-Updater/releases/latest";
constexpr const char APP_FILENAME[] = "/config/{}-updater/app.zip";

constexpr const char NXLINKS_URL[] = "https://raw.githubusercontent.com/gamemoddesignbr/nx-links/master/nx-links-v204.json";

constexpr const char FIRMWARE_FILENAME[] = "/config/{}-updater/firmware.zip";
constexpr const char FIRMWARE_PATH[] = "/firmware/";

constexpr const char AMS_FILENAME[] = "/config/{}-updater/ams.zip";

constexpr const char FILES_IGNORE[] = "/config/{}-updater/preserve.txt";
constexpr const char INTERNET_JSON[] = "/config/{}-updater/internet.json";

constexpr const char AMS_CONTENTS[] = "/atmosphere/contents/";
constexpr const char REINX_CONTENTS[] = "/ReiNX/contents/";
constexpr const char SXOS_TITLES[] = "/sxos/titles/";
constexpr const char AMS_PATH[] = "/atmosphere/";
constexpr const char SXOS_PATH[] = "/sxos/";
constexpr const char REINX_PATH[] = "/ReiNX/";
constexpr const char CONTENTS_PATH[] = "contents/";
constexpr const char TITLES_PATH[] = "titles/";

constexpr const char UPDATE_BIN_PATH[] = "/bootloader/update.bin";
constexpr const char REBOOT_PAYLOAD_PATH[] = "/atmosphere/reboot_payload.bin";

constexpr const char AMS_ZIP_PATH[] = "/config/{}-updater/ams.zip";
constexpr const char APP_ZIP_PATH[] = "/config/{}-updater/app.zip";
constexpr const char FW_ZIP_PATH[] = "/config/{}-updater/firmware.zip";
constexpr const char TRANSLATIONS_ZIP_PATH[] = "/config/{}-updater/translations.zip";
constexpr const char MODIFICATIONS_ZIP_PATH[] = "/config/{}-updater/modifications.zip";
constexpr const char AMS_DIRECTORY_PATH[] = "/config/{}-updater/atmosphere/";
constexpr const char SEPT_DIRECTORY_PATH[] = "/config/{}-updater/sept/";
constexpr const char FW_DIRECTORY_PATH[] = "/firmware/";

constexpr const char COPY_FILES_TXT[] = "/config/{}-updater/copy_files.txt";
constexpr const char LANGUAGE_JSON[] = "/config/{}-updater/language.json";

constexpr const char ROMFS_FORWARDER[] = "romfs:/app-forwarder.nro";
constexpr const char FORWARDER_PATH[] = "/config/{}-updater/app-forwarder.nro";
constexpr const char FORWARDER_CONF[] = "/config/{}-updater/forwarder.conf";

constexpr const char DAYBREAK_PATH[] = "/switch/daybreak.nro";

constexpr const char HIDDEN_APG_FILE[] = "/config/{}-updater/.{}-updater";

constexpr const char APG_STAR_FILE[] = "/switch/{}-updater/.{}-updater.nro.star";

constexpr const char LOG_FILE[] = "/config/{}-updater/log.txt";

constexpr const char PACK_FILE[] = "/bootloader/hekate_ipl.ini";

constexpr const char AMS_EMUNAND_FILE[] = "/emuMMC/emummc.ini";

constexpr const char MOTD_KEY[] = "{}-MOTD";

constexpr const int LISTITEM_HEIGHT = 58;

constexpr const int MAX_FETCH_LINKS = 15;

constexpr const char CLEAN_INSTALL_FLAG[] = "/cleaninstall.flag";

enum class contentType
{
    fw,
    app,
    ams_cfw,
    translations,
    modifications,
    homebrew
};

constexpr std::string_view contentTypeNames[6]{"firmwares", "app", "cfws", "translations", "modifications", "homebrew"};
constexpr std::string_view contentTypeFullNames[6]{"o firmware", "o homebrew", "o pacote CFW", "a tradução", "a modificação", "o homebrew FNS"};

enum class DialogType
{
    updating,
    warning,
    error,
    beta
};

constexpr std::string_view ROMFSIconFile[4]{"romfs:/updating.png", "romfs:/warning.png", "romfs:/error.png", "romfs:/beta.png"};

enum class CFW
{
    rnx,
    sxos,
    ams,
};
