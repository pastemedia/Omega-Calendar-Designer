#pragma once

#include "calendar/civil_date.hpp"
#include "core/json.hpp"
#include "document/geometry.hpp"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace omega::document {

enum class ColorSpace {
    CMYK,
    Spot,
    RGB
};

struct Color {
    ColorSpace space = ColorSpace::CMYK;
    double c = 0.0, m = 0.0, y = 0.0, k = 1.0; // 0..1 for CMYK
    std::string spotName;
    uint8_t r = 0, g = 0, b = 0; // for RGB / fallback preview
    double tint = 1.0;
};

enum class ObjectKind {
    Group,
    Path,
    Rect,
    Ellipse,
    Text,
    Image,
    ClipMask,
    CalendarGrid,
    DateCell,
    Legend,
    VariableText,
    Guide,
    FinishingMark
};

struct Transform2D {
    double a = 1.0, b = 0.0, c = 0.0, d = 1.0;
    double tx = 0.0, ty = 0.0;
};

struct DocObject {
    std::string id;
    std::string parentId;
    ObjectKind kind = ObjectKind::Rect;
    std::string name;
    RectUm bounds;
    Transform2D transform;
    int zOrder = 0;
    bool visible = true;
    bool locked = false;
    bool mandatoryLabel = false;
    Color fill;
    std::optional<Color> stroke;
    Micrometre strokeWidthUm = 0;
    double opacity = 1.0;
    std::string text;
    std::string variableKey;   // for VariableText (batch client branding)
    std::string assetPath;     // for Image (e.g. assets/<sha256>.png)
    int imagePixelW = 0;
    int imagePixelH = 0;
    std::string fontFamily;
    std::string localeTag;
    std::map<std::string, std::string> metadata;
};

struct Page {
    std::string id;
    std::string name;
    std::string role; // "cover", "month", "back", "stand"
    std::string masterPageId;
    PageBoxes boxes;
    std::vector<DocObject> objects;
};

struct ApprovalRecord {
    bool approved = false;
    std::string proofHash;
    std::string approver;
    std::string timestampIso;
};

struct NamedTextStyle {
    std::string id;
    std::string name;
    std::string fontFamily = "Noto Sans";
    Color fill;
    std::map<std::string, std::string> props;
};

struct Document {
    std::string documentId;
    std::string title;
    int schemaVersion = 1;
    int revision = 1;
    ProductType productType = ProductType::Wall;
    core::JsonValue calendarSettings; // Absent in legacy projects
    std::string holidayDatasetHash;
    std::string thabanDatasetHash;
    std::string holidayCsv;
    std::string thabanCsv;
    bool thabanRequired = false;
    std::vector<Page> masterPages;
    std::vector<Page> pages;
    std::vector<NamedTextStyle> textStyles;
    // Keyed by ISO date "YYYY-MM-DD" for date-specific style overrides across regeneration
    std::map<std::string, std::map<std::string, std::string>> dateStyleOverrides;
    std::map<std::string, std::string> assets; // logical path -> raw bytes
    ApprovalRecord approval;

    void invalidateApproval() {
        approval.approved = false;
        approval.proofHash.clear();
    }

    const NamedTextStyle* findTextStyle(const std::string& styleId) const;
    NamedTextStyle* findTextStyleMut(const std::string& styleId);
    bool applyTextStyle(DocObject& obj, const std::string& styleId) const;
    int redefineTextStyleFromObject(const std::string& styleId, const DocObject& srcObj);
    static void recordStyleOverride(DocObject& obj, const std::string& propKey);

    core::JsonValue toJson() const;
    static std::optional<Document> fromJson(const core::JsonValue& json, std::string& errorOut);
};

struct RegenerateChangeSet {
    int pagesUpdated = 0;
    int preservedOverrides = 0;
    std::vector<std::string> orphanedOverrideDates;
};

class LayoutService {
public:
    static RegenerateChangeSet regenerate(Document& doc, const calendar::CalendarModel& model);
};

std::string toString(ObjectKind k);
std::string toString(ProductType t);

} // namespace omega::document
