#pragma once

#include "document/document_model.hpp"

#include <QUndoCommand>
#include <functional>

namespace omega::ui {

// Lightweight layout snapshot that omits heavy immutable asset/CSV blobs from undo history.
struct DocumentLayoutSnapshot {
    std::string title;
    int revision = 1;
    std::string holidayDatasetHash;
    std::string thabanDatasetHash;
    std::vector<document::Page> masterPages;
    std::vector<document::Page> pages;
    std::vector<document::NamedTextStyle> textStyles;
    std::map<std::string, std::map<std::string, std::string>> dateStyleOverrides;
    core::JsonValue calendarSettings;
    document::ApprovalRecord approval;
    // Only calendar actions need to restore the editor's generation inputs.
    std::function<void()> restoreCalendar{};

    static DocumentLayoutSnapshot capture(const document::Document& doc) {
        return {
            doc.title,
            doc.revision,
            doc.holidayDatasetHash,
            doc.thabanDatasetHash,
            doc.masterPages,
            doc.pages,
            doc.textStyles,
            doc.dateStyleOverrides,
            doc.calendarSettings,
            doc.approval
        };
    }

    void restoreInto(document::Document& doc) const {
        doc.title = title;
        doc.revision = revision;
        doc.holidayDatasetHash = holidayDatasetHash;
        doc.thabanDatasetHash = thabanDatasetHash;
        doc.masterPages = masterPages;
        doc.pages = pages;
        doc.textStyles = textStyles;
        doc.dateStyleOverrides = dateStyleOverrides;
        doc.calendarSettings=calendarSettings;
        doc.approval = approval;
        if (restoreCalendar) restoreCalendar();
    }
};

class MutateDocumentCommand : public QUndoCommand {
public:
    MutateDocumentCommand(
        const QString& text,
        document::Document* doc,
        DocumentLayoutSnapshot beforeState,
        DocumentLayoutSnapshot afterState,
        std::function<void()> onApplied
    )
        : QUndoCommand(text),
          doc_(doc),
          before_(std::move(beforeState)),
          after_(std::move(afterState)),
          onApplied_(std::move(onApplied)) {}

    void undo() override {
        if (!doc_) return;
        before_.restoreInto(*doc_);
        if (onApplied_) onApplied_();
    }

    void redo() override {
        if (!doc_) return;
        // Skip redundant work on initial QUndoStack::push() since caller already mutated *doc_
        if (firstRedo_) {
            firstRedo_ = false;
            return;
        }
        after_.restoreInto(*doc_);
        if (onApplied_) onApplied_();
    }

private:
    document::Document* doc_ = nullptr;
    DocumentLayoutSnapshot before_;
    DocumentLayoutSnapshot after_;
    std::function<void()> onApplied_;
    bool firstRedo_ = true;
};

} // namespace omega::ui
