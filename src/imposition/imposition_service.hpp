#pragma once

#include "document/geometry.hpp"

#include <string>
#include <vector>

namespace omega::imposition {

struct StockPreset {
    std::string id;
    std::string name;
    document::Micrometre widthUm = 0;
    document::Micrometre heightUm = 0;
    document::Micrometre gripperUm = document::mmToUm(10.0);
    document::Micrometre gutterUm = document::mmToUm(6.0);
};

struct Placement {
    int pageIndex = 0;
    int sheetIndex = 0;
    bool backSide = false;
    document::Micrometre xUm = 0;
    document::Micrometre yUm = 0;
    int rotationDeg = 0;
};

struct ImpositionManifest {
    StockPreset stock;
    int cols = 1;
    int rows = 1;
    int sheetsRequired = 0;
    bool duplexFlipLongEdge = true;
    std::vector<Placement> placements;
};

class ImpositionService {
public:
    static std::vector<StockPreset> builtInStocks();
    static ImpositionManifest computeNUp(
        int pageCount,
        document::Micrometre trimWUm,
        document::Micrometre trimHUm,
        const StockPreset& stock,
        bool duplex = false,
        bool flipLongEdge = true,
        document::Micrometre marginUm = 0
    );
};

} // namespace omega::imposition
