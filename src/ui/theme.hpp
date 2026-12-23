#pragma once

#include <QString>

namespace omega::ui {

inline QString darkThemeQss() {
    return QStringLiteral(R"QSS(
        QMainWindow, QDialog {
            background-color: #181a20;
            color: #e2e8f0;
        }
        QMenuBar {
            background-color: #111318;
            color: #e2e8f0;
            border-bottom: 1px solid #2a2f3a;
            padding: 2px 6px;
        }
        QMenuBar::item:selected {
            background-color: #2563eb;
            border-radius: 4px;
        }
        QMenu {
            background-color: #1f232d;
            color: #e2e8f0;
            border: 1px solid #333a48;
            padding: 4px;
        }
        QMenu::item {
            padding: 6px 20px;
            border-radius: 4px;
        }
        QMenu::item:selected {
            background-color: #2563eb;
        }
        QToolBar {
            background-color: #13151b;
            border: 1px solid #252a34;
            spacing: 4px;
            padding: 4px;
        }
        QToolButton {
            background-color: transparent;
            color: #cbd5e1;
            border: 1px solid transparent;
            border-radius: 5px;
            padding: 6px 8px;
            font-size: 11px;
            font-weight: 600;
        }
        QToolButton:hover {
            background-color: #232834;
            color: #ffffff;
        }
        QToolButton:checked {
            background-color: #2563eb;
            color: #ffffff;
            border-color: #3b82f6;
        }
        QDockWidget {
            color: #e2e8f0;
            font-weight: 600;
        }
        QDockWidget::title {
            background-color: #13151b;
            padding: 6px 10px;
            border-bottom: 1px solid #252a34;
            border-top: 1px solid #252a34;
        }
        QWidget#dockBody {
            background-color: #1c1f27;
        }
        QLabel {
            color: #e2e8f0;
        }
        QLineEdit, QSpinBox, QDoubleSpinBox, QComboBox, QTextEdit, QPlainTextEdit {
            background-color: #111318;
            color: #f1f5f9;
            border: 1px solid #333a48;
            border-radius: 4px;
            padding: 4px 6px;
        }
        QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus, QComboBox:focus {
            border-color: #3b82f6;
        }
        QPushButton {
            background-color: #2563eb;
            color: #ffffff;
            border: none;
            border-radius: 5px;
            padding: 6px 12px;
            font-weight: 600;
        }
        QPushButton:hover {
            background-color: #1d4ed8;
        }
        QPushButton#secondaryBtn {
            background-color: #2a2f3c;
            color: #e2e8f0;
            border: 1px solid #3c4354;
        }
        QPushButton#secondaryBtn:hover {
            background-color: #343b4b;
        }
        QPushButton#dangerBtn {
            background-color: #b91c1c;
        }
        QListWidget, QTableWidget {
            background-color: #14171e;
            color: #e2e8f0;
            border: 1px solid #2a2f3a;
            gridline-color: #232834;
            alternate-background-color: #191d26;
        }
        QListWidget::item:selected, QTableWidget::item:selected {
            background-color: #1d4ed8;
            color: #ffffff;
        }
        QHeaderView::section {
            background-color: #1e222b;
            color: #cbd5e1;
            padding: 5px;
            border: 1px solid #2a2f3a;
            font-weight: 600;
        }
        QTabWidget::pane {
            border: 1px solid #2a2f3a;
            background-color: #1c1f27;
        }
        QTabBar::tab {
            background-color: #14171e;
            color: #94a3b8;
            padding: 6px 12px;
            border: 1px solid #252a34;
            border-bottom: none;
        }
        QTabBar::tab:selected {
            background-color: #1c1f27;
            color: #ffffff;
            border-top: 2px solid #3b82f6;
        }
        QStatusBar {
            background-color: #111318;
            color: #94a3b8;
            border-top: 1px solid #252a34;
            font-size: 11px;
        }
        QGroupBox {
            border: 1px solid #2d3340;
            border-radius: 5px;
            margin-top: 10px;
            padding-top: 8px;
            color: #cbd5e1;
            font-weight: 600;
        }
        QGroupBox::title {
            subcontrol-origin: margin;
            left: 10px;
            padding: 0 4px;
        }
        QCheckBox {
            color: #e2e8f0;
            spacing: 6px;
        }
    )QSS");
}

inline QString lightThemeQss() {
    return QStringLiteral(R"QSS(
        QMainWindow, QDialog { background-color: #f1f5f9; color: #0f172a; }
        QMenuBar { background-color: #ffffff; color: #0f172a; border-bottom: 1px solid #cbd5e1; }
        QToolBar { background-color: #ffffff; border: 1px solid #cbd5e1; spacing: 4px; padding: 4px; }
        QToolButton { color: #1e293b; border-radius: 5px; padding: 6px 8px; font-weight: 600; }
        QToolButton:checked { background-color: #2563eb; color: #ffffff; }
        QDockWidget::title { background-color: #e2e8f0; color: #0f172a; padding: 6px 10px; }
        QPushButton { background-color: #2563eb; color: #ffffff; border-radius: 5px; padding: 6px 12px; font-weight: 600; }
        QPushButton#secondaryBtn { background-color: #ffffff; color: #0f172a; border: 1px solid #cbd5e1; }
        QStatusBar { background-color: #ffffff; color: #475569; border-top: 1px solid #cbd5e1; }
    )QSS");
}

} // namespace omega::ui
