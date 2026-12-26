#pragma once
#include <array>
#include <cmath>
#include <locale>
#include <sstream>
#include <string>

namespace omega::document {

// Closed SVG paths on a 100 × 100 grid. Stable ids are stored in shapeVariant.
// Only built-in data is parsed. Documents supply an id, never executable SVG.
struct VectorAsset {
    const char* id;
    const char* category;
    const char* name;
    double aspect;
    const char* path;
    const char* colour = "#2563eb";
};
inline constexpr VectorAsset vectorAssets[] = {
    {"swell","Curves","Swell header",5,"M0 0 L100 0 L100 56 C70 0 38 146 0 80 Z"},
    {"tide","Curves","Tide footer",5,"M0 45 C30 95 62 -41 100 16 L100 100 L0 100 Z"},
    {"arch","Curves","Arch",3,"M0 100 C0 -33 100 -33 100 100 Z"},
    {"swoosh","Curves","Sweep",5,"M0 97 C30 15 71 -27 100 19 C64 7 37 58 0 97 Z"},
    {"ripple","Curves","Ripple",6,"M0 42 C17 -8 33 -8 50 42 C67 92 83 92 100 42 L100 58 C83 108 67 108 50 58 C33 8 17 8 0 58 Z"},
    {"valley","Curves","Valley",4,"M0 0 C33 100 67 100 100 0 L100 100 L0 100 Z"},
    {"hill","Curves","Rolling hills",4,"M0 66 C20 55 24 -20 50 10 C80 55 82 70 100 40 L100 100 L0 100 Z"},
    {"corner","Curves","Page curl",1,"M0 0 L100 0 C45 7 7 45 0 100 Z"},
    {"arc-line","Curves","Arc divider",5,"M0 100 C15 -33 85 -33 100 100 C80 -8 20 -8 0 100 Z"},
    {"flow","Curves","Flow",4,"M0 60 C42 82 62 -24 100 6 L100 42 C70 19 31 121 0 95 Z"},
    {"scallop","Curves","Scalloped edge",5,"M0 0 L100 0 L100 40 C100 120 80 120 80 40 C80 120 60 120 60 40 C60 120 40 120 40 40 C40 120 20 120 20 40 C20 120 0 120 0 40 Z"},
    {"bracket","Curves","Brace divider",6,"M0 0 C3 72 46 -15 50 65 C54 -15 97 72 100 0 C100 95 54 0 50 100 C46 0 0 95 0 0 Z"},
    {"date-ring","Shapes","Date ring",1,"M50 0 C117 0 117 100 50 100 C-17 100 -17 0 50 0 Z M50 10 C103 10 103 90 50 90 C-3 90 -3 10 50 10 Z"},
    {"diamond","Shapes","Diamond",1,"M50 0 L100 50 L50 100 L0 50 Z"},
    {"triangle","Shapes","Triangle",1.15,"M50 0 L100 100 L0 100 Z"},
    {"hex","Shapes","Hexagon",1.15,"M25 0 L75 0 L100 50 L75 100 L25 100 L0 50 Z"},
    {"star","Shapes","Star",1,"M50 0 L63 35 L100 37 L71 61 L81 100 L50 78 L19 100 L29 61 L0 37 L37 35 Z"},
    {"bookmark","Shapes","Bookmark",0.66,"M0 0 L100 0 L100 100 L50 76 L0 100 Z"},
    {"banner","Shapes","Month banner",4,"M0 0 L100 0 L92 50 L100 100 L0 100 L8 50 Z"},
    {"capsule","Shapes","Pill label",3,"M17 0 L83 0 C105 0 105 100 83 100 L17 100 C-5 100 -5 0 17 0 Z"},
    {"pennant","Shapes","Pennant",2,"M0 0 L100 50 L0 100 Z"},
    {"frame","Shapes","Photo border",1,"M0 0 L100 0 L100 100 L0 100 Z M5 5 L95 5 L95 95 L5 95 Z"},
    {"ticket","Shapes","Ticket",2,"M0 0 L100 0 L100 30 C86 30 86 70 100 70 L100 100 L0 100 L0 70 C14 70 14 30 0 30 Z"},
    {"arrow","Shapes","Arrow",2,"M0 32 L65 32 L65 0 L100 50 L65 100 L65 68 L0 68 Z"},
    {"calendar","Icons","Calendar",1,"M0 12 L19 12 L19 0 L30 0 L30 12 L70 12 L70 0 L81 0 L81 12 L100 12 L100 100 L0 100 Z M9 36 L91 36 L91 91 L9 91 Z M22 47 L36 47 L36 60 L22 60 Z M43 47 L57 47 L57 60 L43 60 Z M64 47 L78 47 L78 60 L64 60 Z M22 68 L36 68 L36 81 L22 81 Z M43 68 L57 68 L57 81 L43 81 Z"},
    {"moon","Icons","Crescent moon",1,"M61 1 C-12 -7 -19 96 48 99 C76 100 94 81 100 62 C49 84 24 29 61 1 Z"},
    {"sun","Icons","Sun",1,"M50 18 C92 18 92 82 50 82 C8 82 8 18 50 18 Z M45 0 L55 0 L55 13 L45 13 Z M45 87 L55 87 L55 100 L45 100 Z M0 45 L13 45 L13 55 L0 55 Z M87 45 L100 45 L100 55 L87 55 Z M11 18 L18 11 L27 20 L20 27 Z M73 20 L82 11 L89 18 L80 27 Z M11 82 L20 73 L27 80 L18 89 Z M73 80 L80 73 L89 82 L82 89 Z"},
    {"heart","Icons","Anniversary",1.1,"M50 100 C40 85 0 57 0 29 C0 0 33 -12 50 17 C67 -12 100 0 100 29 C100 57 60 85 50 100 Z"},
    {"pin","Icons","Location",0.75,"M50 100 C-17 51 -16 0 50 0 C116 0 117 51 50 100 Z M50 16 C77 16 77 46 50 46 C23 46 23 16 50 16 Z"},
    {"email","Icons","Email",1.45,"M0 0 L100 0 L50 54 Z M0 12 L50 66 L100 12 L100 100 L0 100 Z"},
    {"phone","Icons","Phone",1,"M0 12 L24 0 L39 29 L26 42 C32 55 45 68 58 74 L71 61 L100 76 L88 100 C42 98 2 58 0 12 Z"},
    {"clock","Icons","Clock",1,"M50 0 C117 0 117 100 50 100 C-17 100 -17 0 50 0 Z M50 9 C104 9 104 91 50 91 C-4 91 -4 9 50 9 Z M45 19 L55 19 L55 47 L76 60 L71 68 L45 53 Z"},
    {"gift","Icons","Gift",1,"M0 29 L26 29 C-9 7 34 -18 50 20 C66 -18 109 7 74 29 L100 29 L100 48 L55 48 L55 29 L45 29 L45 48 L0 48 Z M44 26 C30 -8 10 21 44 26 Z M56 26 C70 -8 90 21 56 26 Z M6 54 L45 54 L45 100 L6 100 Z M55 54 L94 54 L94 100 L55 100 Z"},
    {"cake","Icons","Birthday",1,"M50 0 C68 24 32 24 50 0 Z M45 24 L55 24 L55 40 L93 40 L93 61 C77 81 66 44 50 61 C34 78 23 41 7 61 L7 40 L45 40 Z M7 70 C23 50 34 87 50 70 C66 53 77 90 93 70 L93 91 L100 91 L100 100 L0 100 L0 91 L7 91 Z"},
    {"flag","Icons","Holiday flag",1,"M0 0 L9 0 L9 100 L0 100 Z M14 6 C49 -14 62 28 100 6 L100 61 C62 83 49 41 14 61 Z"},
    {"check","Icons","Check mark",1.2,"M0 53 L13 37 L39 67 L87 0 L100 14 L40 100 Z"},
#include "document/business_assets.inc"
};

inline const VectorAsset* findAsset(const std::string& id) {
    if (id.empty()) return nullptr;
    for (const auto& a : vectorAssets) if (id == a.id) return &a;
    return nullptr;
}

// Edited curves use bounded numeric paths. Never pass raw document markup to an exporter.
// The temporary view borrows id for this render only.
inline const VectorAsset* resolveVector(const std::string& id, VectorAsset& temporary) {
    if (!id.starts_with("curve:")) return findAsset(id);
    if (id.size()>8192) return nullptr;
    std::istringstream stream(id.substr(6));
    stream.imbue(std::locale::classic());
    char op;
    bool open=false;
    int count=0;
    while (stream >> op) {
        if (++count>256 || (!open && op!='M')) return nullptr;
        if (op=='Z') {open=false;continue;}
        if (op!='C' && op!='L' && op!='M') return nullptr;
        open=true;
        for (int i=0;i<(op=='C'?6:2);++i) {
            double v;
            if (!(stream>>v) || !std::isfinite(v) || v < -100 || v > 200) return nullptr;
        }
    }
    if (!count || open) return nullptr;
    temporary={"custom","Curves","Edited curve",1,id.c_str()+6};
    return &temporary;
}

// Shared M/L/C/Z reader keeps canvas, thumbnails and both vector exports aligned.
template<class Emit>
void visitAsset(const VectorAsset& asset, double x, double y, double w, double h, Emit callback) {
    std::istringstream input(asset.path);
    input.imbue(std::locale::classic());
    char op;
    while (input >> op) {
        std::array<double,6> coords{};
        const int count = op == 'C' ? 6 : op == 'Z' ? 0 : 2;
        for (int i=0; i<count; i+=2) {
            double u,v;
            if (!(input >> u >> v)) return;
            coords[i] = x + w*u/100;
            coords[i+1] = y + h*v/100;
        }
        callback(op, coords, count);
    }
}
}
