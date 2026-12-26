#include "document/document_model.hpp"

#include <set>

namespace omega::document {
namespace {

std::string colorSpaceStr(ColorSpace cs) {
    switch (cs) {
        case ColorSpace::CMYK: return "CMYK";
        case ColorSpace::Spot: return "Spot";
        case ColorSpace::RGB: return "RGB";
    }
    return "CMYK";
}

ColorSpace parseColorSpace(const std::string& s) {
    if (s == "Spot") return ColorSpace::Spot;
    if (s == "RGB") return ColorSpace::RGB;
    return ColorSpace::CMYK;
}

ObjectKind parseObjectKind(const std::string& s) {
    if (s == "group") return ObjectKind::Group;
    if (s == "path") return ObjectKind::Path;
    if (s == "rect") return ObjectKind::Rect;
    if (s == "ellipse") return ObjectKind::Ellipse;
    if (s == "text") return ObjectKind::Text;
    if (s == "image") return ObjectKind::Image;
    if (s == "clipMask") return ObjectKind::ClipMask;
    if (s == "calendarGrid") return ObjectKind::CalendarGrid;
    if (s == "dateCell") return ObjectKind::DateCell;
    if (s == "legend") return ObjectKind::Legend;
    if (s == "variableText") return ObjectKind::VariableText;
    if (s == "guide") return ObjectKind::Guide;
    if (s == "finishingMark") return ObjectKind::FinishingMark;
    return ObjectKind::Rect;
}

ProductType parseProductType(const std::string& s) {
    if (s == "desk") return ProductType::Desk;
    if (s == "annual") return ProductType::Annual;
    if (s == "quarterly") return ProductType::Quarterly;
    if (s == "dual") return ProductType::Dual;
    return ProductType::Wall;
}

core::JsonValue rectToJson(const RectUm& r) {
    core::JsonValue j = core::JsonValue::Object{};
    j["x"] = r.x;
    j["y"] = r.y;
    j["w"] = r.w;
    j["h"] = r.h;
    return j;
}

RectUm rectFromJson(const core::JsonValue& j) {
    RectUm r;
    if (j.contains("x")) r.x = j.at("x").asInt();
    if (j.contains("y")) r.y = j.at("y").asInt();
    if (j.contains("w")) r.w = j.at("w").asInt();
    if (j.contains("h")) r.h = j.at("h").asInt();
    return r;
}

core::JsonValue colorToJson(const Color& col) {
    core::JsonValue j = core::JsonValue::Object{};
    j["space"] = colorSpaceStr(col.space);
    j["c"] = col.c; j["m"] = col.m; j["y"] = col.y; j["k"] = col.k;
    j["spotName"] = col.spotName;
    j["r"] = static_cast<int>(col.r);
    j["g"] = static_cast<int>(col.g);
    j["b"] = static_cast<int>(col.b);
    j["tint"] = col.tint;
    return j;
}

Color colorFromJson(const core::JsonValue& j) {
    Color col;
    if (j.contains("space")) col.space = parseColorSpace(j.at("space").asStringOr("CMYK"));
    if (j.contains("c")) col.c = j.at("c").asDouble();
    if (j.contains("m")) col.m = j.at("m").asDouble();
    if (j.contains("y")) col.y = j.at("y").asDouble();
    if (j.contains("k")) col.k = j.at("k").asDouble();
    if (j.contains("spotName")) col.spotName = j.at("spotName").asStringOr();
    if (j.contains("r")) col.r = static_cast<uint8_t>(j.at("r").asInt());
    if (j.contains("g")) col.g = static_cast<uint8_t>(j.at("g").asInt());
    if (j.contains("b")) col.b = static_cast<uint8_t>(j.at("b").asInt());
    if (j.contains("tint")) col.tint = j.at("tint").asDouble(1.0);
    return col;
}

core::JsonValue pageToJson(const Page& p) {
    core::JsonValue j = core::JsonValue::Object{};
    j["id"] = p.id;
    j["name"] = p.name;
    j["role"] = p.role;
    j["masterPageId"] = p.masterPageId;
    core::JsonValue boxes = core::JsonValue::Object{};
    boxes["trimBox"] = rectToJson(p.boxes.trimBox);
    boxes["bleedUm"] = p.boxes.bleedUm;
    boxes["safeUm"] = p.boxes.safeUm;
    boxes["bindingClearanceUm"] = p.boxes.bindingClearanceUm;
    boxes["bindingEdge"] = p.boxes.bindingEdge;
    j["boxes"] = std::move(boxes);

    core::JsonValue objs = core::JsonValue::Array{};
    for (const auto& o : p.objects) {
        core::JsonValue oj = core::JsonValue::Object{};
        oj["id"] = o.id;
        oj["parentId"] = o.parentId;
        oj["kind"] = toString(o.kind);
        oj["name"] = o.name;
        oj["bounds"] = rectToJson(o.bounds);
        oj["zOrder"] = o.zOrder;
        oj["visible"] = o.visible;
        oj["locked"] = o.locked;
        oj["mandatoryLabel"] = o.mandatoryLabel;
        oj["fill"] = colorToJson(o.fill);
        if (o.stroke) oj["stroke"] = colorToJson(*o.stroke);
        oj["strokeWidthUm"] = o.strokeWidthUm;
        oj["opacity"] = o.opacity;
        oj["text"] = o.text;
        oj["variableKey"] = o.variableKey;
        oj["assetPath"] = o.assetPath;
        oj["imagePixelW"] = o.imagePixelW;
        oj["imagePixelH"] = o.imagePixelH;
        oj["fontFamily"] = o.fontFamily;
        oj["localeTag"] = o.localeTag;
        core::JsonValue meta = core::JsonValue::Object{};
        for (const auto& [k, v] : o.metadata) meta[k] = v;
        oj["metadata"] = std::move(meta);
        objs.asArray().push_back(std::move(oj));
    }
    j["objects"] = std::move(objs);
    return j;
}

Page pageFromJson(const core::JsonValue& j) {
    Page p;
    if (j.contains("id")) p.id = j.at("id").asStringOr();
    if (j.contains("name")) p.name = j.at("name").asStringOr();
    if (j.contains("role")) p.role = j.at("role").asStringOr();
    if (j.contains("masterPageId")) p.masterPageId = j.at("masterPageId").asStringOr();
    if (j.contains("boxes") && j.at("boxes").isObject()) {
        const auto& b = j.at("boxes");
        if (b.contains("trimBox")) p.boxes.trimBox = rectFromJson(b.at("trimBox"));
        if (b.contains("bleedUm")) p.boxes.bleedUm = b.at("bleedUm").asInt();
        if (b.contains("safeUm")) p.boxes.safeUm = b.at("safeUm").asInt();
        if (b.contains("bindingClearanceUm")) p.boxes.bindingClearanceUm = b.at("bindingClearanceUm").asInt();
        if (b.contains("bindingEdge")) p.boxes.bindingEdge = b.at("bindingEdge").asStringOr("top");
    }
    if (j.contains("objects") && j.at("objects").isArray()) {
        for (const auto& oj : j.at("objects").asArray()) {
            DocObject o;
            if (oj.contains("id")) o.id = oj.at("id").asStringOr();
            if (oj.contains("parentId")) o.parentId = oj.at("parentId").asStringOr();
            if (oj.contains("kind")) o.kind = parseObjectKind(oj.at("kind").asStringOr("rect"));
            if (oj.contains("name")) o.name = oj.at("name").asStringOr();
            if (oj.contains("bounds")) o.bounds = rectFromJson(oj.at("bounds"));
            if (oj.contains("zOrder")) o.zOrder = static_cast<int>(oj.at("zOrder").asInt());
            if (oj.contains("visible")) o.visible = oj.at("visible").asBool(true);
            if (oj.contains("locked")) o.locked = oj.at("locked").asBool(false);
            if (oj.contains("mandatoryLabel")) o.mandatoryLabel = oj.at("mandatoryLabel").asBool(false);
            if (oj.contains("fill")) o.fill = colorFromJson(oj.at("fill"));
            if (oj.contains("stroke") && oj.at("stroke").isObject()) o.stroke = colorFromJson(oj.at("stroke"));
            if (oj.contains("strokeWidthUm")) o.strokeWidthUm = oj.at("strokeWidthUm").asInt();
            if (oj.contains("opacity")) o.opacity = oj.at("opacity").asDouble(1.0);
            if (oj.contains("text")) o.text = oj.at("text").asStringOr();
            if (oj.contains("variableKey")) o.variableKey = oj.at("variableKey").asStringOr();
            if (oj.contains("assetPath")) o.assetPath = oj.at("assetPath").asStringOr();
            if (oj.contains("imagePixelW")) o.imagePixelW = static_cast<int>(oj.at("imagePixelW").asInt());
            if (oj.contains("imagePixelH")) o.imagePixelH = static_cast<int>(oj.at("imagePixelH").asInt());
            if (oj.contains("fontFamily")) o.fontFamily = oj.at("fontFamily").asStringOr();
            if (oj.contains("localeTag")) o.localeTag = oj.at("localeTag").asStringOr();
            if (oj.contains("metadata") && oj.at("metadata").isObject()) {
                for (const auto& [k, v] : oj.at("metadata").asObject()) {
                    if (v.isString()) o.metadata[k] = v.asString();
                }
            }
            p.objects.push_back(std::move(o));
        }
    }
    return p;
}

} // namespace

std::string toString(ObjectKind k) {
    switch (k) {
        case ObjectKind::Group: return "group";
        case ObjectKind::Path: return "path";
        case ObjectKind::Rect: return "rect";
        case ObjectKind::Ellipse: return "ellipse";
        case ObjectKind::Text: return "text";
        case ObjectKind::Image: return "image";
        case ObjectKind::ClipMask: return "clipMask";
        case ObjectKind::CalendarGrid: return "calendarGrid";
        case ObjectKind::DateCell: return "dateCell";
        case ObjectKind::Legend: return "legend";
        case ObjectKind::VariableText: return "variableText";
        case ObjectKind::Guide: return "guide";
        case ObjectKind::FinishingMark: return "finishingMark";
    }
    return "rect";
}

std::string toString(ProductType t) {
    switch (t) {
        case ProductType::Wall: return "wall";
        case ProductType::Desk: return "desk";
        case ProductType::Annual: return "annual";
        case ProductType::Quarterly: return "quarterly";
        case ProductType::Dual: return "dual";
    }
    return "wall";
}

core::JsonValue Document::toJson() const {
    core::JsonValue root = core::JsonValue::Object{};
    root["schemaVersion"] = schemaVersion;
    root["documentId"] = documentId;
    root["title"] = title;
    root["revision"] = revision;
    root["productType"] = toString(productType);
    if (calendarSettings.isObject()) root["calendarSettings"] = calendarSettings;
    root["holidayDatasetHash"] = holidayDatasetHash;
    root["thabanDatasetHash"] = thabanDatasetHash;
    root["thabanRequired"] = thabanRequired;

    core::JsonValue masters = core::JsonValue::Array{};
    for (const auto& mp : masterPages) masters.asArray().push_back(pageToJson(mp));
    root["masterPages"] = std::move(masters);

    core::JsonValue pgs = core::JsonValue::Array{};
    for (const auto& p : pages) pgs.asArray().push_back(pageToJson(p));
    root["pages"] = std::move(pgs);

    core::JsonValue ovr = core::JsonValue::Object{};
    for (const auto& [dt, styles] : dateStyleOverrides) {
        core::JsonValue sj = core::JsonValue::Object{};
        for (const auto& [k, v] : styles) sj[k] = v;
        ovr[dt] = std::move(sj);
    }
    root["dateStyleOverrides"] = std::move(ovr);

    if (!textStyles.empty()) {
        core::JsonValue tsArr = core::JsonValue::Array{};
        for (const auto& st : textStyles) {
            core::JsonValue sj = core::JsonValue::Object{};
            sj["id"] = st.id;
            sj["name"] = st.name;
            sj["fontFamily"] = st.fontFamily;
            sj["fill"] = colorToJson(st.fill);
            core::JsonValue pj = core::JsonValue::Object{};
            for (const auto& [k, v] : st.props) pj[k] = v;
            sj["props"] = std::move(pj);
            tsArr.asArray().push_back(std::move(sj));
        }
        root["textStyles"] = std::move(tsArr);
    }

    core::JsonValue app = core::JsonValue::Object{};
    app["approved"] = approval.approved;
    app["proofHash"] = approval.proofHash;
    app["approver"] = approval.approver;
    app["timestampIso"] = approval.timestampIso;
    root["approval"] = std::move(app);
    return root;
}

std::optional<Document> Document::fromJson(const core::JsonValue& j, std::string& errorOut) {
    if (!j.isObject() || !j.contains("documentId")) {
        errorOut = "Invalid document JSON: missing documentId";
        return std::nullopt;
    }
    Document doc;
    if (j.contains("calendarSettings")) {
        const auto& settings = j.at("calendarSettings");
        auto valid = [&](const char* key, int low, int high) {
            if (!settings.contains(key) || !settings.at(key).isInt()) return false;
            auto value = settings.at(key).asInt();
            return value >= low && value <= high;
        };
        if (!valid("year", 1900, 2199) || !valid("month", 1, 12) || !valid("count", 1, 240)) {
            errorOut = "Invalid project calendar range";
            return std::nullopt;
        }
        doc.calendarSettings = settings;
    }
    doc.schemaVersion = static_cast<int>(j.contains("schemaVersion") ? j.at("schemaVersion").asInt(1) : 1);
    doc.documentId = j.at("documentId").asStringOr();
    if (j.contains("title")) doc.title = j.at("title").asStringOr();
    if (j.contains("revision")) doc.revision = static_cast<int>(j.at("revision").asInt(1));
    if (j.contains("productType")) doc.productType = parseProductType(j.at("productType").asStringOr("wall"));
    if (j.contains("holidayDatasetHash")) doc.holidayDatasetHash = j.at("holidayDatasetHash").asStringOr();
    if (j.contains("thabanDatasetHash")) doc.thabanDatasetHash = j.at("thabanDatasetHash").asStringOr();
    if (j.contains("thabanRequired")) doc.thabanRequired = j.at("thabanRequired").asBool(false);

    if (j.contains("masterPages") && j.at("masterPages").isArray()) {
        for (const auto& mp : j.at("masterPages").asArray()) {
            doc.masterPages.push_back(pageFromJson(mp));
        }
    }
    if (j.contains("pages") && j.at("pages").isArray()) {
        for (const auto& p : j.at("pages").asArray()) {
            doc.pages.push_back(pageFromJson(p));
        }
    }
    if (j.contains("textStyles") && j.at("textStyles").isArray()) {
        for (const auto& sj : j.at("textStyles").asArray()) {
            if (!sj.isObject() || !sj.contains("id")) continue;
            NamedTextStyle st;
            st.id = sj.at("id").asStringOr();
            if (st.id.empty()) continue;
            if (sj.contains("name")) st.name = sj.at("name").asStringOr();
            if (sj.contains("fontFamily")) st.fontFamily = sj.at("fontFamily").asStringOr("Noto Sans");
            if (sj.contains("fill")) st.fill = colorFromJson(sj.at("fill"));
            if (sj.contains("props") && sj.at("props").isObject()) {
                for (const auto& [k, v] : sj.at("props").asObject()) {
                    if (v.isString()) st.props[k] = v.asString();
                }
            }
            doc.textStyles.push_back(std::move(st));
        }
    }
    if (j.contains("dateStyleOverrides") && j.at("dateStyleOverrides").isObject()) {
        for (const auto& [dt, sj] : j.at("dateStyleOverrides").asObject()) {
            if (!sj.isObject()) continue;
            for (const auto& [k, v] : sj.asObject()) {
                if (v.isString()) doc.dateStyleOverrides[dt][k] = v.asString();
            }
        }
    }
    if (j.contains("approval") && j.at("approval").isObject()) {
        const auto& a = j.at("approval");
        if (a.contains("approved")) doc.approval.approved = a.at("approved").asBool(false);
        if (a.contains("proofHash")) doc.approval.proofHash = a.at("proofHash").asStringOr();
        if (a.contains("approver")) doc.approval.approver = a.at("approver").asStringOr();
        if (a.contains("timestampIso")) doc.approval.timestampIso = a.at("timestampIso").asStringOr();
    }
    return doc;
}

namespace {
bool hasOverrideKey(const DocObject& obj, const std::string& key) {
    auto it = obj.metadata.find("styleOverrides");
    if (it == obj.metadata.end() || it->second.empty()) return false;
    const std::string& list = it->second;
    size_t pos = 0;
    while (pos <= list.size()) {
        size_t comma = list.find(',', pos);
        size_t len = (comma == std::string::npos) ? (list.size() - pos) : (comma - pos);
        if (len == key.size() && list.compare(pos, len, key) == 0) return true;
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    return false;
}
} // namespace

const NamedTextStyle* Document::findTextStyle(const std::string& styleId) const {
    for (const auto& st : textStyles) {
        if (st.id == styleId) return &st;
    }
    return nullptr;
}

NamedTextStyle* Document::findTextStyleMut(const std::string& styleId) {
    for (auto& st : textStyles) {
        if (st.id == styleId) return &st;
    }
    return nullptr;
}

bool Document::applyTextStyle(DocObject& obj, const std::string& styleId) const {
    const NamedTextStyle* st = findTextStyle(styleId);
    if (!st) return false;
    obj.fontFamily = st->fontFamily;
    obj.fill = st->fill;
    for (const auto& [k, v] : st->props) {
        obj.metadata[k] = v;
    }
    obj.metadata["styleId"] = styleId;
    obj.metadata.erase("styleOverrides");
    return true;
}

int Document::redefineTextStyleFromObject(const std::string& styleId, const DocObject& srcObj) {
    NamedTextStyle* st = findTextStyleMut(styleId);
    if (!st) return 0;

    static constexpr const char* kStyleKeys[] = {
        "fontSizePt", "fontBold", "fontItalic", "fontUnderline", "fontStrike",
        "letterSpacing", "lineHeightPct", "textAlign", "textVAlign",
        "textUppercase", "textSmallCaps", "baselineShiftPt",
        "textHScale", "textVScale", "textMode", "writingMode",
        "kOnlyBlack", "textPadMm"
    };

    st->fontFamily = srcObj.fontFamily;
    st->fill = srcObj.fill;
    for (const char* key : kStyleKeys) {
        auto it = srcObj.metadata.find(key);
        if (it != srcObj.metadata.end() && !it->second.empty()) {
            st->props[key] = it->second;
        }
    }

    int updated = 0;
    for (auto& page : pages) {
        for (auto& obj : page.objects) {
            if (obj.kind != ObjectKind::Text && obj.kind != ObjectKind::VariableText) continue;
            auto itSid = obj.metadata.find("styleId");
            if (itSid == obj.metadata.end() || itSid->second != styleId) continue;

            if (!hasOverrideKey(obj, "fontFamily")) {
                obj.fontFamily = st->fontFamily;
            }
            if (!hasOverrideKey(obj, "fill")) {
                obj.fill = st->fill;
            }
            for (const auto& [k, v] : st->props) {
                if (!hasOverrideKey(obj, k)) {
                    obj.metadata[k] = v;
                }
            }
            ++updated;
        }
    }
    ++revision;
    return updated;
}

void Document::recordStyleOverride(DocObject& obj, const std::string& propKey) {
    if (propKey.empty()) return;
    auto itSid = obj.metadata.find("styleId");
    if (itSid == obj.metadata.end() || itSid->second.empty()) return;
    if (hasOverrideKey(obj, propKey)) return;
    auto& cur = obj.metadata["styleOverrides"];
    if (!cur.empty()) cur += ',';
    cur += propKey;
}

RegenerateChangeSet LayoutService::regenerate(Document& doc, const calendar::CalendarModel& model) {
    RegenerateChangeSet cs;
    doc.holidayDatasetHash = model.holidayDatasetHash;
    doc.thabanDatasetHash = model.thabanDatasetHash;
    doc.invalidateApproval();

    std::set<std::string> activePrimaryDates;
    for (const auto& m : model.months) {
        for (const auto& c : m.cells) {
            if (!c.isContext) activePrimaryDates.insert(c.date.toIsoString());
        }
    }

    // Check which date-specific overrides remain valid vs orphaned after regeneration
    for (const auto& [isoDate, _] : doc.dateStyleOverrides) {
        if (activePrimaryDates.find(isoDate) != activePrimaryDates.end()) {
            ++cs.preservedOverrides;
        } else {
            cs.orphanedOverrideDates.push_back(isoDate);
        }
    }

    // Replace semantic DateCell objects on matching month pages while preserving all shared artwork
    for (const auto& month : model.months) {
        std::string key = std::to_string(month.year) + "-" +
                          (month.month < 10 ? "0" : "") + std::to_string(month.month);
        Page* target = nullptr;
        for (auto& p : doc.pages) {
            if (p.role == "month" && p.id == "page-" + key) {
                target = &p;
                break;
            }
        }
        if (!target) {
            for (auto& p : doc.pages) {
                if (p.role == "month" &&
                    p.objects.size() < 200 &&
                    p.name.find(key) != std::string::npos) {
                    target = &p;
                    break;
                }
            }
        }
        if (!target) continue;

        // Remove old semantic DateCell objects only (keep images, logos, mastheads, frames)
        std::vector<DocObject> kept;
        for (auto& o : target->objects) {
            if (o.kind != ObjectKind::DateCell) {
                kept.push_back(std::move(o));
            }
        }

        for (const auto& cell : month.cells) {
            DocObject obj;
            std::string iso = cell.date.toIsoString();
            obj.id = target->id + "-cell-" + iso + (cell.isContext ? "-ctx" : "");
            obj.kind = ObjectKind::DateCell;
            obj.name = iso;
            obj.text = std::to_string(cell.date.day);
            obj.metadata["isoDate"] = iso;
            obj.metadata["isContext"] = cell.isContext ? "true" : "false";
            obj.metadata["row"] = std::to_string(cell.row);
            obj.metadata["col"] = std::to_string(cell.col);
            obj.metadata["holidayCount"] = std::to_string(cell.holidays.size());
            obj.metadata["thabanCount"] = std::to_string(cell.thaban.size());
            if (!cell.isContext) {
                if (auto it = doc.dateStyleOverrides.find(iso); it != doc.dateStyleOverrides.end()) {
                    for (const auto& [sk, sv] : it->second) {
                        obj.metadata["override:" + sk] = sv;
                    }
                }
            }
            kept.push_back(std::move(obj));
        }

        target->objects = std::move(kept);
        ++cs.pagesUpdated;
    }

    ++doc.revision;
    return cs;
}

} // namespace omega::document
