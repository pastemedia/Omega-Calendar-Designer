#include "imposition/imposition_service.hpp"

#include <algorithm>

namespace omega::imposition {

std::vector<StockPreset> ImpositionService::builtInStocks() {
    return {
        {"digital-12x18", "Digital 12x18 in", document::inchToUm(12), document::inchToUm(18),
         document::mmToUm(5), document::mmToUm(4)},
        {"demy-17.5x22.5", "Demy 17.5x22.5 in", document::inchToUm(17.5), document::inchToUm(22.5),
         document::mmToUm(10), document::mmToUm(6)},
        {"dc-20x30", "Double Crown (DC) 20x30 in", document::inchToUm(20), document::inchToUm(30),
         document::mmToUm(12), document::mmToUm(6)}
    };
}

ImpositionManifest ImpositionService::computeNUp(
    int pageCount,
    document::Micrometre trimWUm,
    document::Micrometre trimHUm,
    const StockPreset& stock,
    bool duplex,
    bool flipLongEdge,
    document::Micrometre marginUm
) {
    ImpositionManifest m;
    m.stock = stock;
    m.duplexFlipLongEdge = flipLongEdge;

    document::Micrometre usableW = std::max<document::Micrometre>(0, stock.widthUm - 2 * stock.gutterUm);
    document::Micrometre usableH = std::max<document::Micrometre>(0, stock.heightUm - stock.gripperUm - stock.gutterUm);

    m.cols = m.rows = 0;
    if (pageCount <= 0 || marginUm < 0 || trimWUm <= 0 || trimHUm <= 0 ||
        trimWUm > usableW || trimHUm > usableH ||
        marginUm > (usableW - trimWUm) / 2 || marginUm > (usableH - trimHUm) / 2) return m;

    const auto pitchX = trimWUm + 2 * marginUm + stock.gutterUm;
    const auto pitchY = trimHUm + 2 * marginUm + stock.gutterUm;
    m.cols = static_cast<int>((usableW + stock.gutterUm) / pitchX);
    m.rows = static_cast<int>((usableH + stock.gutterUm) / pitchY);

    int perSide = m.cols * m.rows;
    int perSheet = duplex ? perSide * 2 : perSide;
    m.sheetsRequired = (pageCount + perSheet - 1) / perSheet;

    for (int p = 0; p < pageCount; ++p) {
        int sheet = p / perSheet;
        int within = p % perSheet;
        bool back = duplex && (within >= perSide);
        int sideIdx = back ? (within - perSide) : within;
        int r = sideIdx / m.cols;
        int c = sideIdx % m.cols;
        Placement pl;
        pl.pageIndex = p;
        pl.sheetIndex = sheet;
        pl.backSide = back;
        pl.xUm = stock.gutterUm + marginUm + c * pitchX;
        pl.yUm = stock.gripperUm + marginUm + r * pitchY;
        if (back && flipLongEdge) pl.xUm = stock.widthUm - pl.xUm - trimWUm;
        if (back && !flipLongEdge) pl.yUm = stock.heightUm - pl.yUm - trimHUm;
        pl.rotationDeg = (back && !flipLongEdge) ? 180 : 0;
        m.placements.push_back(pl);
    }

    return m;
}

} // namespace omega::imposition
