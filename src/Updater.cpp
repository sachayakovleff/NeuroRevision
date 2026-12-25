#include "Updater.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProgressDialog>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QSslSocket>
#include <QSysInfo>
#include <QTimer>
#include <QVersionNumber>
#include <QDesktopServices>
#include <QDebug>

#ifndef NEUROREVISION_UPDATE_REPOSITORY
#define NEUROREVISION_UPDATE_REPOSITORY ""
#endif

namespace {
const QString repo = QStringLiteral(NEUROREVISION_UPDATE_REPOSITORY);
constexpr qint64 MaxManifest = 1024 * 1024;
constexpr qint64 MaxAsset = 1024LL * 1024 * 1024;
const QRegularExpression repoPattern(QStringLiteral("^[A-Za-z0-9-]+/[A-Za-z0-9_.-]+$"));
const QRegularExpression versionPattern(QStringLiteral("^(0|[1-9][0-9]{0,8})\\.(0|[1-9][0-9]{0,8})\\.(0|[1-9][0-9]{0,8})$"));

bool githubHost(const QUrl& url) {
    return url.scheme() == QStringLiteral("https") && url.userInfo().isEmpty() &&
        (url.port() == -1 || url.port() == 443) &&
        (url.host() == QStringLiteral("github.com") ||
         url.host() == QStringLiteral("api.github.com") ||
         url.host() == QStringLiteral("release-assets.githubusercontent.com") ||
         url.host() == QStringLiteral("objects.githubusercontent.com"));
}

QNetworkRequest requestFor(const QUrl& url, int timeout, bool json = false) {
    QNetworkRequest request(url);
    request.setRawHeader("User-Agent", QByteArray("NeuroRevision/") +
        QCoreApplication::applicationVersion().toUtf8());
    if (json) request.setRawHeader("Accept", "application/vnd.github+json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
    request.setMaximumRedirectsAllowed(5);
    request.setTransferTimeout(timeout);
    return request;
}
void restrictRedirects(QNetworkReply* reply) {
    QObject::connect(reply, &QNetworkReply::redirected, reply, [reply](const QUrl& target) {
        const QUrl resolved = reply->url().resolved(target);
        if (githubHost(resolved)) reply->redirectAllowed();
        else reply->abort();
    });
}

QString psQuote(QString value) {
    return "'" + value.replace("'", "''") + "'";
}
QByteArray utf16le(const QString& text) {
    QByteArray bytes;
    bytes.reserve(text.size() * 2);
    for (QChar c : text) {
        const ushort u = c.unicode();
        bytes.append(char(u & 0xff));
        bytes.append(char(u >> 8));
    }
    return bytes;
}
}

Updater::Updater(QWidget* window) : QObject(window), window_(window) {}

QString Updater::assetSuffix() {
    const QString arch = QSysInfo::buildCpuArchitecture();
#ifdef Q_OS_WIN
    if (arch != "x86_64") return {};
    installPath_ = QCoreApplication::applicationDirPath();
    QSettings marker(QDir(installPath_).filePath("neurorevision-install.ini"), QSettings::IniFormat);
    if (marker.value("Install/Mode").toString() == "installed") {
        mode_ = "installed";
        return "-windows-x64-Setup.exe";
    }
    if (QFileInfo::exists(QDir(installPath_).filePath("neurorevision-portable.txt")) &&
        QFileInfo::exists(QDir(installPath_).filePath("neurorevision-files.txt"))) {
        mode_ = "portable";
        return "-windows-x64.zip";
    }
    mode_ = "manual"; // source build or an older, unmarked installation
    return "-windows-x64-Setup.exe";
#elif defined(Q_OS_MACOS)
    QString dir = QCoreApplication::applicationDirPath();
    QDir bundle(dir);
    if (!bundle.cdUp() || !bundle.cdUp() || !bundle.dirName().endsWith(".app")) return {};
    installPath_ = bundle.absolutePath();
    mode_ = QFileInfo(QFileInfo(bundle.absolutePath()).absolutePath()).isWritable()
        ? "macos" : "manual";
    if (arch == "arm64" || arch == "aarch64") return "-macos-arm64.dmg";
    if (arch == "x86_64") return "-macos-x86_64.dmg";
#endif
    return {};
}

void Updater::check() {
    if (started_ || !repoPattern.match(repo).hasMatch()) return;
    started_ = true;
    if (!QSslSocket::supportsSsl()) { qWarning("Update check: TLS unavailable"); return; }
    const QUrl url("https://api.github.com/repos/" + repo + "/releases/latest");
    auto* reply = network_.get(requestFor(url, 10000, true));
    restrictRedirects(reply);
    reply->setReadBufferSize(MaxManifest + 1);
    auto body = std::make_shared<QByteArray>();
    connect(reply, &QIODevice::readyRead, this, [reply, body] {
        body->append(reply->readAll());
        if (body->size() > MaxManifest) reply->abort();
    });
    QTimer::singleShot(15000, reply, [reply] { if (reply->isRunning()) reply->abort(); });
    connect(reply, &QNetworkReply::finished, this, [this, reply, body] {
        body->append(reply->readAll());
        const bool ok = reply->error() == QNetworkReply::NoError &&
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200 &&
            githubHost(reply->url()) && body->size() <= MaxManifest;
        reply->deleteLater();
        if (ok) consider(*body);
        else qInfo("Update check unavailable; continuing offline.");
    });
}

void Updater::consider(const QByteArray& response) {
    const QJsonObject manifest = QJsonDocument::fromJson(response).object();
    if (manifest.value("draft").toBool(true) || manifest.value("prerelease").toBool(true)) return;
    const QString tag = manifest.value("tag_name").toString();
    if (!tag.startsWith('v')) return;
    const QString version = tag.mid(1);
    const QString installed = QCoreApplication::applicationVersion();
    if (!versionPattern.match(version).hasMatch() || !versionPattern.match(installed).hasMatch() ||
        QVersionNumber::compare(QVersionNumber::fromString(version), QVersionNumber::fromString(installed)) <= 0) return;
    const QString suffix = assetSuffix();
    if (suffix.isEmpty()) return;
    const QString name = "NeuroRevision-" + version + suffix;
    const QRegularExpression hashPattern(QStringLiteral("^sha256:[0-9a-fA-F]{64}$"));
    for (const auto& value : manifest.value("assets").toArray()) {
        const auto asset = value.toObject();
        if (asset.value("name").toString() != name || asset.value("state").toString() != "uploaded") continue;
        const QString digest = asset.value("digest").toString();
        const qint64 size = asset.value("size").toInteger();
        if (!hashPattern.match(digest).hasMatch() || size <= 0 || size > MaxAsset) return;
        // Never accept a URL supplied by remote JSON; construct the expected GitHub URL.
        const QUrl url("https://github.com/" + repo + "/releases/download/" + tag + "/" + name);
        release_ = {version, name, QByteArray::fromHex(digest.mid(7).toLatin1()), size, url};
        if (mode_ == "manual") {
            if (QMessageBox::question(window_, "Mise à jour disponible",
                    QString("NeuroRevision %1 est disponible. Cette copie ne peut pas se mettre à jour sur place. Ouvrir la page de téléchargement ?").arg(version))
                    == QMessageBox::Yes)
                QDesktopServices::openUrl(QUrl("https://github.com/" + repo + "/releases/tag/" + tag));
            return;
        }
        if (QMessageBox::question(window_, "Mise à jour disponible",
                QString("NeuroRevision %1 est disponible (tu utilises %2).\n"
                        "Télécharger et installer maintenant ? L’application redémarrera. Tes cartes et ta progression seront conservées.")
                    .arg(version, installed), QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                == QMessageBox::Yes)
            download();
        return;
    }
}

void Updater::download() {
    temporary_ = std::make_unique<QTemporaryDir>(QDir::temp().filePath("NeuroRevision-update-XXXXXX"));
    if (!temporary_->isValid()) { showFailure("Impossible de créer le dossier de téléchargement."); return; }
    output_.setFileName(temporary_->filePath(release_.fileName));
    if (!output_.open(QIODevice::WriteOnly | QIODevice::NewOnly)) { showFailure("Impossible de créer le fichier de mise à jour."); return; }
    received_ = 0; cancelled_ = false; writeFailed_ = false; hash_.reset();
    auto* reply = network_.get(requestFor(release_.url, 30000));
    restrictRedirects(reply);
    reply->setReadBufferSize(256 * 1024);
    progress_ = new QProgressDialog("Téléchargement de la mise à jour…", "Annuler", 0, 100, window_);
    progress_->setWindowTitle("NeuroRevision");
    progress_->setWindowModality(Qt::WindowModal);
    progress_->setMinimumDuration(0);
    progress_->setAutoClose(false);
    progress_->setAutoReset(false);
    progress_->setValue(0);
    connect(progress_, &QProgressDialog::canceled, reply, [this, reply] {
        cancelled_ = true; reply->abort();
    });
    connect(reply, &QIODevice::readyRead, this, [this, reply] { consume(reply); });
    connect(reply, &QNetworkReply::finished, this, [this, reply] { finish(reply); });
    QTimer::singleShot(15 * 60 * 1000, reply, [reply] { if (reply->isRunning()) reply->abort(); });
}

void Updater::consume(QNetworkReply* reply) {
    if (writeFailed_ || cancelled_) return;
    while (reply->bytesAvailable() > 0) {
        const QByteArray data = reply->read(64 * 1024);
        if (data.isEmpty()) break;
        if (data.size() > release_.size - received_ || output_.write(data) != data.size()) {
            writeFailed_ = true; reply->abort(); return;
        }
        hash_.addData(data);
        received_ += data.size();
    }
    if (progress_) {
        const int percent = int(received_ * 100 / release_.size);
        QPointer<QProgressDialog> dialog = progress_;
        // Modal QProgressDialog::setValue may process events: queue the update
        // after the download callback so it cannot re-enter output writes.
        QTimer::singleShot(0, dialog.data(), [dialog, percent] {
            if (dialog && dialog->isVisible()) dialog->setValue(percent);
        });
    }
}

void Updater::finish(QNetworkReply* reply) {
    consume(reply);
    const bool ok = !cancelled_ && !writeFailed_ &&
        reply->error() == QNetworkReply::NoError && githubHost(reply->url()) &&
        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200 &&
        received_ == release_.size && hash_.result() == release_.digest && output_.flush();
    output_.close();
    reply->deleteLater();
    if (progress_) { progress_->hide(); progress_->deleteLater(); progress_ = nullptr; }
    if (cancelled_) { temporary_.reset(); return; }
    if (!ok) { showFailure("Le téléchargement est incomplet ou la somme SHA-256 est incorrecte. Aucun fichier installé n'a été modifié."); return; }
    if (!launchHelper()) { showFailure("Impossible de lancer l’installateur. La version actuelle reste disponible."); return; }
    temporary_->setAutoRemove(false);
    QCoreApplication::quit();
}

void Updater::showFailure(const QString& text) {
    output_.close();
    temporary_.reset();
    QMessageBox::warning(window_, "Mise à jour annulée", text);
}

bool Updater::launchHelper() {
#ifdef Q_OS_WIN
    QFile script(":/updater/windows-update.ps1");
    if (!script.open(QIODevice::ReadOnly)) return false;
    const QString prefix = "$app = " + psQuote(QDir::toNativeSeparators(QCoreApplication::applicationFilePath())) + "\n" +
        "$package = " + psQuote(QDir::toNativeSeparators(output_.fileName())) + "\n" +
        "$work = " + psQuote(QDir::toNativeSeparators(temporary_->path())) + "\n" +
        "$mode = " + psQuote(mode_) + "\n" +
        "$expected = " + psQuote(QString::fromLatin1(release_.digest.toHex())) + "\n" +
        "$appPid = " + QString::number(QCoreApplication::applicationPid()) + "\n";
    const QString command = prefix + QString::fromUtf8(script.readAll());
    const QString powershell = QDir(qEnvironmentVariable("SystemRoot")).filePath("System32/WindowsPowerShell/v1.0/powershell.exe");
    return QFileInfo::exists(powershell) && QProcess::startDetached(powershell,
        {"-NoProfile", "-NonInteractive", "-WindowStyle", "Hidden", "-EncodedCommand",
         QString::fromLatin1(utf16le(command).toBase64())}, temporary_->path());
#elif defined(Q_OS_MACOS)
    QFile source(":/updater/macos-update.sh");
    if (!source.open(QIODevice::ReadOnly)) return false;
    const QString path = temporary_->filePath("update.sh");
    QFile script(path);
    if (!script.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return false;
    const auto bytes = source.readAll();
    if (script.write(bytes) != bytes.size() || !script.flush()) return false;
    script.close();
    return QProcess::startDetached("/bin/bash",
        {path, QString::number(QCoreApplication::applicationPid()), installPath_, output_.fileName(),
         release_.version, QString::fromLatin1(release_.digest.toHex()), temporary_->path()},
        temporary_->path());
#else
    return false;
#endif
}
