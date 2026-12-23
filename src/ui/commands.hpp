#pragma once

#include "document/document_model.hpp"

#include <QUndoCommand>
#include <functional>

namespace omega::ui {

class MutateDocumentCommand : public QUndoCommand {
public:
    MutateDocumentCommand(
        const QString& text,
        document::Document* doc,
        document::Document beforeState,
        document::Document afterState,
        std::function<void()> onApplied
    )
        : QUndoCommand(text),
          doc_(doc),
          before_(std::move(beforeState)),
          after_(std::move(afterState)),
          onApplied_(std::move(onApplied)) {}

    void undo() override {
        if (!doc_) return;
        *doc_ = before_;
        if (onApplied_) onApplied_();
    }

    void redo() override {
        if (!doc_) return;
        *doc_ = after_;
        if (onApplied_) onApplied_();
    }

private:
    document::Document* doc_ = nullptr;
    document::Document before_;
    document::Document after_;
    std::function<void()> onApplied_;
};

} // namespace omega::ui
