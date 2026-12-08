#include "fns_theme.hpp"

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

    // 10 abas x 48px + 12px separador + 24px margens = 516px (cabe 100% nos 568px uteis sem encostar no rodape!)
    this->Sidebar.width                  = 330;
    this->Sidebar.marginLeft             = 36;
    this->Sidebar.marginRight            = 20;
    this->Sidebar.marginTop              = 12;
    this->Sidebar.marginBottom           = 12;
    this->Sidebar.Item.height            = 48;
    this->Sidebar.Item.textSize          = 19;
    this->Sidebar.Item.padding           = 6;
    this->Sidebar.Item.activeMarkerWidth = 6;
    this->Sidebar.Separator.height       = 12;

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
    std::string subtitle = std::string("Criado por ") + BRAND_FULL_NAME + "  •  v" + APP_VERSION;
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

FnsDashboardGrid::FnsDashboardGrid(const std::vector<DashboardMetric>& metrics)
    : metrics(metrics)
{
    int rows = static_cast<int>((metrics.size() + 1) / 2);
    this->setHeight(rows * 94 + std::max(0, rows - 1) * 12);
}

void FnsDashboardGrid::layout(NVGcontext* vg, brls::Style* style, brls::FontStash* stash)
{
    int rows = static_cast<int>((this->metrics.size() + 1) / 2);
    this->height = rows * 94 + std::max(0, rows - 1) * 12;
}

void FnsDashboardGrid::draw(NVGcontext* vg, int x, int y, unsigned width, unsigned height, brls::Style* style, brls::FrameContext* ctx)
{
    const float gap = 14.0f;
    const float cardH = 94.0f;
    const float cardW = (static_cast<float>(width) - gap) * 0.5f;
    const float radius = 12.0f;

    nvgFontFaceId(vg, ctx->fontStash->regular);

    for (size_t i = 0; i < this->metrics.size(); i++) {
        int col = static_cast<int>(i % 2);
        int row = static_cast<int>(i / 2);

        float cx = static_cast<float>(x) + col * (cardW + gap);
        float cy = static_cast<float>(y) + row * (cardH + 12.0f);

        // Fundo do card roxo escuro elevado
        NVGpaint bg = nvgLinearGradient(
            vg, cx, cy, cx + cardW, cy + cardH,
            nvgRGBA(36, 16, 72, 225),
            nvgRGBA(22, 10, 46, 235));
        nvgBeginPath(vg);
        nvgRoundedRect(vg, cx, cy, cardW, cardH, radius);
        nvgFillPaint(vg, bg);
        nvgFill(vg);

        // Borda ametista sutil
        nvgBeginPath(vg);
        nvgRoundedRect(vg, cx + 0.5f, cy + 0.5f, cardW - 1.0f, cardH - 1.0f, radius);
        nvgStrokeWidth(vg, 1.5f);
        nvgStrokeColor(vg, nvgRGBA(168, 85, 247, 115));
        nvgStroke(vg);

        // Barrinha de acento violeta neon a esquerda do card
        nvgBeginPath(vg);
        nvgRoundedRect(vg, cx + 10.0f, cy + 14.0f, 4.0f, cardH - 28.0f, 2.0f);
        nvgFillColor(vg, nvgRGB(192, 132, 252));
        nvgFill(vg);

        float tx = cx + 24.0f;
        const auto& m = this->metrics[i];

        // Titulo do card (lavanda)
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
        nvgFontSize(vg, 14.0f);
        nvgFillColor(vg, nvgRGB(196, 181, 253));
        nvgText(vg, tx, cy + 12.0f, m.label.c_str(), nullptr);

        // Valor principal (branco nitido)
        nvgFontSize(vg, 21.0f);
        nvgFillColor(vg, nvgRGB(255, 255, 255));
        nvgText(vg, tx, cy + 32.0f, m.value.c_str(), nullptr);

        // Subvalor ou barra de progresso (para cartao microSD)
        if (m.progress >= 0.0f) {
            float barX = tx;
            float barY = cy + 62.0f;
            float barW = cardW - 38.0f;
            float barH = 8.0f;
            float clamped = std::max(0.0f, std::min(1.0f, m.progress));

            nvgBeginPath(vg);
            nvgRoundedRect(vg, barX, barY, barW, barH, 4.0f);
            nvgFillColor(vg, nvgRGBA(91, 51, 158, 120));
            nvgFill(vg);

            NVGpaint barGrad = nvgLinearGradient(
                vg, barX, barY, barX + barW * clamped, barY,
                nvgRGB(147, 51, 234),
                nvgRGB(232, 121, 249));
            nvgBeginPath(vg);
            nvgRoundedRect(vg, barX, barY, std::max(8.0f, barW * clamped), barH, 4.0f);
            nvgFillPaint(vg, barGrad);
            nvgFill(vg);

            nvgFontSize(vg, 13.0f);
            nvgFillColor(vg, nvgRGB(185, 164, 228));
            nvgText(vg, tx, cy + 74.0f, m.subValue.c_str(), nullptr);
        }
        else if (!m.subValue.empty()) {
            nvgFontSize(vg, 14.0f);
            nvgFillColor(vg, nvgRGB(185, 164, 228));
            nvgText(vg, tx, cy + 64.0f, m.subValue.c_str(), nullptr);
        }
    }
}
