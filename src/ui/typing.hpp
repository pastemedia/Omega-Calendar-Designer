#pragma once
#include <QString>
#include <optional>
class QWidget;
class QLineEdit;

namespace omega::ui {
enum class KeyboardScript { Mayek, Bengali, Hindi };
QString phoneticInput(QStringView roman, KeyboardScript script);
std::optional<QString> composeText(QWidget* parent, const QString& initial, bool singleLine = false);
void enableKeyboard(QLineEdit* field);
}
