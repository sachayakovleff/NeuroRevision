#include "Database.h"
#include "MainWindow.h"
#include "Updater.h"
#include <QTimer>
#include <QSslSocket>
#include <QApplication>
#include <QMessageBox>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QVariant>
#include <QImage>
#include <QBuffer>
#include <QDebug>

#ifndef NEUROREVISION_VERSION
#define NEUROREVISION_VERSION "13.0.0"
#endif

namespace {
// Smoke test of the deployed app, without opening or changing user data.
int checkInstallation() {
    if (!QSqlDatabase::isDriverAvailable("QSQLITE")) {
        qCritical("QSQLITE driver missing");
        return 21;
    }
    bool sqlOk = false;
    const QString connection = QStringLiteral("deployment_check");
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(":memory:");
        if (db.open()) {
            QSqlQuery q(db);
            sqlOk = q.exec("SELECT 1") && q.next() && q.value(0).toInt() == 1;
        }
    }
    QSqlDatabase::removeDatabase(connection);
    if (!sqlOk) { qCritical("SQLite smoke test failed"); return 22; }
    QImage img(8, 8, QImage::Format_RGB32);
    img.fill(Qt::red);
    for (const char* format : {"PNG", "JPEG"}) {
        QByteArray bytes;
        QBuffer buffer(&bytes);
        if (!buffer.open(QIODevice::WriteOnly) || !img.save(&buffer, format)) {
            qCritical("Image encoder unavailable: %s", format);
            return 23;
        }
        buffer.close();
        if (QImage::fromData(bytes, format).isNull()) {
            qCritical("Image decoder unavailable: %s", format);
            return 24;
        }
    }
    if (!QSslSocket::supportsSsl()) { qCritical("TLS backend unavailable"); return 25; }
    qInfo("NeuroRevision deployment check passed.");
    return 0;
}
}

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("NeuroRevision");
    QCoreApplication::setApplicationName("NeuroRevision");
    QCoreApplication::setApplicationVersion(QStringLiteral(NEUROREVISION_VERSION));
    if (app.arguments().contains(QStringLiteral("--check-installation"))) return checkInstallation();

    Database database;
    QString error;
    if (!database.initialize(&error)) {
        QMessageBox::critical(nullptr, "NeuroRevision - Erreur", error);
        return 1;
    }

    MainWindow window(database);
    window.show();
    if (app.arguments().contains("--update-failed"))
        QMessageBox::warning(&window, "Mise à jour", "La mise à jour n’a pas pu être installée. Les données de révision n’ont pas été modifiées.");
    if (!app.arguments().contains("--skip-update")) {
        auto* updater = new Updater(&window);
        QTimer::singleShot(0, updater, [updater] { updater->check(); });
    }
    return app.exec();
}
