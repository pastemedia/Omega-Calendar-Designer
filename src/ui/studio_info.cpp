#include "ui/studio_info.hpp"
#include <QAction>
#include <QApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QVBoxLayout>

namespace omega::ui {
namespace {
const QString releases = "https://github.com/pastemedia/Omega-Calendar-Designer/releases";
constexpr auto autoKey = "updates/automatic";
constexpr auto lastKey = "updates/lastCheck";
constexpr qint64 maxInstaller = 256 * 1024 * 1024;

void showAbout(QWidget* owner) {
    QDialog dialog(owner);
    dialog.setWindowTitle("About Omega Calendar Studio");
    dialog.setObjectName("studioAbout");
    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(24, 22, 24, 18);
    layout->setSpacing(14);
    auto* row = new QHBoxLayout;
    auto* logo = new QLabel;
    logo->setPixmap(QIcon(":/brand/calendar.png").pixmap(72, 72));
    row->addWidget(logo);
    row->addSpacing(10);
    row->addWidget(new QLabel("<h2>Omega Calendar Studio</h2>Version " + qApp->applicationVersion()), 1);
    layout->addLayout(row);
    layout->addWidget(new QLabel("Design multilingual calendars and prepare them for print."));
    layout->addWidget(new QLabel("<b>Author</b> &nbsp; SB Luwang<br><b>Publisher</b> &nbsp; Omega Offset Printers"));
    layout->addWidget(new QLabel("Built with Qt " + QString::fromLatin1(qVersion())));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto* notes = buttons->addButton("Release notes", QDialogButtonBox::ActionRole);
    QObject::connect(notes, &QPushButton::clicked, &dialog, [] { QDesktopServices::openUrl(QUrl(releases)); });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.exec();
}

class StudioUpdater final : public QObject {
    QWidget* owner;
    QNetworkAccessManager network;
    bool busy = false;

    QNetworkReply* request(const QUrl& url, qint64 limit) {
        QNetworkRequest req(url);
        req.setHeader(QNetworkRequest::UserAgentHeader, "OmegaCalendarStudio/" + qApp->applicationVersion());
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        req.setTransferTimeout(30000);
        auto* reply = network.get(req);
        reply->setReadBufferSize(limit + 1);
        connect(reply, &QNetworkReply::readyRead, reply, [reply, limit] {
            if (reply->bytesAvailable() > limit) reply->abort();
        });
        connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
        return reply;
    }

#ifdef Q_OS_WIN
    void download(StudioRelease release) {
        auto* progress = new QProgressDialog("Downloading the Windows installer…", "Cancel", 0, 100, owner);
        progress->setWindowTitle("Software update");
        progress->setAutoClose(false);
        progress->setWindowModality(Qt::WindowModal);
        progress->setMinimumDuration(0);
        busy = true;
        auto* reply = request(release.installer, release.size);
        connect(progress, &QProgressDialog::canceled, reply, &QNetworkReply::abort);
        connect(reply, &QNetworkReply::downloadProgress, progress, [progress, release](qint64 n, qint64) {
            progress->setValue(int(qMin<qint64>(99, n * 100 / release.size)));
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply, release, progress] {
            busy = false;
            progress->hide();
            progress->deleteLater();
            if (progress->wasCanceled()) return;
            const auto bytes = reply->readAll();
            if (reply->error() != QNetworkReply::NoError || !release.verifies(bytes)) {
                QMessageBox::warning(owner, "Update failed", "The installer could not be downloaded and verified. Please try again.");
                return;
            }
            if (QMessageBox::question(owner, "Install update",
                "The installer is verified. Close Studio and start setup? You can save changes before closing.",
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
            QTemporaryDir dir;
            QFile file(dir.filePath(release.installer.fileName()));
            if (!dir.isValid() || !file.open(QIODevice::WriteOnly | QIODevice::NewOnly) ||
                file.write(bytes) != bytes.size() || !file.flush()) {
                QMessageBox::warning(owner, "Update failed", "Could not save the installer to the temporary folder.");
                return;
            }
            file.close();
            if (!owner->close()) return;
            if (QProcess::startDetached(file.fileName(), QStringList{})) {
                dir.setAutoRemove(false);
            } else {
                owner->show();
                QMessageBox::warning(owner, "Update failed", "Setup could not start. Download the installer from GitHub Releases.");
            }
        });
    }
#endif

public:
    explicit StudioUpdater(QWidget* window) : QObject(window), owner(window) {}
    void check(bool manual) {
        if (busy) {
            if (manual) QMessageBox::information(owner, "Software update", "An update check or download is already in progress.");
            return;
        }
        QSettings settings;
        const auto now = QDateTime::currentSecsSinceEpoch();
        const auto elapsed = now - settings.value(lastKey, 0).toLongLong();
        if (!manual && (!settings.value(autoKey, true).toBool() || (elapsed >= 0 && elapsed < 86400))) return;
        settings.setValue(lastKey, now);
        busy = true;
        auto* reply = request(QUrl("https://api.github.com/repos/pastemedia/Omega-Calendar-Designer/releases/latest"), 1024 * 1024);
        connect(reply, &QNetworkReply::finished, this, [this, reply, manual] {
            busy = false;
            if (!manual && (!QSettings().value(autoKey, true).toBool() || QApplication::activeModalWidget())) return;
            const auto release = parseStudioRelease(reply->readAll());
            if (!release || reply->error() != QNetworkReply::NoError) {
                if (manual) QMessageBox::warning(owner, "Software update", "Could not check GitHub Releases. Check your connection and try again.");
                return;
            }
            if (release->version <= QVersionNumber::fromString(qApp->applicationVersion())) {
                if (manual) QMessageBox::information(owner, "Software update", "No newer stable version is available.");
                return;
            }
            const auto message = "Omega Calendar Studio " + release->version.toString() + " is available. ";
#ifdef Q_OS_WIN
            if (!release->installer.isEmpty()) {
                if (QMessageBox::question(owner, "Software update", message + "Download the Windows installer?",
                        QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes) download(*release);
                return;
            }
#endif
            if (QMessageBox::question(owner, "Software update", message + "View the release on GitHub?") == QMessageBox::Yes)
                QDesktopServices::openUrl(QUrl(releases + "/tag/v" + release->version.toString()));
        });
    }
};
}

bool StudioRelease::verifies(const QByteArray& bytes) const {
    return !installer.isEmpty() && bytes.size() == size &&
           QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() == sha256;
}

std::optional<StudioRelease> parseStudioRelease(const QByteArray& json) {
    const auto root = QJsonDocument::fromJson(json).object();
    const auto tag = root.value("tag_name").toString();
    if (root.value("draft").toBool(true) || root.value("prerelease").toBool(true) ||
        !QRegularExpression("^v[0-9]{1,6}\\.[0-9]{1,6}\\.[0-9]{1,6}$").match(tag).hasMatch()) return {};
    StudioRelease result;
    result.version = QVersionNumber::fromString(tag.mid(1));
    const auto expected = releases + "/download/" + tag + "/OmegaCalendarStudio-Setup-" + tag.mid(1) + "-x64.exe";
    for (auto item : root.value("assets").toArray()) {
        const auto asset = item.toObject();
        const auto digest = asset.value("digest").toString();
        const auto size = asset.value("size").toInteger();
        if (asset.value("browser_download_url").toString() == expected && size > 0 && size <= maxInstaller &&
            QRegularExpression("^sha256:[0-9a-f]{64}$").match(digest).hasMatch()) {
            result.installer = QUrl(expected);
            result.sha256 = digest.mid(7).toLatin1();
            result.size = size;
            break;
        }
    }
    return result;
}

void setupStudioHelp(QMenu* menu, QWidget* owner) {
    auto* updater = new StudioUpdater(owner);
    menu->addSeparator();
    menu->addAction("Check for updates…", owner, [updater] { updater->check(true); });
    auto* automatic = menu->addAction("Check GitHub daily for updates");
    automatic->setCheckable(true);
    automatic->setChecked(QSettings().value(autoKey, true).toBool());
    QObject::connect(automatic, &QAction::toggled, owner, [](bool on) { QSettings().setValue(autoKey, on); });
    menu->addSeparator();
    auto* about = menu->addAction(QIcon(":/brand/calendar.png"), "About Omega Calendar Studio…", owner, [owner] { showAbout(owner); });
    about->setObjectName("aboutStudio");
    if (qApp->property("studioUpdates").toBool()) QTimer::singleShot(5000, updater, [updater] { updater->check(false); });
}
}
