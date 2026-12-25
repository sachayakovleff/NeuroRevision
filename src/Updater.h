#pragma once

#include <QObject>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QTemporaryDir>
#include <QCryptographicHash>
#include <QFile>
#include <QUrl>
#include <memory>

class QWidget;
class QNetworkReply;
class QProgressDialog;

// Checks one trusted public release repository at startup, never uploads user data.
class Updater : public QObject {
public:
    explicit Updater(QWidget* window);
    void check();

private:
    struct Release {
        QString version;
        QString fileName;
        QByteArray digest;
        qint64 size = 0;
        QUrl url;
    };

    QWidget* window_;
    QNetworkAccessManager network_;
    QPointer<QProgressDialog> progress_;
    std::unique_ptr<QTemporaryDir> temporary_;
    QFile output_;
    QCryptographicHash hash_{QCryptographicHash::Sha256};
    qint64 received_ = 0;
    bool writeFailed_ = false;
    bool started_ = false;
    bool cancelled_ = false;
    QString mode_;
    QString installPath_;
    Release release_;

    QString assetSuffix();
    void consider(const QByteArray& response);
    void download();
    void consume(QNetworkReply* reply);
    void finish(QNetworkReply* reply);
    bool launchHelper();
    void showFailure(const QString& text);
};
