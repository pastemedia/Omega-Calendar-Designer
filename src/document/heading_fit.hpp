#pragma once
#include "document/document_model.hpp"
#include <algorithm>

namespace omega::document {
// Legacy bilingual title frames used up to 56% + 52% of a row. Reserve the
// shared strip as whitespace. An explicitly resized font takes precedence.
inline double headingSize(const DocObject& o,double pt) {
    auto role=o.metadata.find("calRole");
    if (role==o.metadata.end() || (role->second!="monthTitle" && role->second!="subMonth")) return pt;
    const auto generated=o.metadata.find("generatedPt"),size=o.metadata.find("fontSizePt");
    if (generated==o.metadata.end() || size==o.metadata.end() || generated->second!=size->second) return pt;
    double units=0;
    for (unsigned char c:o.text) {
        if ((c&0xc0)==0x80) continue;
        if (c==' ') units+=.31;
        else if (c>127) units+=.56;
        else if (c>='0' && c<='9') units+=.63;
        else units+=.74;
    }
    const bool old=role->second=="monthTitle" && !o.metadata.count("separateHeading");
    double available=umToMm(o.bounds.w)*(old?.78:.95);
    return std::min(pt,std::max(4.,available*72/(25.4*std::max(1.,units))));
}
}
