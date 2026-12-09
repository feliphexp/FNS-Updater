#include "fns_theme.hpp"
#include "version.hpp"

#include "constants.hpp"

FnsPurpleTheme::FnsPurpleTheme()
{
    // Fundo principal: Roxo Meia-Noite profundo (#0F071E)
    this->backgroundColor[0] = 15.0f / 255.0f;
    this->backgroundColor[1] = 7.0f / 255.0f;
    this->backgroundColor[2] = 30.0f / 255.0f;
    this->backgroundColorRGB = nvgRGB(15, 7, 30);

    // Tipografia de alto contraste em tons lavanda/branco
    this->textColor        = nvgRGB(245, 243, 255);
    this->descriptionColor = nvgRGB(180, 158, 224);

    this->notificationTextColor = nvgRGB(255, 255, 255);
    this->backdropColor         = nvgRGBA(10, 4, 22, 200);

    // Separadores em roxo ametista
    this->separatorColor = nvgRGB(139, 92, 246);

    // Sidebar escura elegante com destaque violeta neon
    this->sidebarColor          = nvgRGB(22, 11, 44);
    this->activeTabColor        = nvgRGB(192, 132, 252);
    this->sidebarSeparatorColor = nvgRGB(59, 30, 110);

    // Highlight pulsante: Roxo Eletrico -> Magenta Lavanda
    this->highlightBackgroundColor = nvgRGB(38, 19, 74);
    this->highlightColor1          = nvgRGB(147, 51, 234);
    this->highlightColor2          = nvgRGB(232, 121, 249);

    // Listas e valores
    this->listItemSeparatorColor  = nvgRGB(55, 31, 98);
    this->listItemValueColor      = nvgRGB(216, 180, 254);
    this->listItemFaintValueColor = nvgRGB(124, 102, 166);

    this->tableEvenBackgroundColor = nvgRGB(30, 16, 58);
    this->tableBodyTextColor       = nvgRGB(196, 181, 253);

    this->dropdownBackgroundColor = nvgRGBA(12, 5, 26, 210);

    this->nextStageBulletColor = nvgRGB(168, 85, 247);

    this->spinnerBarColor = nvgRGBA(192, 132, 252, 160);

    this->scrollBarColor       = nvgRGB(168, 85, 247);
    this->scrollBarAlphaNormal = 0.25f;
    this->scrollBarAlphaFull   = 0.70f;

    this->clickAnimationAlpha = 0.35f;

    // Barrinha de secao (Header) em violeta vibrante
    this->headerRectangleColor = nvgRGB(168, 85, 247);

    // Botoes modernos em roxo royal
    this->buttonPrimaryEnabledBackgroundColor  = nvgRGB(124, 58, 237);
    this->buttonPrimaryDisabledBackgroundColor = nvgRGB(58, 41, 88);
    this->buttonPrimaryEnabledTextColor        = nvgRGB(255, 255, 255);
    this->buttonPrimaryDisabledTextColor       = nvgRGB(130, 114, 160);
    this->buttonBorderedBorderColor            = nvgRGB(192, 132, 252);
    this->buttonBorderedTextColor              = nvgRGB(233, 213, 255);
    this->buttonRegularBackgroundColor         = nvgRGB(42, 22, 82);
    this->buttonRegularTextColor               = nvgRGB(245, 243, 255);
    this->buttonRegularBorderColor             = nvgRGB(91, 51, 158);

    // Dialogos em roxo profundo
    this->dialogColor                = nvgRGB(28, 14, 56);
    this->dialogBackdrop             = nvgRGBA(8, 3, 18, 160);
    this->dialogButtonColor          = nvgRGB(216, 180, 254);
    this->dialogButtonSeparatorColor = nvgRGB(68, 38, 124);
}

FnsStyle::FnsStyle() : brls::HorizonStyle()
{
    this->AppletFrame.headerHeightRegular = 84;
    this->AppletFrame.imageLeftPadding    = 44;
    this->AppletFrame.imageTopPadding     = 14;
    this->AppletFrame.imageSize           = 54;
    this->AppletFrame.titleSize           = 28;
    this->AppletFrame.titleStart          = 114;
    this->AppletFrame.footerHeight        = 68;
    this->AppletFrame.footerTextSize      = 20;

    this->Highlight.strokeWidth  = 4;
    this->Highlight.cornerRadius = 10.0f;

    // 11 abas x 44px + 10px separador + 16px margens = 510px (cabe 100% nos 568px uteis sem encostar no rodape!)
    this->Sidebar.width                  = 330;
    this->Sidebar.marginLeft             = 36;
    this->Sidebar.marginRight            = 20;
    this->Sidebar.marginTop              = 8;
    this->Sidebar.marginBottom           = 8;
    this->Sidebar.Item.height            = 44;
    this->Sidebar.Item.textSize          = 18;
    this->Sidebar.Item.padding           = 5;
    this->Sidebar.Item.activeMarkerWidth = 6;
    this->Sidebar.Separator.height       = 10;

    this->List.marginLeftRight = 44;
    this->List.marginTopBottom = 22;
    this->List.spacing         = 12;
    this->List.Item.height     = 58;
    this->List.Item.valueSize  = 18;

    this->Button.cornerRadius = 10.0f;
    this->Dialog.cornerRadius = 14.0f;

    this->Header.height         = 40;
    this->Header.rectangleWidth = 6;
    this->Header.fontSize       = 19;
}

void FnsPurpleBackground::draw(NVGcontext* vg, int x, int y, unsigned width, unsigned height, brls::Style* style, brls::FrameContext* ctx)
{
    // Gradiente diagonal roxo meia-noite
    NVGpaint bgGrad = nvgLinearGradient(
        vg,
        0, 0,
        static_cast<float>(width), static_cast<float>(height),
        nvgRGB(14, 6, 28),
        nvgRGB(28, 12, 56));
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, static_cast<float>(width), static_cast<float>(height));
    nvgFillPaint(vg, bgGrad);
    nvgFill(vg);

    // Glow radial violeta sutil no canto superior direito
    NVGpaint topGlow = nvgRadialGradient(
        vg,
        static_cast<float>(width) * 0.85f, static_cast<float>(height) * 0.10f,
        40.0f, 460.0f,
        nvgRGBA(147, 51, 234, 48),
        nvgRGBA(147, 51, 234, 0));
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, static_cast<float>(width), static_cast<float>(height));
    nvgFillPaint(vg, topGlow);
    nvgFill(vg);

    // Glow radial magenta suave no canto inferior esquerdo
    NVGpaint bottomGlow = nvgRadialGradient(
        vg,
        static_cast<float>(width) * 0.15f, static_cast<float>(height) * 0.90f,
        30.0f, 380.0f,
        nvgRGBA(192, 132, 252, 32),
        nvgRGBA(192, 132, 252, 0));
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, static_cast<float>(width), static_cast<float>(height));
    nvgFillPaint(vg, bottomGlow);
    nvgFill(vg);
}

FnsHeroCard::FnsHeroCard(
    const std::string& fwVersion,
    const std::string& cfwInfo,
    const std::string& hardwareRev,
    const std::string& sdFreeText)
    : fwVersion(fwVersion)
    , cfwInfo(cfwInfo)
    , hardwareRev(hardwareRev)
    , sdFreeText(sdFreeText)
{
    this->setHeight(210);
}

FnsHeroCard::~FnsHeroCard()
{
}

void FnsHeroCard::layout(NVGcontext* vg, brls::Style* style, brls::FontStash* stash)
{
    if (this->iconImage == 0 && vg != nullptr) {
        this->iconImage = nvgCreateImage(vg, "romfs:/gui_icon.png", 0);
    }
    this->height = 210;
}

void FnsHeroCard::draw(NVGcontext* vg, int x, int y, unsigned width, unsigned height, brls::Style* style, brls::FrameContext* ctx)
{
    if (this->iconImage == 0) {
        this->iconImage = nvgCreateImage(vg, "romfs:/gui_icon.png", 0);
    }

    float fx = static_cast<float>(x);
    float fy = static_cast<float>(y);
    float fw = static_cast<float>(width);
    float fh = static_cast<float>(height);
    float radius = 16.0f;

    // Card principal com gradiente roxo
    NVGpaint cardGrad = nvgLinearGradient(
        vg, fx, fy, fx + fw, fy + fh,
        nvgRGBA(46, 18, 92, 235),
        nvgRGBA(25, 11, 52, 240));
    nvgBeginPath(vg);
    nvgRoundedRect(vg, fx, fy, fw, fh, radius);
    nvgFillPaint(vg, cardGrad);
    nvgFill(vg);

    // Borda luminosa violeta
    nvgBeginPath(vg);
    nvgRoundedRect(vg, fx + 1.0f, fy + 1.0f, fw - 2.0f, fh - 2.0f, radius);
    nvgStrokeWidth(vg, 2.0f);
    nvgStrokeColor(vg, nvgRGBA(168, 85, 247, 170));
    nvgStroke(vg);

    // Logo IA arredondada a esquerda
    float iconSize = 116.0f;
    float iconX = fx + 28.0f;
    float iconY = fy + 24.0f;
    if (this->iconImage != 0) {
        NVGpaint imgPaint = nvgImagePattern(vg, iconX, iconY, iconSize, iconSize, 0.0f, this->iconImage, 1.0f);
        nvgBeginPath(vg);
        nvgRoundedRect(vg, iconX, iconY, iconSize, iconSize, 20.0f);
        nvgFillPaint(vg, imgPaint);
        nvgFill(vg);

        nvgBeginPath(vg);
        nvgRoundedRect(vg, iconX, iconY, iconSize, iconSize, 20.0f);
        nvgStrokeWidth(vg, 2.5f);
        nvgStrokeColor(vg, nvgRGBA(216, 180, 254, 200));
        nvgStroke(vg);
    }

    // Textos principais
    float textX = iconX + iconSize + 26.0f;
    nvgFontFaceId(vg, ctx->fontStash->regular);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);

    nvgFontSize(vg, 34.0f);
    nvgFillColor(vg, nvgRGB(255, 255, 255));
    nvgText(vg, textX, fy + 26.0f, APP_FULL_NAME, nullptr);

    nvgFontSize(vg, 18.0f);
    nvgFillColor(vg, nvgRGB(216, 180, 254));
    std::string subtitle = std::string("Criado por ") + BRAND_FULL_NAME + "  •  v" + FNS_APP_VERSION;
    nvgText(vg, textX, fy + 68.0f, subtitle.c_str(), nullptr);

    nvgFontSize(vg, 16.0f);
    nvgFillColor(vg, nvgRGB(185, 164, 228));
    nvgText(vg, textX, fy + 98.0f, "Kefir  •  Oh! Qué Bacán  •  Homebrews FNS  •  Firmwares", nullptr);

    // Linha de badges/chips de status na base do card
    const std::string pills[4] = {
        "FW: " + this->fwVersion,
        "CFW: " + this->cfwInfo,
        this->hardwareRev,
        "SD: " + this->sdFreeText
    };

    float pillY = fy + fh - 48.0f;
    float pillH = 30.0f;
    float pillX = fx + 28.0f;
    nvgFontSize(vg, 15.0f);

    for (int i = 0; i < 4; i++) {
        float bounds[4];
        nvgTextBounds(vg, 0, 0, pills[i].c_str(), nullptr, bounds);
        float pillW = (bounds[2] - bounds[0]) + 24.0f;
        if (pillX + pillW > fx + fw - 20.0f) break;

        nvgBeginPath(vg);
        nvgRoundedRect(vg, pillX, pillY, pillW, pillH, 8.0f);
        nvgFillColor(vg, nvgRGBA(124, 58, 237, 85));
        nvgFill(vg);

        nvgBeginPath(vg);
        nvgRoundedRect(vg, pillX, pillY, pillW, pillH, 8.0f);
        nvgStrokeWidth(vg, 1.0f);
        nvgStrokeColor(vg, nvgRGBA(192, 132, 252, 120));
        nvgStroke(vg);

        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, nvgRGB(243, 232, 255));
        nvgText(vg, pillX + pillW * 0.5f, pillY + pillH * 0.5f, pills[i].c_str(), nullptr);

        pillX += pillW + 12.0f;
    }
}

FnsUnifiedDashboard::FnsUnifiedDashboard(const UnifiedDashboardData& data)
    : data(data)
{
    this->setHeight(500);
}

void FnsUnifiedDashboard::layout(NVGcontext* vg, brls::Style* style, brls::FontStash* stash)
{
    if (this->iconImage == 0 && vg != nullptr) {
        this->iconImage = nvgCreateImage(vg, "romfs:/gui_icon.png", 0);
    }
    this->height = 500;
}

void FnsUnifiedDashboard::draw(NVGcontext* vg, int x, int y, unsigned width, unsigned height, brls::Style* style, brls::FrameContext* ctx)
{
    if (this->iconImage == 0) {
        this->iconImage = nvgCreateImage(vg, "romfs:/gui_icon.png", 0);
    }

    float fx = static_cast<float>(x);
    float fy = static_cast<float>(y);
    float fw = static_cast<float>(width);
    float fh = static_cast<float>(height);
    float outerR = 18.0f;

    // 1. Container principal unificado com gradiente roxo profundo
    NVGpaint panelGrad = nvgLinearGradient(
        vg, fx, fy, fx + fw, fy + fh,
        nvgRGBA(38, 15, 78, 238),
        nvgRGBA(18, 8, 38, 245));
    nvgBeginPath(vg);
    nvgRoundedRect(vg, fx, fy, fw, fh, outerR);
    nvgFillPaint(vg, panelGrad);
    nvgFill(vg);

    // Borda externa luminosa violeta
    nvgBeginPath(vg);
    nvgRoundedRect(vg, fx + 1.0f, fy + 1.0f, fw - 2.0f, fh - 2.0f, outerR);
    nvgStrokeWidth(vg, 2.0f);
    nvgStrokeColor(vg, nvgRGBA(168, 85, 247, 165));
    nvgStroke(vg);

    // 2. Cabecalho integrado (Logo IA + FNS Updater + Badge FNS Oficial)
    float pad = 20.0f;
    float iconSize = 76.0f;
    float iconX = fx + pad;
    float iconY = fy + 16.0f;

    if (this->iconImage != 0) {
        NVGpaint imgPaint = nvgImagePattern(vg, iconX, iconY, iconSize, iconSize, 0.0f, this->iconImage, 1.0f);
        nvgBeginPath(vg);
        nvgRoundedRect(vg, iconX, iconY, iconSize, iconSize, 16.0f);
        nvgFillPaint(vg, imgPaint);
        nvgFill(vg);

        nvgBeginPath(vg);
        nvgRoundedRect(vg, iconX, iconY, iconSize, iconSize, 16.0f);
        nvgStrokeWidth(vg, 2.0f);
        nvgStrokeColor(vg, nvgRGBA(216, 180, 254, 210));
        nvgStroke(vg);
    }

    float titleX = iconX + iconSize + 18.0f;
    nvgFontFaceId(vg, ctx->fontStash->regular);
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);

    nvgFontSize(vg, 30.0f);
    nvgFillColor(vg, nvgRGB(255, 255, 255));
    nvgText(vg, titleX, fy + 16.0f, APP_FULL_NAME, nullptr);

    // Badge "CRIADOR: FNS OFICIAL" + versao no canto superior direito
    std::string creatorBadge = "CRIADOR: FNS OFICIAL";
    nvgFontSize(vg, 13.0f);
    float bBounds[4];
    nvgTextBounds(vg, 0, 0, creatorBadge.c_str(), nullptr, bBounds);
    float badgeW = (bBounds[2] - bBounds[0]) + 22.0f;
    float badgeH = 26.0f;
    float badgeX = fx + fw - pad - badgeW;
    float badgeY = fy + 18.0f;

    NVGpaint badgeGrad = nvgLinearGradient(
        vg, badgeX, badgeY, badgeX + badgeW, badgeY,
        nvgRGB(124, 58, 237),
        nvgRGB(192, 38, 211));
    nvgBeginPath(vg);
    nvgRoundedRect(vg, badgeX, badgeY, badgeW, badgeH, 13.0f);
    nvgFillPaint(vg, badgeGrad);
    nvgFill(vg);

    nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
    nvgFillColor(vg, nvgRGB(255, 255, 255));
    nvgText(vg, badgeX + badgeW * 0.5f, badgeY + badgeH * 0.5f, creatorBadge.c_str(), nullptr);

    // Pill de versao logo abaixo do badge do criador
    std::string verText = std::string("v") + FNS_APP_VERSION + " • github.com/feliphexp";
    nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_TOP);
    nvgFontSize(vg, 13.0f);
    nvgFillColor(vg, nvgRGB(216, 180, 254));
    nvgText(vg, fx + fw - pad, fy + 50.0f, verText.c_str(), nullptr);

    // Subtitulo abaixo do titulo
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
    nvgFontSize(vg, 15.0f);
    nvgFillColor(vg, nvgRGB(216, 180, 254));
    nvgText(vg, titleX, fy + 52.0f, "Desenvolvido por FNS Oficial", nullptr);

    nvgFontSize(vg, 13.0f);
    nvgFillColor(vg, nvgRGB(175, 154, 218));
    nvgText(vg, titleX, fy + 74.0f, "Kefir • Oh! Qué Bacán • Homebrews FNS • Trapaças • Saves • Diagnóstico SD", nullptr);

    // Linha divisoria luminosa em gradiente
    float divY = fy + 106.0f;
    NVGpaint divGrad = nvgLinearGradient(
        vg, fx + pad, divY, fx + fw - pad, divY,
        nvgRGBA(147, 51, 234, 40),
        nvgRGBA(232, 121, 249, 180));
    nvgBeginPath(vg);
    nvgRect(vg, fx + pad, divY, fw - pad * 2.0f, 1.5f);
    nvgFillPaint(vg, divGrad);
    nvgFill(vg);

    // 3. Grade compacta 3x3 (9 cards de dados completos do Switch)
    const int cols = 3;
    const float gapX = 10.0f;
    const float gapY = 10.0f;
    const float gridTop = divY + 14.0f;
    const float cardW = (fw - pad * 2.0f - gapX * (cols - 1)) / static_cast<float>(cols);
    const float cardH = 76.0f;

    for (size_t i = 0; i < this->data.metrics.size() && i < 9; i++) {
        int col = static_cast<int>(i % cols);
        int row = static_cast<int>(i / cols);

        float cx = fx + pad + col * (cardW + gapX);
        float cy = gridTop + row * (cardH + gapY);

        nvgBeginPath(vg);
        nvgRoundedRect(vg, cx, cy, cardW, cardH, 10.0f);
        nvgFillColor(vg, nvgRGBA(24, 11, 50, 215));
        nvgFill(vg);

        nvgBeginPath(vg);
        nvgRoundedRect(vg, cx + 0.5f, cy + 0.5f, cardW - 1.0f, cardH - 1.0f, 10.0f);
        nvgStrokeWidth(vg, 1.0f);
        nvgStrokeColor(vg, nvgRGBA(168, 85, 247, 95));
        nvgStroke(vg);

        // Acento vertical roxo neon a esquerda
        nvgBeginPath(vg);
        nvgRoundedRect(vg, cx + 8.0f, cy + 12.0f, 3.5f, cardH - 24.0f, 2.0f);
        nvgFillColor(vg, nvgRGB(192, 132, 252));
        nvgFill(vg);

        float tx = cx + 19.0f;
        const auto& m = this->data.metrics[i];

        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
        nvgFontSize(vg, 12.0f);
        nvgFillColor(vg, nvgRGB(196, 181, 253));
        nvgText(vg, tx, cy + 9.0f, m.label.c_str(), nullptr);

        nvgFontSize(vg, 18.0f);
        nvgFillColor(vg, nvgRGB(255, 255, 255));
        nvgText(vg, tx, cy + 27.0f, m.value.c_str(), nullptr);

        nvgFontSize(vg, 12.0f);
        nvgFillColor(vg, nvgRGB(172, 152, 214));
        nvgText(vg, tx, cy + 52.0f, m.subValue.c_str(), nullptr);
    }

    // 4. Barra unificada do Cartao de Memoria (microSD) na base do painel
    float sdY = gridTop + 3 * (cardH + gapY) + 4.0f;
    float sdH = 74.0f;
    float sdW = fw - pad * 2.0f;

    nvgBeginPath(vg);
    nvgRoundedRect(vg, fx + pad, sdY, sdW, sdH, 12.0f);
    nvgFillColor(vg, nvgRGBA(24, 11, 50, 225));
    nvgFill(vg);

    nvgBeginPath(vg);
    nvgRoundedRect(vg, fx + pad + 0.5f, sdY + 0.5f, sdW - 1.0f, sdH - 1.0f, 12.0f);
    nvgStrokeWidth(vg, 1.0f);
    nvgStrokeColor(vg, nvgRGBA(168, 85, 247, 115));
    nvgStroke(vg);

    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
    nvgFontSize(vg, 13.0f);
    nvgFillColor(vg, nvgRGB(196, 181, 253));
    nvgText(vg, fx + pad + 16.0f, sdY + 11.0f, "CARTÃO DE MEMÓRIA (microSD)", nullptr);

    std::string sdRight = (this->data.sdTotalGB > 0.1)
        ? fmt::format("{:.2f} GB livres  /  {:.1f} GB total  ({:.0f}% em uso)", this->data.sdFreeGB, this->data.sdTotalGB, this->data.sdUsedRatio * 100.0f)
        : fmt::format("{:.2f} GB livres", this->data.sdFreeGB);
    nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_TOP);
    nvgFontSize(vg, 14.0f);
    nvgFillColor(vg, nvgRGB(255, 255, 255));
    nvgText(vg, fx + pad + sdW - 16.0f, sdY + 10.0f, sdRight.c_str(), nullptr);

    // Barra de progresso larga com gradiente roxo -> magenta
    float barX = fx + pad + 16.0f;
    float barY = sdY + 34.0f;
    float barW = sdW - 32.0f;
    float barH = 12.0f;
    float clamped = std::max(0.0f, std::min(1.0f, this->data.sdUsedRatio));

    nvgBeginPath(vg);
    nvgRoundedRect(vg, barX, barY, barW, barH, 6.0f);
    nvgFillColor(vg, nvgRGBA(88, 48, 152, 120));
    nvgFill(vg);

    if (this->data.sdTotalGB > 0.1) {
        NVGpaint barGrad = nvgLinearGradient(
            vg, barX, barY, barX + barW * clamped, barY,
            nvgRGB(147, 51, 234),
            nvgRGB(232, 121, 249));
        nvgBeginPath(vg);
        nvgRoundedRect(vg, barX, barY, std::max(12.0f, barW * clamped), barH, 6.0f);
        nvgFillPaint(vg, barGrad);
        nvgFill(vg);
    }

    // Rodape discreto interno
    nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
    nvgFontSize(vg, 11.5f);
    nvgFillColor(vg, nvgRGB(158, 138, 200));
    nvgText(vg, barX, sdY + 53.0f, "FNS Updater • Licença GPL-3.0 • Criado por FNS Oficial © 2026 • Pressione [X] para Ajuda", nullptr);
}
