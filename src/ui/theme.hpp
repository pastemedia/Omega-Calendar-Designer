#pragma once

#include <QString>

namespace omega::ui {

inline QString darkThemeQss() {
    return QStringLiteral(R"QSS(
        QMainWindow, QDialog {
            background-color: #1e1e1e;
            color: #e5e7eb;
            font-size: 12px;
        }
        QMenuBar {
            background-color: #181818;
            color: #d4d4d8;
            border-bottom: 1px solid #303030;
            padding: 2px 6px;
            font-size: 12px;
        }
        QMenuBar::item {
            padding: 3px 9px;
            border-radius: 3px;
        }
        QMenuBar::item:selected {
            background-color: #2563eb;
            color: #ffffff;
        }
        QMenu {
            background-color: #262626;
            color: #e5e7eb;
            border: 1px solid #3a3a3a;
            border-radius: 5px;
            padding: 4px;
            font-size: 12px;
        }
        QMenu::item {
            padding: 5px 22px 5px 12px;
            border-radius: 3px;
        }
        QMenu::item:selected {
            background-color: #2563eb;
            color: #ffffff;
        }
        QMenu::separator {
            height: 1px;
            background: #3a3a3a;
            margin: 4px 6px;
        }
        QToolBar {
            background-color: #262626;
            border: 1px solid #333333;
            spacing: 2px;
            padding: 3px 4px;
        }
        QToolBar#toolRail {
            background-color: #262626;
            border-right: 1px solid #383838;
            border-top: none;
            border-bottom: none;
            border-left: none;
            spacing: 3px;
            padding: 6px 4px;
        }
        QToolBar#optionsBar {
            background-color: #2b2b2b;
            border-bottom: 1px solid #383838;
            border-top: none;
            border-left: none;
            border-right: none;
            spacing: 3px;
            padding: 3px 6px;
        }
        QToolButton {
            background-color: transparent;
            color: #d4d4d8;
            border: 1px solid transparent;
            border-radius: 4px;
            padding: 3px 5px;
            font-size: 11px;
            font-weight: 600;
        }
        QToolButton:hover {
            background-color: #383838;
            border-color: #4a4a4a;
            color: #ffffff;
        }
        QToolButton:checked, QToolButton#ctxToggle:checked {
            background-color: #2563eb;
            color: #ffffff;
            border-color: #3b82f6;
        }
        QToolButton#ctxToggle {
            background-color: #1f1f1f;
            color: #d4d4d8;
            border: 1px solid #3a3a3a;
            border-radius: 4px;
            padding: 2px 7px;
            font-size: 11px;
            font-weight: 600;
        }
        QToolButton#ctxToggle:hover {
            background-color: #333333;
            border-color: #525252;
            color: #ffffff;
        }
        QToolButton#accentToolBtn {
            background-color: #2563eb;
            color: #ffffff;
            border: 1px solid #3b82f6;
            border-radius: 4px;
            padding: 3px 8px;
            font-size: 11px;
            font-weight: 700;
        }
        QToolButton#accentToolBtn:hover {
            background-color: #1d4ed8;
        }
        QDockWidget {
            color: #e5e7eb;
            font-weight: 600;
            font-size: 11px;
        }
        QDockWidget::title {
            background-color: #202020;
            padding: 5px 10px;
            border-bottom: 1px solid #333333;
            border-top: 1px solid #333333;
            font-size: 11px;
            color: #d4d4d8;
        }
        QWidget#dockBody, QWidget#ctxBar {
            background-color: #262626;
        }
        QScrollArea#propsScroll {
            background-color: #262626;
            border: none;
        }
        QScrollArea#propsScroll > QWidget > QWidget {
            background-color: #262626;
        }
        QSplitter::handle {
            background-color: #3a3a3a;
            height: 2px;
            width: 2px;
        }
        QLabel {
            color: #e5e7eb;
            font-size: 11px;
        }
        QLabel#pageDetails { color: #cbd5e1; }
        QLabel#sectionHdr {
            color: #9ca3af;
            font-size: 10px;
            font-weight: 700;
            text-transform: uppercase;
            letter-spacing: 0.6px;
        }
        QLineEdit, QSpinBox, QDoubleSpinBox, QComboBox, QTextEdit, QPlainTextEdit {
            background-color: #1a1a1a;
            color: #f3f4f6;
            border: 1px solid #3a3a3a;
            border-radius: 4px;
            padding: 3px 6px;
            font-size: 11px;
        }
        QLineEdit:hover, QSpinBox:hover, QDoubleSpinBox:hover, QComboBox:hover {
            border-color: #525252;
        }
        QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus, QComboBox:focus {
            border-color: #3b82f6;
        }
        QSlider::groove:horizontal {
            background: #1a1a1a;
            height: 4px;
            border-radius: 2px;
            border: 1px solid #3a3a3a;
        }
        QSlider::sub-page:horizontal {
            background: #3b82f6;
            height: 4px;
            border-radius: 2px;
        }
        QSlider::handle:horizontal {
            background: #e5e7eb;
            border: 1px solid #2563eb;
            width: 12px;
            height: 12px;
            margin: -5px 0;
            border-radius: 6px;
        }
        QSlider::handle:horizontal:hover {
            background: #ffffff;
        }
        QPushButton {
            background-color: #2563eb;
            color: #ffffff;
            border: 1px solid #2563eb;
            border-radius: 4px;
            padding: 4px 10px;
            font-size: 11px;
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
            background-color: #323232;
            color: #e5e7eb;
            border: 1px solid #444444;
        }
        QPushButton#secondaryBtn:hover {
            background-color: #3d3d3d;
            border-color: #5a5a5a;
        }
        QPushButton#dangerBtn {
            background-color: #b91c1c;
            border-color: #dc2626;
        }
        QPushButton#dangerBtn:hover {
            background-color: #991b1b;
        }
        QPushButton#swatchChip {
            border: 1px solid #6b7280;
            border-radius: 4px;
            padding: 0px;
        }
        QPushButton#swatchChip:hover {
            border-color: #93c5fd;
        }
        QToolBar#toolRail QToolButton {
            font-size: 11px; padding: 2px 1px; min-width: 68px;
        }
        QTreeWidget::item { padding: 4px; }
        QTreeWidget::item:selected { background-color: #2356ae; color: white; }
        QListWidget, QTableWidget, QTreeWidget {
            background-color: #1c1c1c;
            color: #e5e7eb;
            border: 1px solid #333333;
            border-radius: 4px;
            gridline-color: #2d2d2d;
            alternate-background-color: #222222;
            font-size: 11px;
        }
        QListWidget::item {
            padding: 4px 6px;
            border-radius: 3px;
        }
        QListWidget::item:hover {
            background-color: #2f2f2f;
        }
        QListWidget::item:selected, QTableWidget::item:selected {
            background-color: #2563eb;
            color: #ffffff;
        }
        QHeaderView::section {
            background-color: #262626;
            color: #d4d4d8;
            padding: 4px 7px;
            border: 1px solid #333333;
            font-weight: 600;
            font-size: 11px;
        }
        QTabWidget::pane {
            border: 1px solid #333333;
            border-top: none;
            background-color: #262626;
        }
        QTabBar::tab {
            background-color: #1e1e1e;
            color: #9ca3af;
            padding: 5px 10px;
            border: 1px solid #2e2e2e;
            border-bottom: none;
            font-weight: 600;
            font-size: 11px;
        }
        QTabBar::tab:hover {
            color: #e5e7eb;
            background-color: #2a2a2a;
        }
        QTabBar::tab:selected {
            background-color: #262626;
            color: #ffffff;
            border-top: 2px solid #3b82f6;
        }
        QStatusBar {
            background-color: #181818;
            color: #a1a1aa;
            border-top: 1px solid #303030;
            font-size: 11px;
            padding: 1px 6px;
        }
        QScrollBar:vertical {
            background: #1c1c1c;
            width: 8px;
            border-radius: 4px;
        }
        QScrollBar::handle:vertical {
            background: #404040;
            border-radius: 4px;
            min-height: 24px;
        }
        QScrollBar::handle:vertical:hover {
            background: #525252;
        }
        QScrollBar:horizontal {
            background: #1c1c1c;
            height: 8px;
            border-radius: 4px;
        }
        QScrollBar::handle:horizontal {
            background: #404040;
            border-radius: 4px;
            min-width: 24px;
        }
        QScrollBar::handle:horizontal:hover {
            background: #525252;
        }
        QScrollBar::add-line, QScrollBar::sub-line {
            width: 0px;
            height: 0px;
        }
        QToolTip {
            background-color: #181818;
            color: #f8fafc;
            border: 1px solid #3b82f6;
            padding: 4px 7px;
            border-radius: 4px;
            font-size: 11px;
        }
        QGroupBox {
            border: 1px solid #363636;
            border-radius: 5px;
            margin-top: 8px;
            padding: 8px 6px 6px 6px;
            color: #9ca3af;
            font-weight: 700;
            font-size: 10px;
            background-color: #232323;
        }
        QGroupBox::title {
            subcontrol-origin: margin;
            left: 8px;
            padding: 0 4px;
        }
        QCheckBox {
            color: #e5e7eb;
            spacing: 5px;
            font-size: 11px;
        }
    )QSS");
}

inline QString lightThemeQss() {
    return QStringLiteral(R"QSS(
        QMainWindow, QDialog { background-color: #f1f5f9; color: #0f172a; font-size: 12px; }
        QMenuBar { background-color: #ffffff; color: #0f172a; border-bottom: 1px solid #cbd5e1; }
        QToolBar { background-color: #f8fafc; border: 1px solid #cbd5e1; spacing: 3px; padding: 3px; }
        QToolButton { color: #1e293b; border-radius: 4px; padding: 3px 6px; font-size: 11px; font-weight: 600; }
        QToolButton:hover { background-color: #e2e8f0; }
        QToolBar#toolRail QToolButton { min-width: 68px; padding: 2px 1px; }
        QLabel#pageDetails { color: #334155; }
        QTreeWidget::item { padding: 4px; }
        QTreeWidget::item:selected { background-color: #2563eb; color: white; }
        QToolButton:checked, QToolButton#ctxToggle:checked { background-color: #2563eb; color: #ffffff; border-color: #3b82f6; }
        QToolButton#ctxToggle { background-color: #ffffff; color: #1e293b; border: 1px solid #cbd5e1; border-radius: 4px; padding: 2px 7px; font-size: 11px; font-weight: 600; }
        QToolButton#accentToolBtn { background-color: #2563eb; color: #ffffff; border: 1px solid #3b82f6; border-radius: 4px; padding: 3px 8px; font-size: 11px; font-weight: 700; }
        QDockWidget::title { background-color: #e2e8f0; color: #0f172a; padding: 5px 10px; font-size: 11px; }
        QWidget#dockBody, QWidget#ctxBar { background-color: #f8fafc; }
        QScrollArea#propsScroll { background-color: #f8fafc; border: none; }
        QScrollArea#propsScroll > QWidget > QWidget { background-color: #f8fafc; }
        QSplitter::handle { background-color: #cbd5e1; height: 2px; width: 2px; }
        QSlider::groove:horizontal { background: #e2e8f0; height: 4px; border-radius: 2px; }
        QSlider::sub-page:horizontal { background: #2563eb; height: 4px; border-radius: 2px; }
        QSlider::handle:horizontal { background: #ffffff; border: 1px solid #2563eb; width: 12px; height: 12px; margin: -4px 0; border-radius: 6px; }
        QPushButton { background-color: #2563eb; color: #ffffff; border-radius: 4px; padding: 4px 10px; font-size: 11px; font-weight: 600; }
        QPushButton:hover { background-color: #1d4ed8; }
        QPushButton#secondaryBtn { background-color: #ffffff; color: #0f172a; border: 1px solid #cbd5e1; }
        QPushButton#dangerBtn { background-color: #dc2626; color: #ffffff; border: 1px solid #b91c1c; }
        QPushButton#swatchChip { border: 1px solid #64748b; border-radius: 4px; padding: 0px; }
        QGroupBox { border: 1px solid #cbd5e1; border-radius: 5px; margin-top: 8px; padding: 8px 6px 6px 6px; color: #475569; font-weight: 700; font-size: 10px; background-color: #ffffff; }
        QGroupBox::title { subcontrol-origin: margin; left: 8px; padding: 0 4px; }
        QStatusBar { background-color: #ffffff; color: #475569; border-top: 1px solid #cbd5e1; font-size: 11px; }
    )QSS");
}

} // namespace omega::ui
