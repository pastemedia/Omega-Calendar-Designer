#pragma once

#include <QString>

namespace omega::ui {

inline QString darkThemeQss() {
    return QStringLiteral(R"QSS(
        QMainWindow, QDialog {
            background-color: #14161c;
            color: #e2e8f0;
        }
        QMenuBar {
            background-color: #0e1015;
            color: #cbd5e1;
            border-bottom: 1px solid #232834;
            padding: 3px 8px;
        }
        QMenuBar::item {
            padding: 4px 10px;
            border-radius: 4px;
        }
        QMenuBar::item:selected {
            background-color: #2563eb;
            color: #ffffff;
        }
        QMenu {
            background-color: #1c2029;
            color: #e2e8f0;
            border: 1px solid #2f3646;
            border-radius: 6px;
            padding: 5px;
        }
        QMenu::item {
            padding: 6px 22px;
            border-radius: 4px;
        }
        QMenu::item:selected {
            background-color: #2563eb;
            color: #ffffff;
        }
        QToolBar {
            background-color: #111319;
            border: 1px solid #202530;
            spacing: 5px;
            padding: 5px;
        }
        QToolButton {
            background-color: transparent;
            color: #cbd5e1;
            border: 1px solid transparent;
            border-radius: 6px;
            padding: 6px 10px;
            font-size: 11px;
            font-weight: 600;
        }
        QToolButton:hover {
            background-color: #1f2532;
            border-color: #30394d;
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
            background-color: #111319;
            padding: 7px 12px;
            border-bottom: 1px solid #232834;
            border-top: 1px solid #232834;
            font-size: 12px;
        }
        QWidget#dockBody {
            background-color: #181b22;
        }
        QLabel {
            color: #e2e8f0;
        }
        QLineEdit, QSpinBox, QDoubleSpinBox, QComboBox, QTextEdit, QPlainTextEdit {
            background-color: #0e1015;
            color: #f1f5f9;
            border: 1px solid #2c3342;
            border-radius: 5px;
            padding: 4px 7px;
        }
        QLineEdit:hover, QSpinBox:hover, QDoubleSpinBox:hover, QComboBox:hover {
            border-color: #3e485c;
        }
        QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus, QComboBox:focus {
            border-color: #3b82f6;
        }
        QPushButton {
            background-color: #2563eb;
            color: #ffffff;
            border: 1px solid #2563eb;
            border-radius: 6px;
            padding: 6px 12px;
            font-weight: 600;
        }
        QPushButton:hover {
            background-color: #1d4ed8;
            border-color: #3b82f6;
        }
        QPushButton:pressed {
            background-color: #1e40af;
        }
        QPushButton#secondaryBtn {
            background-color: #232834;
            color: #e2e8f0;
            border: 1px solid #323949;
        }
        QPushButton#secondaryBtn:hover {
            background-color: #2d3444;
            border-color: #454f66;
        }
        QPushButton#dangerBtn {
            background-color: #b91c1c;
            border-color: #dc2626;
        }
        QPushButton#dangerBtn:hover {
            background-color: #991b1b;
        }
        QListWidget, QTableWidget {
            background-color: #111319;
            color: #e2e8f0;
            border: 1px solid #232834;
            border-radius: 5px;
            gridline-color: #1e232e;
            alternate-background-color: #161922;
        }
        QListWidget::item {
            padding: 5px 8px;
            border-radius: 4px;
        }
        QListWidget::item:hover {
            background-color: #1d2330;
        }
        QListWidget::item:selected, QTableWidget::item:selected {
            background-color: #2563eb;
            color: #ffffff;
        }
        QHeaderView::section {
            background-color: #191d26;
            color: #cbd5e1;
            padding: 5px 7px;
            border: 1px solid #232834;
            font-weight: 600;
        }
        QTabWidget::pane {
            border: 1px solid #232834;
            background-color: #181b22;
            border-radius: 4px;
        }
        QTabBar::tab {
            background-color: #111319;
            color: #94a3b8;
            padding: 7px 11px;
            border: 1px solid #202530;
            border-bottom: none;
            font-weight: 600;
            font-size: 11px;
        }
        QTabBar::tab:hover {
            color: #e2e8f0;
            background-color: #191d27;
        }
        QTabBar::tab:selected {
            background-color: #181b22;
            color: #ffffff;
            border-top: 2px solid #3b82f6;
        }
        QStatusBar {
            background-color: #0e1015;
            color: #94a3b8;
            border-top: 1px solid #232834;
            font-size: 11px;
            padding: 2px 6px;
        }
        QScrollBar:vertical {
            background: #111319;
            width: 10px;
            border-radius: 5px;
        }
        QScrollBar::handle:vertical {
            background: #2f3646;
            border-radius: 5px;
            min-height: 28px;
        }
        QScrollBar::handle:vertical:hover {
            background: #475569;
        }
        QScrollBar:horizontal {
            background: #111319;
            height: 10px;
            border-radius: 5px;
        }
        QScrollBar::handle:horizontal {
            background: #2f3646;
            border-radius: 5px;
            min-width: 28px;
        }
        QScrollBar::handle:horizontal:hover {
            background: #475569;
        }
        QScrollBar::add-line, QScrollBar::sub-line {
            width: 0px;
            height: 0px;
        }
        QToolTip {
            background-color: #0e1015;
            color: #f8fafc;
            border: 1px solid #3b82f6;
            padding: 5px 8px;
            border-radius: 4px;
            font-size: 11px;
        }
        QGroupBox {
            border: 1px solid #29303d;
            border-radius: 6px;
            margin-top: 10px;
            padding-top: 8px;
            color: #cbd5e1;
            font-weight: 600;
        }
        QGroupBox::title {
            subcontrol-origin: margin;
            left: 10px;
            padding: 0 5px;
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
        QToolBar { background-color: #ffffff; border: 1px solid #cbd5e1; spacing: 5px; padding: 5px; }
        QToolButton { color: #1e293b; border-radius: 6px; padding: 6px 10px; font-weight: 600; }
        QToolButton:hover { background-color: #e2e8f0; }
        QToolButton:checked { background-color: #2563eb; color: #ffffff; }
        QDockWidget::title { background-color: #e2e8f0; color: #0f172a; padding: 7px 12px; }
        QWidget#dockBody { background-color: #f8fafc; }
        QPushButton { background-color: #2563eb; color: #ffffff; border-radius: 6px; padding: 6px 12px; font-weight: 600; }
        QPushButton:hover { background-color: #1d4ed8; }
        QPushButton#secondaryBtn { background-color: #ffffff; color: #0f172a; border: 1px solid #cbd5e1; }
        QStatusBar { background-color: #ffffff; color: #475569; border-top: 1px solid #cbd5e1; }
    )QSS");
}

} // namespace omega::ui
