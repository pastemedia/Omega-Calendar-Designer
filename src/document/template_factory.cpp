#include "document/template_factory.hpp"

#include <algorithm>
#include <sstream>

namespace omega::document {
namespace {

Color hexToCmykApprox(const std::string& hex) {
    Color c;
    c.space = ColorSpace::CMYK;
    int r = 30, g = 58, b = 138;
    if (hex.size() == 7 && hex[0] == '#') {
        r = std::stoi(hex.substr(1, 2), nullptr, 16);
        g = std::stoi(hex.substr(3, 2), nullptr, 16);
        b = std::stoi(hex.substr(5, 2), nullptr, 16);
    }
    c.r = static_cast<uint8_t>(r);
    c.g = static_cast<uint8_t>(g);
    c.b = static_cast<uint8_t>(b);
    double rf = r / 255.0, gf = g / 255.0, bf = b / 255.0;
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

} // namespace

std::vector<TemplateInfo> TemplateFactory::builtInTemplates() {
    return {
        {"wall-monthly-a3-classic", "Wall Monthly A3 Classic",
         "13-page A3 wall calendar with top hero photo, monthly grid, holiday legend & Wire-O punch",
         ProductType::Wall, mmToUm(297), mmToUm(420), mmToUm(3), mmToUm(8), 12, "#1E3A8A"},
        {"wall-monthly-a4-compact", "Wall Monthly A4 Compact",
         "Compact A4 monthly wall calendar ideal for offices and retail giveaways",
         ProductType::Wall, mmToUm(210), mmToUm(297), mmToUm(3), mmToUm(6), 12, "#0F766E"},
        {"wall-monthly-demy-placeholder", "Wall Special Demy (17.5×24.75 in)",
         "Commercial offset Special Demy wall calendar matching verified 1260×1782 pt (17.5×24.75 in) trim",
         ProductType::Wall, inchToUm(17.5), inchToUm(24.75), mmToUm(3), mmToUm(10), 12, "#15803D"},
        {"annual-a3-grid", "Annual 12-Month Poster A3",
         "Single-sheet A3 poster with masthead, company branding & annual overview",
         ProductType::Annual, mmToUm(297), mmToUm(420), mmToUm(3), mmToUm(8), 1, "#1D4ED8"},
        {"annual-20x30-poster", "Annual Poster 20×30 in (DC)",
         "Large Double Crown poster calendar for shops, schools and institutions",
         ProductType::Annual, inchToUm(20), inchToUm(30), mmToUm(3), mmToUm(10), 1, "#047857"},
        {"quarterly-a3-panel", "Quarterly 3-Month Panel A3",
         "4-page quarterly wall calendar with generous memo space",
         ProductType::Quarterly, mmToUm(297), mmToUm(420), mmToUm(3), mmToUm(8), 4, "#6D28D9"},
        {"desk-8x6-tent", "Desk Table Top 9.55×6.5 in (Omega Standard)",
         "Executive tabletop tent calendar matching verified 687.6×468 pt (9.55×6.5 in) trim",
         ProductType::Desk, inchToUm(9.55), inchToUm(6.5), mmToUm(3), mmToUm(5), 12, "#991B1B"},
        {"desk-a5-landscape", "Desk A5 Landscape Wire-O",
         "A5 landscape table calendar balancing photo slot, date grid & holiday notes",
         ProductType::Desk, mmToUm(210), mmToUm(148), mmToUm(3), mmToUm(5), 12, "#B91C1C"},
        {"desk-10x5-slim", "Desk Slim 10×5 in",
         "Wide low-profile tabletop calendar for monitors and reception desks",
         ProductType::Desk, inchToUm(10), inchToUm(5), mmToUm(3), mmToUm(4), 12, "#0F172A"},
        {"dual-calendar-bilingual", "Dual-Calendar Bilingual Wall (A3)",
         "Wall calendar designed for side-by-side English & Manipuri (Meitei/Bengali) + Thaban",
         ProductType::Dual, mmToUm(297), mmToUm(420), mmToUm(3), mmToUm(8), 12, "#7C2D12"},
        {"dc-single-mount-institute", "DC Single Mount Institute (19×29 in)",
         "1-sheet DC poster with 3-photo collage header, logo band, 3×4 annual grid & dark footer (matches 19×29 in)",
         ProductType::Annual, inchToUm(19.0), inchToUm(29.0), mmToUm(3), mmToUm(8), 1, "#14532D"},
        {"dc-hospital-poster", "DC Hospital / Healthcare Annual (19.3×28.5 in)",
         "1-sheet DC healthcare poster with hero building slot, department icon strip & 3×4 grid (matches 19.3×28.5 in)",
         ProductType::Annual, inchToUm(19.3), inchToUm(28.5), mmToUm(3), mmToUm(8), 1, "#0369A1"},
        {"dc-college-club-poster", "DC College / Org Annual (19.3×28.7 in)",
         "1-sheet DC institutional wall poster with masthead, photo zone & 3×4 annual grid (matches 19.3×28.7 in)",
         ProductType::Annual, inchToUm(19.3), inchToUm(28.7), mmToUm(3), mmToUm(8), 1, "#3730A3"},
        {"demy-training-poster", "Demy Training Institute Annual (17×22 in)",
         "1-sheet Demy poster with left courses/services sidebar, multi-photo zone & 3×4 grid (matches 17×22 in)",
         ProductType::Annual, inchToUm(17.0), inchToUm(22.0), mmToUm(3), mmToUm(8), 1, "#1E3A8A"},
        {"slim-quarterly-bilingual", "Tall Slim 4-Sheet Bilingual (9.5×19.5 in)",
         "4-sheet slim wall calendar with 3 stacked monthly grids per sheet for bilingual/lunar labels",
         ProductType::Quarterly, inchToUm(9.5), inchToUm(19.5), mmToUm(3), mmToUm(5), 4, "#166534"},
        {"slim-3sheet-almanac", "Tall Slim 3-Sheet Almanac (9.7×19.5 in)",
         "3-sheet slim Panjika/Almanac wall calendar with left advisory sidebar & 4 stacked monthly grids",
         ProductType::Quarterly, inchToUm(9.7), inchToUm(19.5), mmToUm(3), mmToUm(5), 3, "#BE185D"}
    };
}

Document TemplateFactory::createDocument(
    const std::string& templateId,
    const std::string& title,
    int startYear,
    int startMonth,
    int monthCount,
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
    bool isLandscape = wMm > hMm;

    int y = startYear;
    int m = startMonth;
    for (int i = 0; i < monthCount; ++i) {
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

        // Top accent bar
        DocObject band;
        band.id = page.id + "-accent";
        band.kind = ObjectKind::Rect;
        band.name = "Header Accent Band";
        band.bounds = {mmToUm(-umToMm(tpl.bleedUm)), mmToUm(-umToMm(tpl.bleedUm)),
                       mmToUm(wMm + 2 * umToMm(tpl.bleedUm)), mmToUm(isLandscape ? 21.0 : 25.0)};
        band.fill = accent;
        band.zOrder = 1;
        page.objects.push_back(band);

        // Company variable text (placed clear below Wire-O punch holes)
        DocObject brand;
        brand.id = page.id + "-company";
        brand.kind = ObjectKind::VariableText;
        brand.variableKey = "company_name";
        brand.name = "Company Name";
        brand.text = companyName;
        brand.mandatoryLabel = true;
        brand.bounds = {mmToUm(safeMm + 2.0), mmToUm(isLandscape ? 11.5 : 13.0),
                        mmToUm(wMm * 0.72), mmToUm(isLandscape ? 7.0 : 9.0)};
        brand.fill = rgbColor(255, 255, 255);
        brand.zOrder = 10;
        page.objects.push_back(brand);

        if (tpl.type == ProductType::Annual) {
            // 1-sheet Annual Poster (DC / Demy / A3): header photo/collage top + 3x4 12-month grid + footer bar
            bool hasSidebar = (tpl.id == "demy-training-poster");
            double topY = 29.0;
            double photoH = hMm * 0.21;
            if (hasSidebar) {
                double sideW = (wMm - 2 * safeMm) * 0.26;
                DocObject sidebar;
                sidebar.id = page.id + "-sidebar";
                sidebar.kind = ObjectKind::Legend;
                sidebar.name = "Courses / Highlights Sidebar";
                sidebar.bounds = {mmToUm(safeMm), mmToUm(topY), mmToUm(sideW), mmToUm(photoH)};
                sidebar.zOrder = 6;
                page.objects.push_back(sidebar);

                DocObject photo;
                photo.id = page.id + "-photo";
                photo.kind = ObjectKind::Image;
                photo.name = "Photo Collage Slot";
                photo.bounds = {mmToUm(safeMm + sideW + 4.0), mmToUm(topY),
                                mmToUm(wMm - 2 * safeMm - sideW - 4.0), mmToUm(photoH)};
                photo.zOrder = 5;
                page.objects.push_back(photo);
            } else {
                DocObject photo;
                photo.id = page.id + "-photo";
                photo.kind = ObjectKind::Image;
                photo.name = (tpl.id == "dc-hospital-poster") ? "Hero Building & Dept Icons Slot" : "Hero Photo Collage Slot";
                photo.bounds = {mmToUm(safeMm), mmToUm(topY), mmToUm(wMm - 2 * safeMm), mmToUm(photoH)};
                photo.zOrder = 5;
                page.objects.push_back(photo);
            }

            if (tpl.id == "dc-hospital-poster") {
                DocObject deptBar;
                deptBar.id = page.id + "-depts";
                deptBar.kind = ObjectKind::Rect;
                deptBar.name = "Department Icons Strip";
                deptBar.bounds = {mmToUm(safeMm), mmToUm(topY + photoH + 3.0),
                                  mmToUm(wMm - 2 * safeMm), mmToUm(hMm * 0.055)};
                deptBar.fill = rgbColor(241, 245, 249);
                deptBar.stroke = accent;
                deptBar.strokeWidthUm = mmToUm(0.3);
                deptBar.zOrder = 4;
                page.objects.push_back(deptBar);
                photoH += hMm * 0.055 + 3.0;
            }

            double gridY = topY + photoH + 5.0;
            double gridH = hMm - gridY - safeMm - 11.0;
            DocObject grid;
            grid.id = page.id + "-annual-grid";
            grid.kind = ObjectKind::CalendarGrid;
            grid.name = "Annual 12-Month Grid (3×4)";
            grid.bounds = {mmToUm(safeMm), mmToUm(gridY), mmToUm(wMm - 2 * safeMm), mmToUm(gridH)};
            grid.fill = accent;
            grid.metadata["monthsPerPage"] = "12";
            grid.zOrder = 8;
            page.objects.push_back(grid);
        } else if (tpl.type == ProductType::Quarterly && (tpl.id == "slim-quarterly-bilingual" || tpl.id == "slim-3sheet-almanac")) {
            // Tall Slim multi-sheet (3 months/sheet for 4-sheet, 4 months/sheet for 3-sheet almanac)
            bool hasAlmanacSidebar = (tpl.id == "slim-3sheet-almanac");
            int monthsPerSheet = hasAlmanacSidebar ? 4 : 3;
            double topY = 27.0;
            double gridX = safeMm;
            double gridW = wMm - 2 * safeMm;
            if (hasAlmanacSidebar) {
                double sideW = gridW * 0.34;
                DocObject almanac;
                almanac.id = page.id + "-almanac";
                almanac.kind = ObjectKind::Legend;
                almanac.name = "Almanac / Advisory Sidebar";
                almanac.bounds = {mmToUm(safeMm), mmToUm(topY), mmToUm(sideW), mmToUm(hMm - topY - safeMm - 10.0)};
                almanac.zOrder = 6;
                page.objects.push_back(almanac);
                gridX = safeMm + sideW + 3.5;
                gridW = wMm - 2 * safeMm - sideW - 3.5;
            }
            DocObject grid;
            grid.id = page.id + "-stacked-grid";
            grid.kind = ObjectKind::CalendarGrid;
            grid.name = hasAlmanacSidebar ? "Stacked 4-Month Grid" : "Stacked 3-Month Grid";
            grid.bounds = {mmToUm(gridX), mmToUm(topY), mmToUm(gridW), mmToUm(hMm - topY - safeMm - 10.0)};
            grid.fill = accent;
            grid.metadata["monthsPerPage"] = std::to_string(monthsPerSheet);
            grid.metadata["sheetIndex"] = std::to_string(i);
            grid.zOrder = 8;
            page.objects.push_back(grid);
        } else if (isLandscape) {
            // Desk / Landscape: photo left, calendar grid right, footer contact
            double topY = 23.0;
            double contentH = hMm - topY - safeMm - 10.0;
            double photoW = (wMm - 2 * safeMm - 6.0) * 0.36;
            double gridX = safeMm + photoW + 6.0;
            double gridW = (wMm - 2 * safeMm - 6.0) * 0.64;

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
            legend.zOrder = 6;
            page.objects.push_back(legend);

            DocObject grid;
            grid.id = page.id + "-grid";
            grid.kind = ObjectKind::CalendarGrid;
            grid.name = "Calendar Grid";
            grid.bounds = {mmToUm(gridX), mmToUm(topY), mmToUm(gridW), mmToUm(contentH)};
            grid.fill = accent;
            grid.zOrder = 8;
            page.objects.push_back(grid);

            addWireOHoles(page, wMm, 5.5, 16);
        } else {
            // Wall / Portrait: hero photo top, calendar grid middle, holiday legend + contact bottom
            double topY = 29.0;
            double photoH = (hMm - topY - safeMm - 12.0) * 0.44;
            double gridY = topY + photoH + 6.0;
            double gridH = (hMm - topY - safeMm - 12.0) * 0.41;
            double legY = gridY + gridH + 4.0;
            double legH = hMm - legY - safeMm - 9.0;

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
            grid.zOrder = 8;
            page.objects.push_back(grid);

            DocObject legend;
            legend.id = page.id + "-legend";
            legend.kind = ObjectKind::Legend;
            legend.name = "Holiday Legend";
            legend.bounds = {mmToUm(safeMm), mmToUm(legY), mmToUm(wMm - 2 * safeMm), mmToUm(std::max(14.0, legH))};
            legend.zOrder = 6;
            page.objects.push_back(legend);

            addWireOHoles(page, wMm, 6.0, 20);
        }

        // Footer contact line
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

        doc.pages.push_back(std::move(page));
        ++m;
        if (m > 12) { m = 1; ++y; }
    }

    return doc;
}

} // namespace omega::document
