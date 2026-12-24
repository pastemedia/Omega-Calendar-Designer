#include "document/template_factory.hpp"

#include <algorithm>
#include <iomanip>
#include <sstream>

namespace omega::document {
namespace {

Color hexToCmykApprox(const std::string& hex) {
    Color c;
    c.space = ColorSpace::CMYK;
    int r = 30, g = 58, b = 138;
    if (hex.size() == 7 && hex[0] == '#') {
        try {
            r = std::stoi(hex.substr(1, 2), nullptr, 16);
            g = std::stoi(hex.substr(3, 2), nullptr, 16);
            b = std::stoi(hex.substr(5, 2), nullptr, 16);
        } catch (...) {
            r = 30; g = 58; b = 138;
        }
    }
    c.r = static_cast<uint8_t>(std::clamp(r, 0, 255));
    c.g = static_cast<uint8_t>(std::clamp(g, 0, 255));
    c.b = static_cast<uint8_t>(std::clamp(b, 0, 255));
    double rf = c.r / 255.0, gf = c.g / 255.0, bf = c.b / 255.0;
    double k = 1.0 - std::max({rf, gf, bf});
    c.k = k;
    if (k < 0.999) {
        c.c = (1.0 - rf - k) / (1.0 - k);
        c.m = (1.0 - gf - k) / (1.0 - k);
        c.y = (1.0 - bf - k) / (1.0 - k);
    } else {
        c.c = c.m = c.y = 0.0;
    }
    return c;
}

Color rgbColor(uint8_t r, uint8_t g, uint8_t b) {
    Color c;
    c.space = ColorSpace::RGB;
    c.r = r; c.g = g; c.b = b;
    return c;
}

Color hexRgb(const std::string& hex) {
    int r = 30, g = 58, b = 138;
    if (hex.size() == 7 && hex[0] == '#') {
        try {
            r = std::stoi(hex.substr(1, 2), nullptr, 16);
            g = std::stoi(hex.substr(3, 2), nullptr, 16);
            b = std::stoi(hex.substr(5, 2), nullptr, 16);
        } catch (...) {}
    }
    return rgbColor(static_cast<uint8_t>(std::clamp(r, 0, 255)),
                    static_cast<uint8_t>(std::clamp(g, 0, 255)),
                    static_cast<uint8_t>(std::clamp(b, 0, 255)));
}

void addWireOHoles(Page& page, double trimWmm, double yMm, int count) {
    if (count <= 0) return;
    double spacing = 8.47; // ~3:1 pitch Wire-O standard approximation
    double totalSpan = (count - 1) * spacing;
    double startX = (trimWmm - totalSpan) / 2.0;
    for (int i = 0; i < count; ++i) {
        DocObject hole;
        hole.id = page.id + "-punch-" + std::to_string(i);
        hole.kind = ObjectKind::FinishingMark;
        hole.name = "Wire-O Punch";
        hole.bounds = {mmToUm(startX + i * spacing - 2.0), mmToUm(yMm - 2.0), mmToUm(4.0), mmToUm(4.0)};
        hole.zOrder = 90;
        hole.locked = true;
        page.objects.push_back(std::move(hole));
    }
}

struct LayoutCtx {
    Page& page;
    double w;
    double h;
    double bleed;
    int seq = 0;

    std::string nextId(const std::string& suffix) {
        ++seq;
        return page.id + "-" + suffix + "-" + std::to_string(seq);
    }

    DocObject& rect(const std::string& idSuffix, const std::string& name,
                    double xp, double yp, double wp, double hp,
                    const Color& fill, int z = 1,
                    bool useBleed = false,
                    double radiusMm = 0.0,
                    const std::string& strokeHex = "",
                    double strokeMm = 0.35) {
        DocObject o;
        o.id = idSuffix.empty() ? nextId("rect") : (page.id + "-" + idSuffix);
        o.kind = ObjectKind::Rect;
        o.name = name;
        double x = (xp / 100.0) * w;
        double y = (yp / 100.0) * h;
        double bw = (wp / 100.0) * w;
        double bh = (hp / 100.0) * h;
        if (useBleed) {
            x -= bleed; y -= bleed;
            bw += 2.0 * bleed; bh += 2.0 * bleed;
        }
        o.bounds = {mmToUm(x), mmToUm(y), mmToUm(bw), mmToUm(bh)};
        o.fill = fill;
        o.zOrder = z;
        if (radiusMm > 0.05) {
            std::ostringstream oss;
            oss << std::fixed << std::setprecision(1) << radiusMm;
            o.metadata["cornerRadiusMm"] = oss.str();
        }
        if (!strokeHex.empty()) {
            o.stroke = hexRgb(strokeHex);
            o.strokeWidthUm = mmToUm(strokeMm);
        }
        page.objects.push_back(std::move(o));
        return page.objects.back();
    }

    DocObject& fullBg(const std::string& hex, int z = 0) {
        return rect("bg", "Page Background", 0, 0, 100, 100, hexRgb(hex), z, true);
    }

    DocObject& ellipse(const std::string& idSuffix, const std::string& name,
                       double xp, double yp, double wp, double hp,
                       const Color& fill, int z = 5,
                       const std::string& strokeHex = "",
                       double strokeMm = 0.35) {
        DocObject o;
        o.id = idSuffix.empty() ? nextId("ell") : (page.id + "-" + idSuffix);
        o.kind = ObjectKind::Ellipse;
        o.name = name;
        o.bounds = {mmToUm((xp / 100.0) * w), mmToUm((yp / 100.0) * h),
                    mmToUm((wp / 100.0) * w), mmToUm((hp / 100.0) * h)};
        o.fill = fill;
        o.zOrder = z;
        if (!strokeHex.empty()) {
            o.stroke = hexRgb(strokeHex);
            o.strokeWidthUm = mmToUm(strokeMm);
        }
        page.objects.push_back(std::move(o));
        return page.objects.back();
    }

    DocObject& text(const std::string& idSuffix, const std::string& name,
                    const std::string& content,
                    double xp, double yp, double wp, double hp,
                    const Color& fill,
                    const std::string& align = "left",
                    bool bold = false,
                    bool italic = false,
                    double fontSizePt = 0.0,
                    int z = 12,
                    const std::string& varKey = "") {
        DocObject o;
        o.id = idSuffix.empty() ? nextId("txt") : (page.id + "-" + idSuffix);
        o.kind = varKey.empty() ? ObjectKind::Text : ObjectKind::VariableText;
        o.variableKey = varKey;
        o.mandatoryLabel = (varKey == "company_name");
        o.name = name;
        o.text = content;
        o.bounds = {mmToUm((xp / 100.0) * w), mmToUm((yp / 100.0) * h),
                    mmToUm((wp / 100.0) * w), mmToUm((hp / 100.0) * h)};
        o.fill = fill;
        o.zOrder = z;
        o.metadata["textAlign"] = align;
        if (bold) o.metadata["fontBold"] = "1";
        if (italic) o.metadata["fontItalic"] = "1";
        if (fontSizePt > 0.5) {
            std::ostringstream oss;
            oss << std::fixed << std::setprecision(1) << fontSizePt;
            o.metadata["fontSizePt"] = oss.str();
        }
        page.objects.push_back(std::move(o));
        return page.objects.back();
    }

    DocObject& image(const std::string& idSuffix, const std::string& name,
                     double xp, double yp, double wp, double hp,
                     int z = 5, bool circle = false) {
        DocObject o;
        o.id = idSuffix.empty() ? nextId("img") : (page.id + "-" + idSuffix);
        o.kind = ObjectKind::Image;
        o.name = name;
        o.bounds = {mmToUm((xp / 100.0) * w), mmToUm((yp / 100.0) * h),
                    mmToUm((wp / 100.0) * w), mmToUm((hp / 100.0) * h)};
        o.zOrder = z;
        if (circle) o.metadata["clipShape"] = "circle";
        page.objects.push_back(std::move(o));
        return page.objects.back();
    }

    DocObject& grid(const std::string& idSuffix, const std::string& name,
                    double xp, double yp, double wp, double hp,
                    const Color& accent,
                    int monthsPerPage, int cols, int rows,
                    int startOffset = -1, int sheetIndex = -1, int monthStep = 1,
                    bool monthBadge = false,
                    const std::string& weekdayBg = "",
                    const std::string& sunHeaderBg = "",
                    int z = 8) {
        DocObject o;
        o.id = idSuffix.empty() ? nextId("grid") : (page.id + "-" + idSuffix);
        o.kind = ObjectKind::CalendarGrid;
        o.name = name;
        o.bounds = {mmToUm((xp / 100.0) * w), mmToUm((yp / 100.0) * h),
                    mmToUm((wp / 100.0) * w), mmToUm((hp / 100.0) * h)};
        o.fill = accent;
        o.zOrder = z;
        o.metadata["monthsPerPage"] = std::to_string(monthsPerPage);
        if (cols > 0) o.metadata["gridCols"] = std::to_string(cols);
        if (rows > 0) o.metadata["gridRows"] = std::to_string(rows);
        if (startOffset >= 0) o.metadata["startMonthOffset"] = std::to_string(startOffset);
        if (sheetIndex >= 0) o.metadata["sheetIndex"] = std::to_string(sheetIndex);
        if (monthStep > 1) o.metadata["monthStep"] = std::to_string(monthStep);
        if (monthBadge) o.metadata["monthBadge"] = "1";
        if (!weekdayBg.empty()) o.metadata["weekdayBg"] = weekdayBg;
        if (!sunHeaderBg.empty()) o.metadata["sunHeaderBg"] = sunHeaderBg;
        page.objects.push_back(std::move(o));
        return page.objects.back();
    }

    DocObject& legend(const std::string& exactId, const std::string& name,
                      double xp, double yp, double wp, double hp,
                      const Color& accent,
                      const std::string& style,
                      const std::string& bodyText = "",
                      int z = 6) {
        DocObject o;
        o.id = exactId;
        o.kind = ObjectKind::Legend;
        o.name = name;
        o.text = bodyText;
        o.bounds = {mmToUm((xp / 100.0) * w), mmToUm((yp / 100.0) * h),
                    mmToUm((wp / 100.0) * w), mmToUm((hp / 100.0) * h)};
        o.fill = accent;
        o.zOrder = z;
        o.metadata["legendStyle"] = style;
        page.objects.push_back(std::move(o));
        return page.objects.back();
    }
};

} // namespace

std::vector<TemplateInfo> TemplateFactory::builtInTemplates() {
    return {
        {"wall-monthly-demy-placeholder", "Wall Special Demy 17.5×24.75 in (NPCCHH)",
         "13-sheet NPCCHH style: lime header with twin emblems, top monthly grid, alternating advisory+2 photos / 6-photo gallery+objectives",
         ProductType::Wall, inchToUm(17.5), inchToUm(24.75), mmToUm(3), mmToUm(8), 12, "#16A34A"},
        {"desk-8x6-tent", "Desk Table Top 9.55×6.5 in (DMU)",
         "13-sheet DMU tabletop style: cover with hero photo + holiday table; monthly split photo left, lime-header grid right + inline holidays",
         ProductType::Desk, inchToUm(9.55), inchToUm(6.5), mmToUm(3), mmToUm(4), 12, "#991B1B"},
        {"wall-monthly-a3-classic", "Wall Monthly A3 Classic",
         "13-page A3 wall calendar with top hero photo, monthly grid, holiday legend & Wire-O punch",
         ProductType::Wall, mmToUm(297), mmToUm(420), mmToUm(3), mmToUm(8), 12, "#1E3A8A"},
        {"wall-monthly-a4-compact", "Wall Monthly A4 Compact",
         "Compact A4 monthly wall calendar ideal for offices and retail giveaways",
         ProductType::Wall, mmToUm(210), mmToUm(297), mmToUm(3), mmToUm(6), 12, "#0F766E"},
        {"desk-a5-landscape", "Desk A5 Landscape Wire-O",
         "A5 landscape DMU-style table calendar balancing photo slot, date grid & inline holiday notes",
         ProductType::Desk, mmToUm(210), mmToUm(148), mmToUm(3), mmToUm(4), 12, "#B91C1C"},
        {"desk-10x5-slim", "Desk Slim 10×5 in",
         "Wide low-profile tabletop calendar for monitors and reception desks",
         ProductType::Desk, inchToUm(10), inchToUm(5), mmToUm(3), mmToUm(4), 12, "#0F172A"},
        {"dual-calendar-bilingual", "Dual-Calendar Bilingual Wall (A3)",
         "Wall calendar designed for side-by-side English & Manipuri (Meitei/Bengali) + Thaban",
         ProductType::Dual, mmToUm(297), mmToUm(420), mmToUm(3), mmToUm(8), 12, "#7C2D12"},
        {"quarterly-a3-panel", "Quarterly 3-Month Panel A3",
         "4-page quarterly wall calendar with 1×3 stacked monthly grids and generous memo space",
         ProductType::Quarterly, mmToUm(297), mmToUm(420), mmToUm(3), mmToUm(8), 4, "#6D28D9"},
        {"slim-quarterly-bilingual", "Tall Slim 4-Sheet Bilingual Lunar (Senapati 9.5×19.5 in)",
         "4-sheet Senapati style: cream sheet, crest header, 1×3 stacked bilingual/lunar monthly grids",
         ProductType::Quarterly, inchToUm(9.5), inchToUm(19.5), mmToUm(3), mmToUm(4), 4, "#14532D"},
        {"slim-3sheet-almanac", "Tall Slim 3-Sheet Panjika Almanac (Beikul 9.7×19.5 in)",
         "3-sheet Beikul style: bold magenta masthead, left almanac/rashifal sidebar & 1×4 stacked grids",
         ProductType::Quarterly, inchToUm(9.7), inchToUm(19.5), mmToUm(3), mmToUm(4), 3, "#DB2777"},
        {"dc-single-mount-institute", "DC 3-Photo Collage Institute (ILDS 19×29 in)",
         "ILDS style: 3-photo asymmetric collage, dark green logo band, 3×4 annual grid & contact footer",
         ProductType::Annual, inchToUm(19.0), inchToUm(29.0), mmToUm(3), mmToUm(6), 1, "#1B3B2B"},
        {"dc-hospital-poster", "DC Hospital & 7-Dept Strip (SRM 19.3×28.5 in)",
         "SRM Hospital style: circular logo + building hero, 7-department icon strip, red year pill & 3×4 grid",
         ProductType::Annual, inchToUm(19.3), inchToUm(28.5), mmToUm(3), mmToUm(6), 1, "#0369A1"},
        {"dc-college-club-poster", "DC Org Vision & 6-Thumb Collage (UESI 19.3×28.7 in)",
         "UESI style: olive tint, vision/mission columns, hero + 6 thumbnails, 4×3 grid & multi-column holiday footer",
         ProductType::Annual, inchToUm(19.3), inchToUm(28.7), mmToUm(3), mmToUm(6), 1, "#4D6B2A"},
        {"demy-training-poster", "Demy Training Institute 3-Col (Future Tech 17×22 in)",
         "Future Tech style: 3-logo row, maroon courses bar, left course card + 2 center photos + tall right photo & 4×3 grid",
         ProductType::Annual, inchToUm(17.0), inchToUm(22.0), mmToUm(3), mmToUm(5), 1, "#1E3A8A"},
        {"annual-a3-grid", "Annual Poster A3 Diagnostic Style (EDC)",
         "EDC Diagnostic style: circular logo + title + right lab photo, slogan + navy year pill & generous 3×4 grid",
         ProductType::Annual, mmToUm(297), mmToUm(420), mmToUm(3), mmToUm(5), 1, "#1D4ED8"},
        {"annual-20x30-poster", "Annual Classic Max-Grid 20×30 in (Imphal Hospital)",
         "Imphal Hospital style: compact crest header + maximum-height 3×4 annual calendar grid",
         ProductType::Annual, inchToUm(19.4), inchToUm(29.0), mmToUm(3), mmToUm(6), 1, "#312E81"},
        {"dc-fullbleed-hero-4x3", "DC Full-Bleed Hero & 4×3 Grid (Haowe Bakery 19.3×28.7 in)",
         "Haowe Bakery style: massive full-bleed hero photo, floating dark logo, orange ribbon, tagline & 4×3 grid",
         ProductType::Annual, inchToUm(19.3), inchToUm(28.7), mmToUm(3), mmToUm(5), 1, "#EA580C"},
        {"dc-hospital-collage-4x3", "DC Multi-Photo Showcase 4×3 (Shaibo Hospital 19.3×29 in)",
         "Shaibo Hospital style: sky-blue header, 5-photo showcase collage with overlap feature & 4×3 grid",
         ProductType::Annual, inchToUm(19.3), inchToUm(29.0), mmToUm(3), mmToUm(5), 1, "#0284C7"},
        {"dc-coaching-group-4x3", "DC Coaching / Group Hero 4×3 (NEET-CHEM 19.3×29 in)",
         "NEET-CHEM style: circular logo + QR slot, teal banner, full-width group photo & 4×3 annual grid",
         ProductType::Annual, inchToUm(19.3), inchToUm(29.0), mmToUm(3), mmToUm(5), 1, "#0F766E"},
        {"dc-college-sidebar-3x4", "DC College Holiday Sidebar & Collage (Kha Manipur 19.4×29 in)",
         "Kha Manipur style: campus hero header, left amber holiday sidebar + 2 event photos, right 3-photo collage & 3×4 grid",
         ProductType::Annual, inchToUm(19.4), inchToUm(29.0), mmToUm(3), mmToUm(5), 1, "#D97706"},
        {"demy-clinic-profile-3x4", "Demy Clinic / Doctor Profile 3×4 (NET 17.4×24.5 in)",
         "NET Hospital style: mint bg, 24h badge, specialties + circular doctor portrait + stats & 3×4 grid",
         ProductType::Annual, inchToUm(17.4), inchToUm(24.5), mmToUm(3), mmToUm(5), 1, "#059669"},
        {"dc-flanking-center-panel", "DC Flanking 6+6 Center Showcase (MPP 19.5×29.5 in)",
         "MPP style: map + title + flag header, left 1×6 odd months + center photos/lists + right 1×6 even months",
         ProductType::Annual, inchToUm(19.5), inchToUm(29.5), mmToUm(3), mmToUm(5), 1, "#1E3A8A"},
        {"demy-cultural-split-gallery", "Demy Cultural Split 2×3 + Gallery (Andro 17×22 in)",
         "Andro style: emblem header, 2×3 Jan-Jun | 4 stacked photos | 2×3 Jul-Dec, festival table & founder gallery",
         ProductType::Annual, inchToUm(17.0), inchToUm(22.0), mmToUm(3), mmToUm(5), 1, "#15803D"},
        {"dc-spiritual-schedule-2x6", "DC Half-Schedule & 2×6 Grid (Divine Panthou 19.3×28.75 in)",
         "Divine Panthou style: hero banner + 4-photo strip, left multi-col schedule & right 2×6 annual grid",
         ProductType::Annual, inchToUm(19.3), inchToUm(28.75), mmToUm(3), mmToUm(5), 1, "#92400E"},
        {"dc-academy-4photo-3x4", "DC Academy 4-Photo Strip & Holiday List (RUDA 19.1×28.7 in)",
         "RUDA Academy style: crest + bold title + house badges, 4-photo strip, 3×4 grid & 4-col holiday footer",
         ProductType::Annual, inchToUm(19.1), inchToUm(28.7), mmToUm(3), mmToUm(5), 1, "#16A34A"},
        {"dc-church-journal-3x4", "DC Church / Journal Annual (Sinakeithei 19.4×29 in)",
         "Sinakeithei style: pale cream sheet, compact crest header, large 3×4 grid & multi-column program journal",
         ProductType::Annual, inchToUm(19.4), inchToUm(29.0), mmToUm(3), mmToUm(5), 1, "#15803D"}
    };
}

namespace {

Page makeFrontCoverPage(
    const TemplateInfo& tpl,
    const std::string& title,
    int startYear,
    const std::string& companyName,
    const std::string& contactLine,
    const Color& accent
) {
    double wMm = umToMm(tpl.trimWidthUm);
    double hMm = umToMm(tpl.trimHeightUm);
    double safeMm = umToMm(tpl.safeUm);
    bool isLandscape = wMm > hMm;

    Page page;
    page.id = "page-cover-front";
    page.name = "Cover";
    page.role = "cover";
    page.boxes.trimBox = {0, 0, tpl.trimWidthUm, tpl.trimHeightUm};
    page.boxes.bleedUm = tpl.bleedUm;
    page.boxes.safeUm = tpl.safeUm;
    page.boxes.bindingEdge = "top";
    LayoutCtx ctx{page, wMm, hMm, umToMm(tpl.bleedUm)};

    if (tpl.id == "desk-8x6-tent" || tpl.id == "desk-a5-landscape" || isLandscape) {
        // Exact DMU Table Top Cover Layout (dmu_p-01.png)
        ctx.fullBg("#FFFFFF", 0);
        // Subtle top-left crimson wedge/bar accent & bottom-right swoosh
        ctx.rect("cover-top-accent", "Top Corner Accent", 0, 0, 18, 4.0, hexRgb("#991B1B"), 1, true).metadata["shapeVariant"] = "diagonal-tl";
        // Left column (2.5% - 49%)
        ctx.image("cover-logo", "Organization Logo", 3.0, 6.0, 11.5, 16.0, 6, true);
        ctx.text("cover-cal-lbl", "Calendar Year Badge", "Calendar\n" + std::to_string(startYear),
                 18.0, 6.5, 30.0, 15.0, hexRgb("#0284C7"), "center", true, true, 0.0, 12);
        ctx.text("cover-title", "Cover Title / Company", companyName + " " + std::to_string(startYear),
                 2.5, 24.0, 46.5, 8.5, hexRgb("#14532D"), "center", true, false, 0.0, 12, "company_name");
        ctx.image("cover-photo", "Cover Hero Artwork / Photo", 2.5, 34.5, 46.5, 50.0, 5);
        ctx.text("cover-addr", "Address / Location", contactLine,
                 2.5, 86.0, 46.5, 6.0, hexRgb("#0F172A"), "center", true, false, 0.0, 12, "contact_line");

        // Right column (51.5% - 97.5%): Full Holiday Table
        ctx.legend("cover-holidays", "LIST OF GENERAL HOLIDAYS FOR " + std::to_string(startYear),
                   51.5, 5.0, 46.0, 86.5, hexRgb("#991B1B"), "table");

        // Dual bottom bar (dark green left + crimson printer bar right)
        ctx.rect("cover-footer-l", "Bottom Green Bar", 0, 93.8, 58.0, 6.2, hexRgb("#14532D"), 2, true);
        ctx.rect("cover-footer-r", "Bottom Crimson Bar", 58.0, 93.8, 42.0, 6.2, hexRgb("#991B1B"), 2, true);
        ctx.text("cover-printer", "Printer Imprint", "Printed at: Omega Offset Printers • Imphal",
                 59.5, 95.0, 38.5, 4.0, rgbColor(255, 255, 255), "right", false, false, 0.0, 12);

        addWireOHoles(page, wMm, 5.0, 16);
        return page;
    }

    // Portrait Wall Cover
    ctx.fullBg("#FFFFFF", 0);
    if (tpl.id == "wall-monthly-demy-placeholder") {
        ctx.rect("cover-accent", "Cover Lime Header", 0, 0, 100, 15.0, hexRgb("#D9F99D"), 1, true);
        ctx.rect("cover-rule", "Header Rule", 0, 15.0, 100, 0.6, hexRgb("#14532D"), 2, true);
        ctx.image("cover-logo-l", "Left Emblem", 3.0, 2.2, 11.0, 10.6, 6, true);
        ctx.image("cover-logo-r", "Right Emblem", 86.0, 2.2, 11.0, 10.6, 6, true);
        ctx.text("cover-title", "Cover Title / Company", companyName + "\nCALENDAR " + std::to_string(startYear),
                 15.5, 3.0, 69.0, 10.0, hexRgb("#14532D"), "center", true, false, 0.0, 12, "company_name");
        ctx.image("cover-photo", "Cover Hero Artwork / Photo", 3.5, 17.5, 93.0, 52.0, 5);
        ctx.legend("cover-holidays", "LIST OF GENERAL HOLIDAYS " + std::to_string(startYear),
                   3.5, 71.5, 93.0, 20.5, hexRgb("#15803D"), "multicolumn");
        ctx.rect("cover-footer-l", "Footer Green Bar", 0, 93.5, 74.0, 6.5, hexRgb("#A3E635"), 2, true);
        ctx.rect("cover-footer-r", "Footer Badge Box", 74.0, 93.5, 26.0, 6.5, hexRgb("#E0F2FE"), 2, true);
        ctx.text("cover-contact", "Cover Footer", contactLine, 3.0, 95.2, 69.0, 3.4, hexRgb("#14532D"), "left", true, false, 0.0, 12, "contact_line");
        addWireOHoles(page, wMm, 6.0, 20);
        return page;
    }

    DocObject band;
    band.id = "cover-accent";
    band.kind = ObjectKind::Rect;
    band.name = "Cover Accent Band";
    band.bounds = {mmToUm(-umToMm(tpl.bleedUm)), mmToUm(-umToMm(tpl.bleedUm)),
                   mmToUm(wMm + 2 * umToMm(tpl.bleedUm)), mmToUm(34.0)};
    band.fill = accent;
    band.zOrder = 1;
    page.objects.push_back(band);

    DocObject yrTitle;
    yrTitle.id = "cover-title";
    yrTitle.kind = ObjectKind::VariableText;
    yrTitle.variableKey = "company_name";
    yrTitle.name = "Cover Title / Company";
    yrTitle.text = companyName + "  •  " + std::to_string(startYear);
    yrTitle.mandatoryLabel = true;
    yrTitle.bounds = {mmToUm(safeMm + 2.0), mmToUm(16.0),
                      mmToUm(wMm - 2 * safeMm - 4.0), mmToUm(12.0)};
    yrTitle.fill = rgbColor(255, 255, 255);
    yrTitle.metadata["fontBold"] = "1";
    yrTitle.metadata["textAlign"] = "center";
    yrTitle.zOrder = 10;
    page.objects.push_back(yrTitle);

    double topY = 38.0;
    double bodyH = hMm - topY - safeMm - 10.0;
    DocObject hero;
    hero.id = "cover-photo";
    hero.kind = ObjectKind::Image;
    hero.name = "Cover Hero Artwork / Photo";
    hero.bounds = {mmToUm(safeMm), mmToUm(topY), mmToUm(wMm - 2 * safeMm), mmToUm(bodyH * 0.72)};
    hero.zOrder = 5;
    page.objects.push_back(hero);

    DocObject subtitle;
    subtitle.id = "cover-subtitle";
    subtitle.kind = ObjectKind::Text;
    subtitle.name = "Cover Subtitle";
    subtitle.text = title;
    subtitle.bounds = {mmToUm(safeMm), mmToUm(topY + bodyH * 0.76),
                       mmToUm(wMm - 2 * safeMm), mmToUm(14.0)};
    subtitle.fill = accent;
    subtitle.metadata["fontBold"] = "1";
    subtitle.metadata["textAlign"] = "center";
    subtitle.zOrder = 10;
    page.objects.push_back(subtitle);
    addWireOHoles(page, wMm, 6.0, 20);

    DocObject footer;
    footer.id = "cover-contact";
    footer.kind = ObjectKind::VariableText;
    footer.variableKey = "contact_line";
    footer.name = "Cover Footer";
    footer.text = contactLine;
    footer.bounds = {mmToUm(safeMm), mmToUm(hMm - safeMm - 7.0),
                     mmToUm(wMm - 2 * safeMm), mmToUm(6.0)};
    footer.fill = rgbColor(71, 85, 105);
    footer.metadata["textAlign"] = "center";
    footer.zOrder = 10;
    page.objects.push_back(footer);
    return page;
}

Page makeBackCoverPage(
    const TemplateInfo& tpl,
    const std::string& companyName,
    const std::string& contactLine,
    const Color& accent
) {
    double wMm = umToMm(tpl.trimWidthUm);
    double hMm = umToMm(tpl.trimHeightUm);
    double safeMm = umToMm(tpl.safeUm);
    bool isLandscape = wMm > hMm;

    Page page;
    page.id = "page-cover-back";
    page.name = "Back Cover";
    page.role = "back";
    page.boxes.trimBox = {0, 0, tpl.trimWidthUm, tpl.trimHeightUm};
    page.boxes.bleedUm = tpl.bleedUm;
    page.boxes.safeUm = tpl.safeUm;
    page.boxes.bindingEdge = "top";

    DocObject bg;
    bg.id = "back-accent";
    bg.kind = ObjectKind::Rect;
    bg.name = "Back Header Band";
    bg.bounds = {mmToUm(-umToMm(tpl.bleedUm)), mmToUm(-umToMm(tpl.bleedUm)),
                 mmToUm(wMm + 2 * umToMm(tpl.bleedUm)), mmToUm(isLandscape ? 20.0 : 28.0)};
    bg.fill = accent;
    bg.zOrder = 1;
    page.objects.push_back(bg);

    DocObject logo;
    logo.id = "back-logo";
    logo.kind = ObjectKind::Image;
    logo.name = "Company Logo / QR Code Slot";
    double lw = isLandscape ? 55.0 : 80.0;
    double lh = isLandscape ? 45.0 : 60.0;
    logo.bounds = {mmToUm((wMm - lw) / 2.0), mmToUm(hMm * 0.30), mmToUm(lw), mmToUm(lh)};
    logo.zOrder = 5;
    page.objects.push_back(logo);

    DocObject name;
    name.id = "back-company";
    name.kind = ObjectKind::VariableText;
    name.variableKey = "company_name";
    name.name = "Company Name";
    name.text = companyName;
    name.bounds = {mmToUm(safeMm), mmToUm(hMm * 0.68), mmToUm(wMm - 2 * safeMm), mmToUm(10.0)};
    name.fill = accent;
    name.metadata["fontBold"] = "1";
    name.metadata["textAlign"] = "center";
    name.zOrder = 10;
    page.objects.push_back(name);

    DocObject contact;
    contact.id = "back-contact";
    contact.kind = ObjectKind::VariableText;
    contact.variableKey = "contact_line";
    contact.name = "Address / Phone / Website";
    contact.text = contactLine;
    contact.bounds = {mmToUm(safeMm), mmToUm(hMm * 0.78), mmToUm(wMm - 2 * safeMm), mmToUm(7.0)};
    contact.fill = rgbColor(71, 85, 105);
    contact.metadata["textAlign"] = "center";
    contact.zOrder = 10;
    page.objects.push_back(contact);

    addWireOHoles(page, wMm, isLandscape ? 5.5 : 6.0, isLandscape ? 16 : 20);
    return page;
}

Page makePlannerPage(
    const TemplateInfo& tpl,
    const std::string& label,
    const std::string& pageId,
    const Color& accent
) {
    double wMm = umToMm(tpl.trimWidthUm);
    double hMm = umToMm(tpl.trimHeightUm);
    double safeMm = umToMm(tpl.safeUm);
    bool isLandscape = wMm > hMm;

    Page page;
    page.id = pageId;
    page.name = label + " Planner";
    page.role = "planner";
    page.boxes.trimBox = {0, 0, tpl.trimWidthUm, tpl.trimHeightUm};
    page.boxes.bleedUm = tpl.bleedUm;
    page.boxes.safeUm = tpl.safeUm;
    page.boxes.bindingEdge = "top";

    DocObject band;
    band.id = pageId + "-accent";
    band.kind = ObjectKind::Rect;
    band.name = "Planner Header Band";
    band.bounds = {mmToUm(-umToMm(tpl.bleedUm)), mmToUm(-umToMm(tpl.bleedUm)),
                   mmToUm(wMm + 2 * umToMm(tpl.bleedUm)), mmToUm(isLandscape ? 19.0 : 24.0)};
    band.fill = accent;
    band.zOrder = 1;
    page.objects.push_back(band);

    DocObject heading;
    heading.id = pageId + "-heading";
    heading.kind = ObjectKind::Text;
    heading.name = "Planner Title";
    heading.text = label + " — Monthly Planner & Notes";
    heading.bounds = {mmToUm(safeMm + 2.0), mmToUm(isLandscape ? 10.5 : 13.0),
                      mmToUm(wMm - 2 * safeMm - 4.0), mmToUm(7.5)};
    heading.fill = rgbColor(255, 255, 255);
    heading.metadata["fontBold"] = "1";
    heading.zOrder = 10;
    page.objects.push_back(heading);

    double topY = isLandscape ? 23.0 : 29.0;
    double usableW = wMm - 2 * safeMm;
    double usableH = hMm - topY - safeMm - 6.0;

    double leftW = isLandscape ? usableW * 0.34 : usableW;
    double leftH = isLandscape ? usableH : usableH * 0.28;
    DocObject goals;
    goals.id = pageId + "-goals";
    goals.kind = ObjectKind::Rect;
    goals.name = "Top Priorities / Goals";
    goals.bounds = {mmToUm(safeMm), mmToUm(topY), mmToUm(leftW), mmToUm(leftH)};
    goals.fill = rgbColor(248, 250, 252);
    goals.stroke = accent;
    goals.strokeWidthUm = mmToUm(0.35);
    goals.zOrder = 4;
    page.objects.push_back(goals);

    DocObject goalsLbl;
    goalsLbl.id = pageId + "-goals-lbl";
    goalsLbl.kind = ObjectKind::Text;
    goalsLbl.name = "Priorities Header";
    goalsLbl.text = "TOP PRIORITIES & KEY DATES";
    goalsLbl.bounds = {mmToUm(safeMm + 2.5), mmToUm(topY + 2.0), mmToUm(leftW - 5.0), mmToUm(6.0)};
    goalsLbl.fill = accent;
    goalsLbl.metadata["fontBold"] = "1";
    goalsLbl.zOrder = 10;
    page.objects.push_back(goalsLbl);

    double notesX = isLandscape ? (safeMm + leftW + 4.5) : safeMm;
    double notesY = isLandscape ? topY : (topY + leftH + 4.5);
    double notesW = isLandscape ? (usableW - leftW - 4.5) : usableW;
    double notesH = isLandscape ? usableH : (usableH - leftH - 4.5);

    DocObject notesBox;
    notesBox.id = pageId + "-notes";
    notesBox.kind = ObjectKind::Rect;
    notesBox.name = "Notes & Schedule Box";
    notesBox.bounds = {mmToUm(notesX), mmToUm(notesY), mmToUm(notesW), mmToUm(notesH)};
    notesBox.fill = rgbColor(255, 255, 255);
    notesBox.stroke = rgbColor(203, 213, 225);
    notesBox.strokeWidthUm = mmToUm(0.3);
    notesBox.zOrder = 4;
    page.objects.push_back(notesBox);

    int lineCount = std::max(4, static_cast<int>((notesH - 12.0) / 8.0));
    for (int ln = 0; ln < lineCount; ++ln) {
        DocObject rule;
        rule.id = pageId + "-rule-" + std::to_string(ln);
        rule.kind = ObjectKind::Rect;
        rule.name = "Planner Line";
        rule.bounds = {mmToUm(notesX + 3.0), mmToUm(notesY + 11.0 + ln * 8.0),
                       mmToUm(notesW - 6.0), mmToUm(0.2)};
        rule.fill = rgbColor(226, 232, 240);
        rule.zOrder = 5;
        page.objects.push_back(rule);
    }

    DocObject notesLbl;
    notesLbl.id = pageId + "-notes-lbl";
    notesLbl.kind = ObjectKind::Text;
    notesLbl.name = "Notes Header";
    notesLbl.text = "NOTES / APPOINTMENTS";
    notesLbl.bounds = {mmToUm(notesX + 3.0), mmToUm(notesY + 2.0), mmToUm(notesW - 6.0), mmToUm(6.0)};
    notesLbl.fill = accent;
    notesLbl.metadata["fontBold"] = "1";
    notesLbl.zOrder = 10;
    page.objects.push_back(notesLbl);

    addWireOHoles(page, wMm, isLandscape ? 5.5 : 6.0, isLandscape ? 16 : 20);
    return page;
}

void buildAnnualPdfMatchedLayout(
    LayoutCtx& ctx,
    const TemplateInfo& tpl,
    int startYear,
    const std::string& companyName,
    const std::string& contactLine,
    const Color& accent
) {
    const std::string yrStr = std::to_string(startYear);
    const std::string& id = tpl.id;

    if (id == "dc-single-mount-institute") {
        // ILDS Nursing Institute (19x29 in)
        ctx.fullBg("#FFFFFF", 0);
        ctx.image("photo-tl", "Top-Left Group Photo", 1.5, 1.0, 47.5, 9.2, 5).metadata["clipShape"] = "slant-right";
        ctx.image("photo-bl", "Bottom-Left Event Photo", 1.5, 11.0, 47.5, 9.2, 5).metadata["clipShape"] = "slant-right";
        ctx.image("photo-r", "Right Feature Photo", 50.5, 1.0, 48.0, 19.2, 5).metadata["clipShape"] = "slant-left";
        ctx.rect("brand-band", "Dark Green Brand Band", 0, 21.0, 100, 5.5, hexRgb("#1B3B2B"), 2, true);
        ctx.text("year-title", "Year Heading", yrStr + " CALENDAR", 2.5, 22.0, 42.0, 3.8, hexRgb("#FDE68A"), "left", true, false, 0.0, 12);
        ctx.image("logo-center", "Institute Logo Badge", 46.0, 20.4, 9.8, 6.7, 10, true);
        ctx.text("company", "Institute Name", companyName, 58.0, 22.0, 39.5, 3.8, rgbColor(255, 255, 255), "right", true, false, 0.0, 12, "company_name");
        ctx.grid("annual-grid", "Annual 12-Month Grid (3×4)", 1.8, 27.5, 96.4, 66.8, hexRgb("#0F2942"), 12, 3, 4, 0, 0, 1, false);
        ctx.rect("footer-bar", "Contact Footer Bar", 0, 95.2, 100, 4.8, hexRgb("#1B3B2B"), 2, true);
        ctx.text("contact", "Contact / Footer", contactLine, 2.5, 96.4, 95.0, 2.6, hexRgb("#FEF3C7"), "center", true, false, 0.0, 12, "contact_line");
        return;
    }

    if (id == "dc-hospital-poster") {
        // SRM Hospital (19.3x28.5 in)
        ctx.fullBg("#FFFFFF", 0);
        ctx.image("logo", "Hospital Circular Logo", 2.8, 2.0, 18.5, 16.5, 6, true);
        ctx.text("company-mtei", "Local Script Heading", "SRM Hospital • Imphal East", 23.0, 2.8, 25.0, 2.0, hexRgb("#0369A1"), "left", false, false, 0.0, 12);
        ctx.text("company", "Hospital Name", companyName, 23.0, 5.2, 25.5, 8.2, hexRgb("#1E3A8A"), "left", true, false, 0.0, 12, "company_name");
        ctx.text("tagline", "Hospital Tagline", "Compassionate Care.\nTrusted Healthcare.", 23.0, 14.0, 25.5, 4.8, hexRgb("#0F766E"), "left", false, true, 0.0, 12);
        ctx.image("hero-building", "Hero Building Photo", 49.5, 0.0, 50.5, 20.0, 5).metadata["clipShape"] = "slant-left";
        ctx.rect("div-navy", "Header Divider Navy", 0, 20.2, 65.0, 1.8, hexRgb("#0F766E"), 3, true).metadata["shapeVariant"] = "wave-bottom";
        ctx.rect("div-teal", "Header Divider Teal", 65.0, 20.2, 35.0, 1.8, hexRgb("#1E3A8A"), 3, true);

        static constexpr const char* kDepts[7] = {
            "Medicine", "Surgery", "Orthopaedics", "Obstetrics", "Paediatrics", "Dermatology", "Neuro Medicine"
        };
        double slotW = 94.0 / 7.0;
        for (int d = 0; d < 7; ++d) {
            double dx = 3.0 + d * slotW;
            ctx.ellipse("dept-ico-" + std::to_string(d), std::string(kDepts[d]) + " Icon",
                        dx + slotW * 0.25, 22.9, slotW * 0.50, 3.0, hexRgb("#E0F2FE"), 6, "#0284C7", 0.35);
            ctx.text("dept-lbl-" + std::to_string(d), std::string(kDepts[d]) + " Label", kDepts[d],
                     dx + 0.4, 26.2, slotW - 0.8, 1.8, hexRgb("#1E293B"), "center", true, false, 0.0, 12);
        }
        ctx.rect("year-pill", "Year Banner Pill", 31.0, 28.6, 38.0, 2.9, hexRgb("#DC2626"), 5, false, 2.5);
        ctx.text("year-txt", "Calendar Year", "Calendar " + yrStr, 31.5, 29.0, 37.0, 2.2, rgbColor(255, 255, 255), "center", true, false, 0.0, 12);
        ctx.grid("annual-grid", "Annual 12-Month Grid (3×4)", 1.8, 32.2, 96.4, 61.8, hexRgb("#0F766E"), 12, 3, 4, 0, 0, 1, true);
        ctx.rect("footer-bar", "Navy Footer Bar", 0, 94.8, 100, 5.2, hexRgb("#1E3A8A"), 2, true);
        ctx.text("contact", "Contact / Footer", contactLine, 2.5, 96.2, 95.0, 2.6, rgbColor(255, 255, 255), "center", true, false, 0.0, 12, "contact_line");
        return;
    }

    if (id == "dc-college-club-poster") {
        // UESI Inter-Collegiate (19.3x28.7 in)
        ctx.fullBg("#F4F7E6", 0);
        ctx.image("logo", "Org Emblem", 2.5, 1.3, 6.5, 4.6, 6, true);
        ctx.text("company", "Organization Name", companyName, 10.0, 1.7, 87.0, 3.9, hexRgb("#1E3A8A"), "center", true, false, 0.0, 12, "company_name");
        ctx.text("vision", "Vision Statement", "VISION STATEMENT\nTransformed students impacting campuses and society.",
                 3.0, 6.4, 45.0, 6.2, hexRgb("#1E293B"), "center", false, false, 0.0, 12);
        ctx.text("mission", "Mission Statement", "MISSION STATEMENT\nNurturing student leaders to serve institutions and community.",
                 52.0, 6.4, 45.0, 6.2, hexRgb("#1E293B"), "center", false, false, 0.0, 12);
        ctx.image("hero-group", "Full-Width Group Hero Photo", 0.0, 20.5, 100.0, 27.5, 5);
        double tw = 14.8;
        double gap = (96.0 - 6.0 * tw) / 5.0;
        for (int k = 0; k < 6; ++k) {
            ctx.image("thumb-" + std::to_string(k), "Event Thumb " + std::to_string(k + 1),
                      2.0 + k * (tw + gap), 13.8, tw, 9.6, 9);
        }
        auto& yrOv = ctx.text("year-overlay", "Year Overlay", yrStr + " Calendar", 20.0, 42.6, 60.0, 4.8, rgbColor(255, 255, 255), "center", true, false, 0.0, 13);
        yrOv.metadata["textShadowColor"] = "#0F172A";
        yrOv.metadata["textShadowOffsetMm"] = "1.0";
        ctx.text("theme-motto", "Theme Motto", "Theme: Purpose, Integrity & Service",
                 4.0, 48.7, 92.0, 3.1, hexRgb("#364B1C"), "center", true, true, 0.0, 12);
        ctx.grid("annual-grid", "Annual 12-Month Grid (4×3)", 2.0, 52.6, 96.0, 36.8, hexRgb("#4D6B2A"), 12, 4, 3, 0, 0, 1, false);
        ctx.legend("cover-holidays", "HOLIDAY LIST " + yrStr, 0.0, 90.2, 100.0, 9.8, hexRgb("#364B1C"), "multicolumn");
        return;
    }

    if (id == "demy-training-poster") {
        // Future Tech Computer Training Institute (17x22 in)
        ctx.fullBg("#FFFFFF", 0);
        ctx.image("logo-l", "Left Affiliation Logo", 3.0, 1.5, 17.0, 7.2, 6);
        ctx.image("logo-c", "Center Institute Crest", 44.0, 1.2, 12.0, 8.2, 6, true);
        ctx.image("logo-r", "Right Partner Logo", 80.0, 1.5, 17.0, 7.2, 6);
        ctx.text("company", "Institute Name", companyName, 3.0, 10.2, 94.0, 5.2, hexRgb("#1E3A8A"), "center", true, false, 0.0, 12, "company_name");
        ctx.text("affil", "Affiliation Line", "Affiliated Institute of Information Technology & Academics",
                 5.0, 15.8, 90.0, 2.4, hexRgb("#0F766E"), "center", false, true, 0.0, 12);
        ctx.rect("course-banner", "Courses Pill Banner", 4.5, 19.0, 91.0, 3.2, hexRgb("#991B1B"), 4, false, 2.0);
        ctx.text("course-banner-txt", "Academic Banner Text", "ACADEMIC COURSES: Class IX–XII • Computer & Skill Programs",
                 5.5, 19.6, 89.0, 2.1, rgbColor(255, 255, 255), "center", true, false, 0.0, 12);

        ctx.legend("courses-card", "COURSE OFFERS", 2.0, 23.4, 19.2, 25.4, hexRgb("#991B1B"), "advisory",
                   "CCC (3 months)\nDCA (6 months)\nADCA (1 year)\nPGDCA (1 year)\nTally + GST\nMultimedia & DTP\nSpoken English\nTrading Basics");
        ctx.image("photo-mid-top", "Wide Event Photo 1", 22.5, 23.4, 49.0, 10.6, 5);
        ctx.image("photo-mid-bot", "Wide Lab Photo 2", 22.5, 34.8, 49.0, 10.2, 5);
        ctx.text("year-txt", "Calendar Year", "Calendar " + yrStr, 25.0, 45.4, 44.0, 3.4, hexRgb("#0F766E"), "center", true, true, 0.0, 12);
        ctx.image("photo-right-tall", "Right Tall Feature Photo", 73.0, 23.4, 25.0, 25.4, 5);

        ctx.grid("annual-grid", "Annual 12-Month Grid (4×3)", 1.6, 49.8, 96.8, 45.6, hexRgb("#B91C1C"), 12, 4, 3, 0, 0, 1, false, "#FDE047");
        ctx.text("contact", "Contact / Footer", contactLine, 2.0, 96.2, 96.0, 2.8, hexRgb("#0F172A"), "center", true, false, 0.0, 12, "contact_line");
        return;
    }

    if (id == "annual-a3-grid") {
        // EDC Diagnostic Style (A3)
        ctx.fullBg("#FFFFFF", 0);
        ctx.image("logo", "Circular Organization Logo", 2.5, 1.5, 16.5, 12.2, 6, true);
        ctx.text("company", "Organization Name", companyName, 20.8, 2.0, 39.5, 7.6, hexRgb("#1E3A8A"), "left", true, false, 0.0, 12, "company_name");
        ctx.text("addr", "Short Location", contactLine, 20.8, 10.2, 39.5, 3.5, hexRgb("#334155"), "left", false, false, 0.0, 12, "contact_line");
        ctx.image("photo-top-r", "Right Lab / Feature Photo", 62.0, 1.0, 36.2, 13.4, 5);
        ctx.text("slogan", "Brand Slogan", "YOUR HEALTH, OUR COMMITMENT", 2.5, 15.6, 56.0, 2.8, hexRgb("#1E3A8A"), "left", true, false, 0.0, 12);
        ctx.rect("year-pill", "Navy Year Pill", 62.0, 14.8, 36.2, 4.2, hexRgb("#1E3A8A"), 4, false, 2.2);
        ctx.text("year-txt", "Year Label", yrStr + " CALENDAR", 63.0, 15.5, 34.2, 2.9, rgbColor(255, 255, 255), "center", true, false, 0.0, 12);
        ctx.grid("annual-grid", "Annual 12-Month Grid (3×4)", 1.8, 19.8, 96.4, 72.8, hexRgb("#1D4ED8"), 12, 3, 4, 0, 0, 1, true);
        ctx.rect("footer-bar", "Navy Footer Bar", 0, 93.4, 100, 6.6, hexRgb("#1E3A8A"), 2, true);
        ctx.text("footer-txt", "Footer Text", contactLine, 3.0, 95.2, 94.0, 3.0, rgbColor(255, 255, 255), "center", true, false, 0.0, 12);
        return;
    }

    if (id == "annual-20x30-poster") {
        // Imphal Hospital Max-Grid (19.4x29 in)
        ctx.fullBg("#FFFFFF", 0);
        ctx.image("logo", "Circular Crest Logo", 2.8, 1.2, 17.0, 11.2, 6, true);
        ctx.text("company", "Institution Name", companyName, 21.8, 2.2, 74.5, 6.5, hexRgb("#312E81"), "left", true, false, 0.0, 12, "company_name");
        ctx.text("addr", "Address & Registration", contactLine, 21.8, 9.0, 74.5, 2.3, hexRgb("#334155"), "left", false, false, 0.0, 12, "contact_line");
        ctx.text("year-txt", "Calendar Year", "CALENDAR " + yrStr, 25.0, 11.6, 50.0, 2.8, hexRgb("#9D174D"), "center", true, false, 0.0, 12);
        ctx.grid("annual-grid", "Annual 12-Month Grid (3×4)", 1.8, 15.0, 96.4, 81.2, hexRgb("#4338CA"), 12, 3, 4, 0, 0, 1, false);
        ctx.rect("footer-bar", "Compact Footer Bar", 0, 96.8, 100, 3.2, hexRgb("#312E81"), 2, true);
        ctx.text("footer-txt", "Footer Contact", contactLine, 2.5, 97.4, 95.0, 2.0, rgbColor(255, 255, 255), "center", true, false, 0.0, 12);
        return;
    }

    if (id == "dc-fullbleed-hero-4x3") {
        // Haowe Bakery (19.3x28.7 in)
        ctx.fullBg("#F8FAFC", 0);
        ctx.image("hero-full", "Full-Bleed Hero Photo", 0.0, 0.0, 100.0, 54.5, 3);
        ctx.image("logo-float", "Floating Circular Brand Logo", 3.0, 2.0, 16.0, 11.0, 10, true);
        ctx.rect("ribbon-yr", "Year Ribbon Banner", 60.0, 49.5, 40.0, 5.0, hexRgb("#EA580C"), 8, true).metadata["shapeVariant"] = "ribbon-right";
        auto& yrTxt = ctx.text("year-txt", "Calendar Year", "Calendar " + yrStr, 61.5, 50.4, 36.5, 3.4, rgbColor(255, 255, 255), "center", true, true, 0.0, 12);
        yrTxt.metadata["textShadowColor"] = "#7C2D12";
        yrTxt.metadata["textShadowOffsetMm"] = "0.7";
        ctx.text("tagline", "Brand Tagline", "Taste Matters", 10.0, 55.2, 80.0, 3.2, hexRgb("#0F172A"), "center", true, false, 0.0, 12);
        ctx.text("branch-l", "Branch 1 Address", "Main Branch • " + contactLine, 3.0, 59.0, 45.0, 2.3, hexRgb("#334155"), "center", false, false, 0.0, 12);
        ctx.text("branch-r", "Branch 2 Address", "City Branch • Open Daily", 52.0, 59.0, 45.0, 2.3, hexRgb("#334155"), "center", false, false, 0.0, 12);
        ctx.grid("annual-grid", "Annual 12-Month Grid (4×3)", 1.8, 62.2, 96.4, 34.4, hexRgb("#EA580C"), 12, 4, 3, 0, 0, 1, true);
        ctx.text("contact", "Website Footer", contactLine, 10.0, 97.2, 80.0, 2.2, hexRgb("#EA580C"), "center", true, false, 0.0, 12, "contact_line");
        return;
    }

    if (id == "dc-hospital-collage-4x3") {
        // Shaibo Hospital (19.3x29 in)
        ctx.fullBg("#FFFFFF", 0);
        ctx.rect("top-sky", "Sky Blue Header Band", 0, 0, 100, 12.5, hexRgb("#E0F2FE"), 1, true);
        ctx.image("logo", "Hospital Circular Logo", 2.8, 1.4, 15.8, 10.0, 6, true);
        ctx.text("company", "Hospital Name", companyName, 20.5, 2.2, 38.0, 8.2, hexRgb("#1E3A8A"), "left", true, false, 0.0, 12, "company_name");
        ctx.text("cal-word", "Calendar Word", "Calendar", 63.0, 1.8, 32.0, 3.8, hexRgb("#DC2626"), "center", true, false, 0.0, 12);
        ctx.rect("year-pill", "Red Year Pill", 63.0, 6.2, 32.0, 4.6, hexRgb("#DC2626"), 5, false, 3.0);
        ctx.text("year-txt", "Year", yrStr, 63.5, 6.8, 31.0, 3.5, rgbColor(255, 255, 255), "center", true, false, 0.0, 12);

        ctx.image("photo-hero-l", "Left Building Hero", 0.5, 13.0, 47.5, 36.0, 5).metadata["clipShape"] = "slant-right";
        ctx.image("photo-bl", "Bottom-Left Facility", 0.5, 50.2, 47.5, 14.8, 5);
        ctx.image("photo-r1", "Right Facility 1 (ICU)", 50.0, 14.2, 49.5, 16.8, 5).metadata["clipShape"] = "slant-left";
        ctx.image("photo-r2", "Right Facility 2 (Diagnostics)", 50.0, 32.2, 49.5, 16.8, 5).metadata["clipShape"] = "slant-left";
        ctx.image("photo-r3", "Right Facility 3 (OPD)", 50.0, 50.2, 49.5, 14.8, 5).metadata["clipShape"] = "slant-left";
        ctx.image("photo-overlap", "Center Feature (OT)", 18.0, 36.5, 38.0, 15.5, 9).metadata["clipShape"] = "chevron";

        ctx.grid("annual-grid", "Annual 12-Month Grid (4×3)", 1.6, 66.0, 96.8, 28.4, hexRgb("#0284C7"), 12, 4, 3, 0, 0, 1, false);
        ctx.rect("footer-bar", "Navy Footer Bar", 0, 95.0, 100, 5.0, hexRgb("#0F172A"), 2, true);
        ctx.text("contact", "Contact / Social Footer", contactLine, 2.5, 96.2, 95.0, 2.6, rgbColor(255, 255, 255), "center", true, false, 0.0, 12, "contact_line");
        return;
    }

    if (id == "dc-coaching-group-4x3") {
        // NEET-CHEM Coaching (19.3x29 in)
        ctx.fullBg("#FFFFFF", 0);
        ctx.image("logo", "Circular Brand Logo", 2.0, 1.5, 16.0, 10.6, 6, true);
        ctx.rect("tag-pill", "Red Tagline Pill", 2.0, 12.6, 20.5, 3.8, hexRgb("#E11D48"), 4, false, 2.0);
        ctx.text("tag-txt", "Tagline Text", "COACHING FOR\nEXCELLENCE", 2.6, 12.9, 19.3, 3.2, rgbColor(255, 255, 255), "center", true, false, 0.0, 12);
        ctx.text("company", "Academy Title", companyName, 24.5, 2.4, 59.0, 10.0, hexRgb("#0369A1"), "center", true, false, 0.0, 12, "company_name");
        ctx.image("qr-slot", "QR Code Slot", 85.5, 1.8, 12.0, 8.8, 6);
        ctx.text("qr-lbl", "QR Caption", "Scan for info", 85.0, 11.0, 13.0, 1.8, hexRgb("#334155"), "center", false, false, 0.0, 12);

        ctx.rect("ach-banner", "Achievement Banner", 16.0, 17.5, 68.0, 2.4, hexRgb("#0F766E"), 4, false, 1.8);
        ctx.text("ach-txt", "Achievement Text", "SELECTED CANDIDATES & TOP ACHIEVERS", 17.0, 17.8, 66.0, 1.8, rgbColor(255, 255, 255), "center", true, false, 0.0, 12);
        ctx.image("hero-group", "Full-Width Group Photo", 0.0, 20.0, 100.0, 25.5, 5);
        ctx.rect("year-pill", "Teal Year Pill", 31.0, 44.2, 38.0, 4.2, hexRgb("#0F766E"), 9, false, 3.0);
        ctx.text("year-txt", "Calendar Year", "Calendar " + yrStr, 32.0, 44.8, 36.0, 3.1, hexRgb("#FEF08A"), "center", true, true, 0.0, 12);

        ctx.grid("annual-grid", "Annual 12-Month Grid (4×3)", 1.6, 49.5, 96.8, 46.8, hexRgb("#0F766E"), 12, 4, 3, 0, 0, 1, true);
        ctx.rect("footer-bar", "Dark Teal Footer", 0, 96.9, 100, 3.1, hexRgb("#134E4A"), 2, true);
        ctx.text("contact", "Address Footer", contactLine, 2.5, 97.4, 95.0, 2.1, rgbColor(255, 255, 255), "center", true, false, 0.0, 12, "contact_line");
        return;
    }

    if (id == "dc-college-sidebar-3x4") {
        // Kha Manipur College (19.4x29 in)
        ctx.fullBg("#FFFFFF", 0);
        ctx.image("hero-campus", "Campus Building Hero", 0.0, 0.0, 100.0, 24.5, 2);
        ctx.image("logo", "Circular College Crest", 2.0, 1.8, 13.0, 9.0, 10, true);
        ctx.text("company", "College Name", companyName, 16.5, 2.8, 80.5, 5.2, hexRgb("#DC2626"), "center", true, false, 0.0, 12, "company_name");
        ctx.text("affil", "Accreditation / Subtitle", "NAAC Accredited • Affiliated to University", 16.5, 8.2, 80.5, 2.5, hexRgb("#1E3A8A"), "center", true, false, 0.0, 12);

        // Left amber sidebar (1.5% - 18.5%)
        ctx.legend("cover-holidays", "HOLIDAYS " + yrStr, 1.5, 25.5, 17.0, 49.8, hexRgb("#D97706"), "advisory",
                   "JAN: 01 New Year\n26 Republic Day\nMAR: Yaoshang\n26 Good Friday\nAPR: Cheiraoba\n23 Khongjom Day\nAUG: 13 Patriots'\n15 Independence\nOCT: Gandhi Jayanti\n29 Diwali\nDEC: 25 Christmas");
        ctx.image("side-photo-1", "Sidebar Event Photo 1", 1.5, 76.5, 17.0, 8.0, 5);
        ctx.image("side-photo-2", "Sidebar Event Photo 2", 1.5, 85.5, 17.0, 8.0, 5);
        ctx.rect("side-contact-bg", "Sidebar Contact Pill", 1.5, 94.3, 17.0, 4.7, hexRgb("#1E1B4B"), 4, false, 1.5);
        ctx.text("contact", "Contact Footer", contactLine, 2.0, 95.1, 16.0, 3.2, rgbColor(255, 255, 255), "center", false, false, 0.0, 12, "contact_line");

        // Right collage + 3x4 grid (20% - 98.5%)
        ctx.image("col-tl", "Collage Top-Left", 20.0, 25.5, 25.0, 10.6, 5);
        ctx.image("col-bl", "Collage Bottom-Left", 20.0, 37.2, 25.0, 10.6, 5);
        ctx.image("col-r", "Collage Wide Right", 46.5, 25.5, 37.5, 16.5, 5);
        ctx.text("year-txt", "Year Display", yrStr + " CALENDAR", 70.5, 42.6, 27.5, 5.0, hexRgb("#0F172A"), "right", true, false, 0.0, 12);
        ctx.grid("annual-grid", "Annual 12-Month Grid (3×4)", 20.0, 49.2, 78.5, 49.4, hexRgb("#D97706"), 12, 3, 4, 0, 0, 1, true);
        return;
    }

    if (id == "demy-clinic-profile-3x4") {
        // NET Multi Speciality Hospital (17.4x24.5 in)
        ctx.fullBg("#ECFDF5", 0);
        ctx.image("logo", "Clinic Logo", 2.5, 1.5, 13.5, 8.8, 6, true);
        ctx.text("company", "Hospital Name", companyName, 17.5, 2.2, 64.5, 6.2, hexRgb("#DC2626"), "center", true, false, 0.0, 12, "company_name");
        ctx.text("sub", "Specialty Subtitle", "Multi Speciality Hospital • Emergency & Trauma Care",
                 17.5, 8.8, 64.5, 3.0, hexRgb("#1E3A8A"), "center", true, false, 0.0, 12);
        ctx.text("addr-top", "Top Address", contactLine, 17.5, 12.2, 64.5, 2.4, hexRgb("#0F172A"), "center", false, false, 0.0, 12);
        ctx.rect("badge-24h", "24 Hour Badge", 83.2, 2.2, 14.0, 6.5, hexRgb("#DC2626"), 5, false, 2.0);
        ctx.text("badge-24h-t", "24H Text", "24 HOUR\nSERVICE", 83.6, 2.9, 13.2, 5.2, rgbColor(255, 255, 255), "center", true, false, 0.0, 12);

        ctx.legend("specialties", "SPECIALISED ON", 2.5, 17.6, 31.5, 15.6, hexRgb("#059669"), "advisory",
                   "B.P. Stroke Care\nTrauma & Accident\nNeuro & Spine\nOrthopaedics\nEmergency ICU");
        ctx.text("year-txt", "Year Label", "Year " + yrStr, 2.5, 34.0, 31.5, 4.8, hexRgb("#DC2626"), "center", true, false, 0.0, 12);

        ctx.image("portrait", "Director Circular Portrait", 38.0, 17.6, 24.0, 16.5, 6, true);
        ctx.text("doc-name", "Director Name & Credentials", "Managing Director\nMS / M.Ch. Specialist",
                 35.5, 34.6, 29.0, 4.4, hexRgb("#0F172A"), "center", true, false, 0.0, 12);

        ctx.legend("warning-signs", "SERVICES & WARNING SIGNS", 66.0, 17.6, 31.5, 21.2, hexRgb("#059669"), "advisory",
                   "Headache / Vision Loss\nSlurring of Speech\nWeakness of Limb\nSudden Loss of Balance\n24×7 Ambulance & Lab");

        ctx.grid("annual-grid", "Annual 12-Month Grid (3×4)", 1.8, 39.8, 96.4, 56.6, hexRgb("#991B1B"), 12, 3, 4, 0, 0, 1, true);
        ctx.text("contact", "Contact Footer", contactLine, 2.5, 97.1, 95.0, 2.3, hexRgb("#059669"), "center", true, false, 0.0, 12, "contact_line");
        return;
    }

    if (id == "dc-flanking-center-panel") {
        // MPP Flanking 6+6 Center Showcase (19.5x29.5 in)
        ctx.fullBg("#F8FAFC", 0);
        ctx.image("top-map-l", "Left Map / Emblem Photo", 2.0, 1.5, 27.0, 21.5, 5);
        ctx.text("company", "Organization Name", companyName, 30.2, 2.2, 39.6, 6.2, hexRgb("#1E3A8A"), "center", true, false, 0.0, 12, "company_name");
        ctx.image("top-emblem-c", "Center Symbol / Logo", 38.0, 9.2, 24.0, 13.8, 6);
        ctx.image("top-flag-r", "Right Banner / Flag Photo", 71.0, 1.5, 27.0, 21.5, 5);

        // Left 1x6 odd months (Jan, Mar, May, Jul, Sep, Nov)
        ctx.grid("grid-odd", "Left 6 Months (Odd 1×6)", 1.5, 24.5, 30.0, 71.6, hexRgb("#1E3A8A"), 6, 1, 6, 0, 0, 2, false);

        // Center showcase column (33% - 67%)
        ctx.text("year-txt", "Calendar Year", "Calendar\n" + yrStr, 33.5, 24.5, 33.0, 6.8, hexRgb("#DC2626"), "center", true, true, 0.0, 12);
        ctx.image("ctr-photo-l", "Center Feature Photo 1", 33.0, 31.8, 16.3, 15.2, 5);
        ctx.image("ctr-photo-r", "Center Feature Photo 2", 50.7, 31.8, 16.3, 15.2, 5);
        ctx.legend("ctr-leaders", "KEY OFFICE BEARERS", 33.0, 48.0, 34.0, 13.2, hexRgb("#991B1B"), "advisory",
                   "1. Founding President\n2. General Secretary\n3. Treasurer\n4. Advisory Committee");
        ctx.legend("cover-holidays", "HOLIDAYS LIST " + yrStr, 33.0, 62.0, 34.0, 14.0, hexRgb("#991B1B"), "table");
        ctx.legend("ctr-dates", "IMPORTANT DATES", 33.0, 76.8, 34.0, 19.2, hexRgb("#1E3A8A"), "advisory",
                   "24 Feb — Annual Meet\n06 Apr — Youth Day\n23 Apr — Khongjom Day\n13 Aug — Patriots' Day\n12 Dec — Nupi Lal Day\n26 Dec — Foundation Day");

        // Right 1x6 even months (Feb, Apr, Jun, Aug, Oct, Dec)
        ctx.grid("grid-even", "Right 6 Months (Even 1×6)", 68.5, 24.5, 30.0, 71.6, hexRgb("#1E3A8A"), 6, 1, 6, 1, 0, 2, false);

        ctx.rect("footer-bar", "Solid Red Footer Bar", 0, 96.8, 100, 3.2, hexRgb("#DC2626"), 2, true);
        ctx.text("contact", "Address Footer", contactLine, 2.5, 97.4, 95.0, 2.1, rgbColor(255, 255, 255), "center", true, false, 0.0, 12, "contact_line");
        return;
    }

    if (id == "demy-cultural-split-gallery") {
        // Chakpa Andro Cultural Split 2x3 + Gallery (17x22 in)
        ctx.fullBg("#FFFFFF", 0);
        ctx.text("company", "Cultural Association Name", companyName + " " + yrStr,
                 2.5, 1.5, 95.0, 5.2, hexRgb("#15803D"), "center", true, false, 0.0, 12, "company_name");
        ctx.image("emb-l", "Left Cultural Emblem", 20.0, 7.6, 10.0, 8.8, 6);
        ctx.text("assoc-info", "Registration & Location", contactLine,
                 31.5, 8.0, 36.5, 7.8, hexRgb("#991B1B"), "center", true, false, 0.0, 12, "contact_line");
        ctx.image("emb-r", "Right Cultural Emblem", 69.0, 7.6, 9.0, 8.8, 6);
        ctx.rect("callout-box", "Framed Callout", 79.2, 7.8, 18.8, 8.2, hexRgb("#FEF2F2"), 4, false, 2.0, "#991B1B", 0.35);
        ctx.text("callout-txt", "Callout Motto", "Heritage &\nCulture", 79.8, 9.2, 17.6, 5.4, hexRgb("#991B1B"), "center", true, false, 0.0, 12);

        // Left 2x3 (Jan-Jun), Center 4 stacked photos, Right 2x3 (Jul-Dec)
        ctx.grid("grid-h1", "First Half 2×3 (Jan–Jun)", 1.5, 17.8, 39.0, 42.6, hexRgb("#0F766E"), 6, 2, 3, 0, 0, 1, true);
        ctx.image("mid-p1", "Center Photo 1", 41.8, 17.8, 16.4, 9.4, 5);
        ctx.image("mid-p2", "Center Portrait", 41.8, 28.2, 16.4, 11.2, 5, true);
        ctx.image("mid-p3", "Center Photo 3", 41.8, 40.4, 16.4, 9.4, 5);
        ctx.image("mid-p4", "Center Photo 4", 41.8, 50.8, 16.4, 9.6, 5);
        ctx.grid("grid-h2", "Second Half 2×3 (Jul–Dec)", 59.5, 17.8, 39.0, 42.6, hexRgb("#0F766E"), 6, 2, 3, 6, 0, 1, true);

        ctx.legend("festival-table", "ANNUAL CULTURAL RITUALS & FESTIVALS", 1.5, 61.2, 97.0, 16.6, hexRgb("#991B1B"), "advisory",
                   "Poinu • Wakching • Phairen — Seasonal observances & village traditions\nLamta • Sajibu • Kalen — Spring festivals, Cheiraoba & Lai Haraoba\nInga • Ingen • Thawan — Monsoon rites & community gatherings\nLangban • Mera • Hiyangei — Harvest thanksgiving & Ningol Chakouba");

        // Bottom gallery: 2 stacked left, wide center, 2x2 right
        ctx.image("gal-l1", "Gallery Left Top", 1.5, 79.0, 26.5, 9.4, 5);
        ctx.image("gal-l2", "Gallery Left Bottom", 1.5, 89.2, 26.5, 9.4, 5);
        ctx.image("gal-ctr", "Gallery Center Group", 29.5, 79.0, 40.0, 19.6, 5);
        ctx.image("gal-r1", "Founder Portrait 1", 71.0, 79.0, 13.0, 9.4, 5, true);
        ctx.image("gal-r2", "Founder Portrait 2", 85.2, 79.0, 13.0, 9.4, 5, true);
        ctx.image("gal-r3", "Advisor Portrait 3", 71.0, 89.2, 13.0, 9.4, 5, true);
        ctx.image("gal-r4", "President Portrait 4", 85.2, 89.2, 13.0, 9.4, 5, true);
        return;
    }

    if (id == "dc-spiritual-schedule-2x6") {
        // Divine Panthou (19.3x28.75 in)
        ctx.fullBg("#FFFFFF", 0);
        ctx.image("hero-top", "Top Hero Artwork", 0.0, 0.0, 100.0, 23.5, 3);
        auto& dpTitle = ctx.text("company", "Title / Organization", companyName, 40.0, 5.2, 56.0, 9.2, hexRgb("#92400E"), "right", true, false, 0.0, 12, "company_name");
        dpTitle.metadata["textStrokeColor"] = "#FFFFFF";
        dpTitle.metadata["textStrokeWidthMm"] = "0.8";
        dpTitle.metadata["textShadowColor"] = "#0F172A";
        dpTitle.metadata["textShadowOffsetMm"] = "0.7";
        ctx.text("sub", "Teachings Subtitle", "TEACHINGS & REFLECTIONS • PEACE & HARMONY", 40.0, 14.8, 56.0, 3.4, hexRgb("#475569"), "right", true, false, 0.0, 12);
        ctx.rect("addr-strip", "Olive Address Strip", 54.0, 19.5, 46.0, 4.0, hexRgb("#4D423A"), 6, true);
        ctx.text("contact", "Address Footer", contactLine, 55.5, 20.5, 42.5, 2.2, rgbColor(255, 255, 255), "right", false, false, 0.0, 12, "contact_line");

        double pw = 23.5;
        for (int k = 0; k < 4; ++k) {
            ctx.image("strip-" + std::to_string(k), "Event Photo " + std::to_string(k + 1),
                      1.5 + k * (pw + 1.0), 24.3, pw, 10.4, 5);
        }

        ctx.legend("thagi-thouram", "ANNUAL SCHEDULE / EVENTS", 1.5, 35.8, 49.5, 62.6, hexRgb("#0EA5E9"), "multicolumn");
        ctx.grid("annual-grid", "Annual 12-Month Grid (2×6)", 52.5, 35.8, 46.0, 62.6, hexRgb("#92400E"), 12, 2, 6, 0, 0, 1, true);
        return;
    }

    if (id == "dc-academy-4photo-3x4") {
        // RUDA Academy (19.1x28.7 in)
        ctx.fullBg("#FFFFFF", 0);
        ctx.rect("top-accent-l", "Green Corner Accent", 0, 0, 22.0, 14.8, hexRgb("#16A34A"), 1, true).metadata["shapeVariant"] = "diagonal-tl";
        ctx.image("logo", "Academy Circular Crest", 2.5, 2.0, 15.0, 10.6, 6, true);
        ctx.text("company", "Academy Name", companyName, 20.0, 3.0, 58.0, 6.2, hexRgb("#991B1B"), "center", true, false, 0.0, 12, "company_name");
        ctx.text("affil", "Affiliation / Location", contactLine, 20.0, 9.8, 58.0, 3.2, hexRgb("#1E293B"), "center", true, false, 0.0, 12, "contact_line");
        ctx.image("badges-r", "House Badges / Crest", 80.0, 3.2, 17.5, 8.2, 6);

        double pw = 23.5;
        for (int k = 0; k < 4; ++k) {
            ctx.image("strip-" + std::to_string(k), "Activity Photo " + std::to_string(k + 1),
                      1.5 + k * (pw + 1.0), 15.4, pw, 12.6, 5);
        }
        auto& rudaYr = ctx.text("year-txt", "Year Display", yrStr + " CALENDAR", 72.0, 24.4, 26.0, 4.2, hexRgb("#DC2626"), "right", true, false, 0.0, 12);
        rudaYr.metadata["textStrokeColor"] = "#FFFFFF";
        rudaYr.metadata["textStrokeWidthMm"] = "0.7";

        ctx.grid("annual-grid", "Annual 12-Month Grid (3×4)", 1.8, 29.4, 96.4, 60.4, hexRgb("#16A34A"), 12, 3, 4, 0, 0, 1, true);
        ctx.legend("cover-holidays", "HOLIDAY LIST " + yrStr, 1.8, 90.8, 96.4, 8.4, hexRgb("#0284C7"), "multicolumn");
        return;
    }

    if (id == "dc-church-journal-3x4") {
        // Sinakeithei Baptist Church Journal (19.4x29 in)
        ctx.fullBg("#FAFCE8", 0);
        ctx.image("logo", "Circular Church Emblem", 2.5, 1.2, 11.5, 8.0, 6, true);
        ctx.text("company", "Organization Name", companyName, 15.5, 1.8, 66.0, 4.6, hexRgb("#15803D"), "center", true, false, 0.0, 12, "company_name");
        ctx.text("sub", "Address & Motto", contactLine, 15.5, 6.6, 66.0, 2.4, hexRgb("#475569"), "center", false, true, 0.0, 12, "contact_line");
        ctx.text("year-txt", "Journal Calendar Year", "JOURNAL\nCALENDAR\n" + yrStr, 83.0, 1.5, 14.5, 7.6, hexRgb("#0F172A"), "right", true, false, 0.0, 12);

        ctx.grid("annual-grid", "Annual 12-Month Grid (3×4)", 1.8, 10.2, 96.4, 71.8, hexRgb("#15803D"), 12, 3, 4, 0, 0, 1, false);
        ctx.legend("cover-holidays", "ANNUAL PROGRAM & EVENTS JOURNAL", 1.8, 82.8, 96.4, 14.0, hexRgb("#15803D"), "multicolumn");
        ctx.rect("footer-bar", "Dark Green Motto Bar", 0, 97.4, 100, 2.6, hexRgb("#14532D"), 2, true);
        ctx.text("footer-txt", "Motto Footer", "Community Fellowship • Annual Calendar " + yrStr,
                 2.5, 97.8, 95.0, 1.8, hexRgb("#FEF08A"), "center", true, false, 0.0, 12);
        return;
    }

    // Fallback generic annual poster
    ctx.fullBg("#FFFFFF", 0);
    ctx.rect("accent", "Header Band", 0, 0, 100, 10, accent, 1, true);
    ctx.text("company", "Company Name", companyName, 4, 3, 92, 5, rgbColor(255, 255, 255), "center", true, false, 0.0, 12, "company_name");
    ctx.image("photo", "Hero Photo", 4, 12, 92, 18, 5);
    ctx.grid("annual-grid", "Annual 12-Month Grid (3×4)", 4, 32, 92, 62, accent, 12, 3, 4, 0, 0, 1, true);
    ctx.text("contact", "Contact / Footer", contactLine, 4, 95.5, 92, 3, hexRgb("#475569"), "center", false, false, 0.0, 12, "contact_line");
}

} // namespace

Document TemplateFactory::createDocument(
    const std::string& templateId,
    const std::string& title,
    int startYear,
    int startMonth,
    int monthCount,
    const std::string& companyName,
    const std::string& contactLine
) {
    PageConfig cfg;
    if (monthCount == 1) cfg.calendarPages = 1;
    else if (monthCount == 2) cfg.calendarPages = 2;
    else if (monthCount == 3) cfg.calendarPages = 3;
    else if (monthCount == 4) cfg.calendarPages = 4;
    else if (monthCount == 6) cfg.calendarPages = 6;
    else cfg.calendarPages = std::max(1, monthCount);
    return createDocumentWithConfig(templateId, title, startYear, startMonth, cfg, companyName, contactLine);
}

Document TemplateFactory::createDocumentWithConfig(
    const std::string& templateId,
    const std::string& title,
    int startYear,
    int startMonth,
    const PageConfig& config,
    const std::string& companyName,
    const std::string& contactLine
) {
    auto list = builtInTemplates();
    TemplateInfo tpl = list.front();
    for (const auto& t : list) {
        if (t.id == templateId) { tpl = t; break; }
    }

    Document doc;
    doc.documentId = templateId + "-" + std::to_string(startYear);
    doc.title = title.empty() ? (tpl.name + " " + std::to_string(startYear)) : title;
    doc.productType = tpl.type;

    Color accent = hexToCmykApprox(tpl.accentHex);
    double wMm = umToMm(tpl.trimWidthUm);
    double hMm = umToMm(tpl.trimHeightUm);
    double safeMm = umToMm(tpl.safeUm);
    double bleedMm = umToMm(tpl.bleedUm);
    bool isLandscape = wMm > hMm;

    int calPages = std::max(1, config.calendarPages);
    int monthsPerSheet = (calPages == 1) ? 12
                       : (calPages == 2) ? 6
                       : (calPages == 3) ? 4
                       : (calPages == 4) ? 3
                       : (calPages == 6) ? 2 : 1;

    if (config.includeCover) {
        doc.pages.push_back(makeFrontCoverPage(tpl, doc.title, startYear, companyName, contactLine, accent));
    }

    int y = startYear;
    int m = startMonth;
    for (int i = 0; i < calPages; ++i) {
        std::ostringstream keyOss;
        keyOss << y << '-' << (m < 10 ? "0" : "") << m;
        std::string key = keyOss.str();

        Page page;
        page.id = "page-" + key;
        page.name = key;
        page.role = "month";
        page.boxes.trimBox = {0, 0, tpl.trimWidthUm, tpl.trimHeightUm};
        page.boxes.bleedUm = tpl.bleedUm;
        page.boxes.safeUm = tpl.safeUm;
        page.boxes.bindingClearanceUm = mmToUm(isLandscape ? 11.0 : 14.0);
        page.boxes.bindingEdge = "top";
        LayoutCtx ctx{page, wMm, hMm, bleedMm};

        if (tpl.type == ProductType::Annual && calPages == 1) {
            buildAnnualPdfMatchedLayout(ctx, tpl, startYear, companyName, contactLine, accent);
        } else if (tpl.id == "wall-monthly-demy-placeholder") {
            // Exact NPCCHH Wall Calendar Layout (npcchh_p-01.png & npcchh_p-02.png)
            ctx.fullBg("#FFFFFF", 0);
            ctx.rect("header-lime", "Lime Header Band", 0, 0, 100, 11.5, hexRgb("#D9F99D"), 1, true);
            ctx.rect("header-rule", "Header Divider", 0, 11.5, 100, 0.5, hexRgb("#14532D"), 2, true);
            ctx.image("logo-left", "Left Circular Emblem", 2.5, 1.5, 9.5, 8.2, 6, true);
            ctx.image("logo-right", "Right Circular Emblem", 88.0, 1.5, 9.5, 8.2, 6, true);
            ctx.text("company", "Organization Title", companyName,
                     13.5, 2.2, 73.0, 7.6, hexRgb("#14532D"), "center", true, false, 0.0, 12, "company_name");

            // Calendar Grid ON TOP
            ctx.grid("grid", "Monthly Calendar Grid", 2.0, 12.2, 96.0, 41.3, hexRgb("#16A34A"),
                     monthsPerSheet, 0, 0, -1, i, 1, true);

            if (i % 2 == 0) {
                // Even index (Jan, Mar, May...): Left Advisory + Right 2 stacked photos
                ctx.legend("advisory-" + key, "Advisory & Public Health Tips",
                           2.5, 55.0, 58.5, 37.5, hexRgb("#15803D"), "advisory",
                           "Avoid high-pollution areas during peak traffic hours.\nAvoid open burning of waste, leaves, or crop residues.\nKeep indoor spaces well-ventilated with clean airflow.\nChildren, elderly, and patients should take extra precautions.\nEat seasonal fruits and vegetables; stay hydrated.\nPlant more trees for a healthier tomorrow.");
                ctx.image("photo-top", "Infographic / Poster Slot", 63.5, 55.0, 34.0, 21.0, 5);
                ctx.image("photo-bot", "Event / Workshop Photo", 63.5, 78.0, 34.0, 14.5, 5);
            } else {
                // Odd index (Feb, Apr, Jun...): Left 2x3 Photo Gallery + Right Key Objectives
                double cw = 29.2, ch = 11.4;
                for (int r = 0; r < 3; ++r) {
                    for (int c = 0; c < 2; ++c) {
                        int n = r * 2 + c + 1;
                        ctx.image("gal-" + std::to_string(n), "Activity Photo " + std::to_string(n),
                                  2.5 + c * (cw + 2.0), 55.0 + r * (ch + 1.6), cw, ch, 5);
                    }
                }
                ctx.legend("objectives-" + key, "Key Objectives & Highlights",
                           65.0, 55.0, 32.5, 37.5, hexRgb("#14532D"), "advisory",
                           "Awareness Generation\nCapacity Building\nPreparedness & Response\nInter-Departmental Synergy\nResearch & Surveillance\nDistrict Action Plans Active");
            }

            // Bottom Footer: Lime left + Pale-blue right badge box
            ctx.rect("footer-lime", "Lime Footer Bar", 0, 93.5, 74.0, 6.5, hexRgb("#A3E635"), 2, true);
            ctx.text("contact", "Footer Organization", contactLine,
                     2.8, 95.3, 68.5, 3.2, hexRgb("#14532D"), "left", true, false, 0.0, 12, "contact_line");
            ctx.rect("footer-badge-bg", "Right Badge Box", 74.0, 93.5, 26.0, 6.5, hexRgb("#E0F2FE"), 2, true);
            ctx.image("footer-badge-logo", "Program Emblem", 75.5, 94.3, 5.5, 4.9, 6, true);
            ctx.text("footer-badge-txt", "Program Label", "Official\nEdition",
                     82.0, 94.6, 16.0, 4.3, hexRgb("#0369A1"), "left", true, false, 0.0, 12);
            addWireOHoles(page, wMm, 5.5, 20);
        } else if (tpl.id == "desk-8x6-tent" || tpl.id == "desk-a5-landscape") {
            // Exact DMU Table Top Month Page (dmu_p-02.png)
            ctx.fullBg("#FFFFFF", 0);
            ctx.rect("corner-accent", "Top-Left Corner Accent", 0, 0, 16.0, 5.0, hexRgb("#991B1B"), 1, true).metadata["shapeVariant"] = "diagonal-tl";
            ctx.image("logo-center", "Centered Logo", 44.0, 3.0, 12.0, 11.0, 6, true);
            ctx.text("company", "University / Company Name", companyName,
                     8.0, 15.0, 84.0, 9.5, hexRgb("#14532D"), "center", true, false, 0.0, 12, "company_name");
            ctx.image("photo", "Hero Photo (Left Half)", 0.5, 26.5, 49.0, 55.5, 5);
            ctx.grid("grid", "Calendar Grid (Right Half)", 51.0, 29.0, 46.5, 50.5, accent,
                     monthsPerSheet, 0, 0, -1, i, 1, false, "#A3E635", "#DC2626");
            ctx.legend("legend-" + key, "Month Holidays", 51.0, 80.2, 46.5, 4.6, accent, "inline");
            ctx.rect("footer-lime", "Lime Footer Band", 0, 85.8, 100.0, 9.2, hexRgb("#84CC16"), 2, true).metadata["shapeVariant"] = "wave-top";
            ctx.text("footer-year", "Footer Year", "Calendar " + std::to_string(y),
                     62.0, 87.2, 35.0, 6.2, hexRgb("#0F172A"), "right", true, true, 0.0, 12);
            ctx.rect("footer-crimson", "Crimson Printer Strip", 0, 95.5, 100.0, 4.5, hexRgb("#991B1B"), 2, true).metadata["shapeVariant"] = "wave-top";
            ctx.text("contact", "Printer / Contact Line", contactLine,
                     2.5, 96.4, 95.0, 2.8, rgbColor(255, 255, 255), "left", false, false, 0.0, 12, "contact_line");
            addWireOHoles(page, wMm, 5.0, 16);
        } else if (tpl.id == "slim-quarterly-bilingual") {
            // Senapati 4-sheet Tall Slim (9.5x19.5 in)
            ctx.fullBg("#FEFCE8", 0);
            ctx.image("logo", "Circular Emblem", 3.0, 1.4, 16.0, 8.8, 6, true);
            ctx.text("company", "Organization Title", companyName, 21.0, 1.6, 75.5, 6.5, hexRgb("#14532D"), "left", true, false, 0.0, 12, "company_name");
            ctx.text("year-txt", "Year Display", "CALENDAR " + std::to_string(y), 58.0, 8.5, 38.5, 3.0, hexRgb("#DC2626"), "right", true, false, 0.0, 12);
            ctx.grid("stacked-grid", "Stacked 3-Month Grid", 2.0, 12.5, 96.0, 85.0, hexRgb("#14532D"),
                     monthsPerSheet, 1, std::min(3, monthsPerSheet), -1, i, 1, false);
            addWireOHoles(page, wMm, 3.0, 12);
        } else if (tpl.id == "slim-3sheet-almanac") {
            // Beikul 3-sheet Panjika Almanac (9.7x19.5 in)
            ctx.fullBg("#FFFFFF", 0);
            ctx.text("company-sub", "Top Subtitle", "Traditional Panjika & Bilingual Almanac",
                     2.5, 1.2, 95.0, 2.0, hexRgb("#334155"), "center", false, false, 0.0, 12);
            ctx.text("company", "Company Title", companyName,
                     2.5, 3.5, 95.0, 5.0, hexRgb("#DB2777"), "center", true, false, 0.0, 12, "company_name");
            ctx.text("contact", "Dealer / Address", contactLine,
                     2.5, 8.9, 95.0, 2.2, hexRgb("#15803D"), "center", true, false, 0.0, 12, "contact_line");

            // Left Almanac Sidebar (2.5% - 35%)
            ctx.text("year-big", "Big Year", std::to_string(y), 2.5, 12.0, 32.5, 5.5, hexRgb("#0F172A"), "center", true, false, 0.0, 12);
            ctx.rect("price-pill", "Price Pill", 6.5, 18.0, 24.5, 2.6, hexRgb("#DB2777"), 4, false, 1.6);
            ctx.text("price-txt", "Price Label", "ALMANAC EDITION", 7.0, 18.4, 23.5, 1.8, rgbColor(255, 255, 255), "center", true, false, 0.0, 12);
            ctx.legend("almanac-" + key, "Panjika / Rashifal Notes", 2.5, 21.5, 32.5, 75.8, hexRgb("#1E293B"), "advisory",
                       "Auspicious Days\nLunar Tithi & Nakshatra\nTatnaba Numit\nThashi & Purnima Times\nEkadashi Fasting\nFestival Observances\nHoroscope Summary\nEditorial Committee");

            // Right Stacked 1x4 Grid (37.5% - 97.5%)
            ctx.grid("stacked-grid", "Stacked 4-Month Grid", 37.5, 12.0, 60.0, 85.4, hexRgb("#1E293B"),
                     monthsPerSheet, 1, std::min(4, monthsPerSheet), -1, i, 1, false, "", "#EC4899");
            addWireOHoles(page, wMm, 3.0, 12);
        } else if (tpl.type == ProductType::Quarterly) {
            // Standard Quarterly A3 Panel (1x3 stacked)
            ctx.fullBg("#FFFFFF", 0);
            ctx.rect("accent", "Header Accent Band", 0, 0, 100, 7.2, accent, 1, true);
            ctx.text("company", "Company Name", companyName, 4.0, 3.0, 92.0, 3.2, rgbColor(255, 255, 255), "left", true, false, 0.0, 12, "company_name");
            ctx.grid("stacked-grid", "Quarterly Stacked Grid", 3.0, 8.8, 94.0, 85.0, accent,
                     monthsPerSheet, (monthsPerSheet >= 6 ? 2 : 1), (monthsPerSheet >= 6 ? (monthsPerSheet + 1) / 2 : monthsPerSheet),
                     -1, i, 1, true);
            ctx.text("contact", "Contact / Footer", contactLine, 3.0, 95.0, 94.0, 3.0, hexRgb("#475569"), "center", false, false, 0.0, 12, "contact_line");
            addWireOHoles(page, wMm, 5.5, 20);
        } else if (isLandscape) {
            // Generic landscape fallback (e.g. desk-10x5-slim)
            double topY = 23.0;
            double contentH = hMm - topY - safeMm - 10.0;
            double photoW = (wMm - 2 * safeMm - 6.0) * 0.36;
            double gridX = safeMm + photoW + 6.0;
            double gridW = (wMm - 2 * safeMm - 6.0) * 0.64;

            ctx.rect("accent", "Header Accent Band", 0, 0, 100, (21.0 / hMm) * 100.0, accent, 1, true);
            ctx.text("company", "Company Name", companyName, (safeMm / wMm) * 100.0 + 1.0, (11.5 / hMm) * 100.0, 72.0, (7.0 / hMm) * 100.0, rgbColor(255, 255, 255), "left", true, false, 0.0, 12, "company_name");

            DocObject photo;
            photo.id = page.id + "-photo";
            photo.kind = ObjectKind::Image;
            photo.name = "Hero Photo Slot";
            photo.bounds = {mmToUm(safeMm), mmToUm(topY), mmToUm(photoW), mmToUm(contentH * 0.72)};
            photo.zOrder = 5;
            page.objects.push_back(photo);

            DocObject legend;
            legend.id = page.id + "-legend";
            legend.kind = ObjectKind::Legend;
            legend.name = "Holiday Legend";
            legend.bounds = {mmToUm(safeMm), mmToUm(topY + contentH * 0.75), mmToUm(photoW), mmToUm(contentH * 0.25)};
            legend.fill = accent;
            legend.metadata["legendStyle"] = "inline";
            legend.zOrder = 6;
            page.objects.push_back(legend);

            DocObject grid;
            grid.id = page.id + "-grid";
            grid.kind = ObjectKind::CalendarGrid;
            grid.name = "Calendar Grid";
            grid.bounds = {mmToUm(gridX), mmToUm(topY), mmToUm(gridW), mmToUm(contentH)};
            grid.fill = accent;
            grid.metadata["monthsPerPage"] = std::to_string(monthsPerSheet);
            grid.metadata["sheetIndex"] = std::to_string(i);
            grid.zOrder = 8;
            page.objects.push_back(grid);

            DocObject footer;
            footer.id = page.id + "-contact";
            footer.kind = ObjectKind::VariableText;
            footer.variableKey = "contact_line";
            footer.name = "Contact / Footer";
            footer.text = contactLine;
            footer.bounds = {mmToUm(safeMm), mmToUm(hMm - safeMm - 7.0), mmToUm(wMm - 2 * safeMm), mmToUm(6.0)};
            footer.fill = rgbColor(71, 85, 105);
            footer.zOrder = 10;
            page.objects.push_back(footer);

            addWireOHoles(page, wMm, 5.5, 16);
        } else {
            // Classic Wall / Portrait (A3 Classic, A4 Compact, Dual Bilingual, or multi-page Annual override)
            ctx.fullBg("#FFFFFF", 0);
            double topY = 29.0;
            double photoH = (hMm - topY - safeMm - 12.0) * 0.44;
            double gridY = topY + photoH + 6.0;
            double gridH = (hMm - topY - safeMm - 12.0) * 0.41;
            double legY = gridY + gridH + 4.0;
            double legH = hMm - legY - safeMm - 9.0;

            ctx.rect("accent", "Header Accent Band", 0, 0, 100, (25.0 / hMm) * 100.0, accent, 1, true);
            ctx.text("company", "Company Name", companyName,
                     ((safeMm + 2.0) / wMm) * 100.0, (13.0 / hMm) * 100.0, 76.0, (9.0 / hMm) * 100.0,
                     rgbColor(255, 255, 255), "left", true, false, 0.0, 12, "company_name");

            DocObject photo;
            photo.id = page.id + "-photo";
            photo.kind = ObjectKind::Image;
            photo.name = "Hero Artwork / Photo Slot";
            photo.bounds = {mmToUm(safeMm), mmToUm(topY), mmToUm(wMm - 2 * safeMm), mmToUm(photoH)};
            photo.zOrder = 5;
            page.objects.push_back(photo);

            DocObject grid;
            grid.id = page.id + "-grid";
            grid.kind = ObjectKind::CalendarGrid;
            grid.name = "Calendar Grid";
            grid.bounds = {mmToUm(safeMm), mmToUm(gridY), mmToUm(wMm - 2 * safeMm), mmToUm(gridH)};
            grid.fill = accent;
            grid.metadata["monthsPerPage"] = std::to_string(monthsPerSheet);
            grid.metadata["sheetIndex"] = std::to_string(i);
            if (monthsPerSheet > 1) grid.metadata["monthBadge"] = "1";
            grid.zOrder = 8;
            page.objects.push_back(grid);

            DocObject legend;
            legend.id = page.id + "-legend";
            legend.kind = ObjectKind::Legend;
            legend.name = "Holiday Legend";
            legend.bounds = {mmToUm(safeMm), mmToUm(legY), mmToUm(wMm - 2 * safeMm), mmToUm(std::max(14.0, legH))};
            legend.fill = accent;
            legend.zOrder = 6;
            page.objects.push_back(legend);

            DocObject footer;
            footer.id = page.id + "-contact";
            footer.kind = ObjectKind::VariableText;
            footer.variableKey = "contact_line";
            footer.name = "Contact / Footer";
            footer.text = contactLine;
            footer.bounds = {mmToUm(safeMm), mmToUm(hMm - safeMm - 7.0),
                             mmToUm(wMm - 2 * safeMm), mmToUm(6.0)};
            footer.fill = rgbColor(71, 85, 105);
            footer.zOrder = 10;
            page.objects.push_back(footer);

            addWireOHoles(page, wMm, 6.0, 20);
        }

        std::string pageLabel = page.name;
        std::string plannerId = page.id + "-planner";
        doc.pages.push_back(std::move(page));

        if (config.includePlannerPages) {
            doc.pages.push_back(makePlannerPage(tpl, pageLabel, plannerId, accent));
        }

        int advance = (tpl.type == ProductType::Annual && calPages == 1) ? 12 : monthsPerSheet;
        for (int step = 0; step < advance; ++step) {
            ++m;
            if (m > 12) { m = 1; ++y; }
        }
    }

    if (config.includeBackCover) {
        doc.pages.push_back(makeBackCoverPage(tpl, companyName, contactLine, accent));
    }

    return doc;
}

} // namespace omega::document
