#include "app/version.hpp"
#include "export/pdf_exporter.hpp"
#include "export/svg_exporter.hpp"
#include "document/template_factory.hpp"
#include "ui/main_window.hpp"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFontDatabase>
#include <QImage>
#include <QScreen>
#include <QPainter>
#include <QString>
#include <QSvgRenderer>
#include <iostream>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("Omega Calendar Studio");
    app.setOrganizationName("Omega Offset Printers");
    app.setApplicationVersion(omega::studioVersion);
    app.setWindowIcon(QIcon(":/brand/calendar.png"));

    // Load bundled SIL OFL Noto Meitei Mayek, Devanagari and Bengali fonts so Windows/Linux render identically
    const QStringList fontDirs = {
        QCoreApplication::applicationDirPath() + "/resources/fonts",
        QStringLiteral("resources/fonts")
    };
    for (const QString& dirPath : fontDirs) {
        QDir dir(dirPath);
        if (!dir.exists()) continue;
        for (const QString& fileName : dir.entryList({"*.ttf", "*.otf"}, QDir::Files)) {
            QFontDatabase::addApplicationFont(dir.absoluteFilePath(fileName));
        }
    }

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    QFontDatabase::addApplicationFallbackFontFamily(QChar::Script_MeeteiMayek, "Noto Sans Meetei Mayek");
    QFontDatabase::addApplicationFallbackFontFamily(QChar::Script_Bengali, "Noto Sans Bengali");
    QFontDatabase::addApplicationFallbackFontFamily(QChar::Script_Devanagari, "Noto Sans Devanagari");
#endif

    // Optional headless verification mode: --snapshot <out_ui.png> <out_wall.pdf> <out_desk.png>
    if (argc >= 5 && QString(argv[1]) == "--snapshot") {
        omega::ui::MainWindow win;
        win.resize(1440, 900);
        win.show();
        app.processEvents();
        win.fitPage();
        app.processEvents();
        QPixmap pm = win.grab();
        if (!pm.save(QString(argv[2]), "PNG")) {
            std::cerr << "Failed to save UI snapshot\n";
            return 2;
        }

        // Export Wall Calendar multi-page PDF with real bundled Manipur 2027 datasets
        auto cal = win.calendar();
        QString err;
        omega::export_engine::SvgExportOptions opts;
        opts.thabanScript = omega::localization::LocaleId::MniMtei;
        if (!omega::export_engine::PdfExporter::exportDocumentPdf(QString(argv[3]), win.document(), cal, opts, err)) {
            std::cerr << "Failed to export Wall PDF: " << err.toStdString() << "\n";
            return 3;
        }

        // Render Desk Tent 8x6 proof PNG with real Manipur 2027 holidays & Thaban (Meitei Mayek)
        auto deskDoc = omega::document::TemplateFactory::createDocument(
            "desk-8x6-tent", "2027 Desk Tent Calendar", 2027, 1, 12,
            "Omega Offset Printers", "Imphal, Manipur • Offset & Digital Press"
        );
        std::string svg = omega::export_engine::SvgExporter::exportPage(deskDoc, 0, cal, opts);
        QSvgRenderer renderer(QByteArray(svg.data(), static_cast<int>(svg.size())));
        QSize sz = renderer.defaultSize().scaled(1600, 1200, Qt::KeepAspectRatio);
        QImage img(sz, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::white);
        QPainter painter(&img);
        renderer.render(&painter);
        painter.end();
        if (!img.save(QString(argv[4]), "PNG")) {
            std::cerr << "Failed to save Desk proof PNG\n";
            return 4;
        }
        std::cout << "Snapshots exported successfully.\n";
        return 0;
    }

    app.setProperty("studioUpdates", true);
    omega::ui::MainWindow win;
    const auto available = win.screen()->availableGeometry().size();
    win.resize(QSize(1440, 900).boundedTo(available - QSize(20, 50)));
    win.show();
    return app.exec();
}
