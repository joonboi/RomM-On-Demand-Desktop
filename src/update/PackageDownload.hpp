#pragma once
#include "UpdatePackage.hpp"
#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QSaveFile>
#include <memory>

namespace desktop {
// Only invoke with metadata obtained from an authenticated manifest.
class PackageDownload final : public QObject {
    Q_OBJECT
    QNetworkAccessManager network_;
    QNetworkReply* reply_ = nullptr;
    std::unique_ptr<QSaveFile> file_;
    UpdatePackage package_;
    QCryptographicHash hash_{QCryptographicHash::Sha256};
    qint64 received_ = 0;
    QString failure_;
    QString destination_;

    void consume() {
        if (reply_->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) return;
        while (reply_->bytesAvailable() > 0 && failure_.isEmpty()) {
            const auto chunk = reply_->read(65536);
            if (chunk.isEmpty()) break;
            if (chunk.size() > package_.size - received_ ||
                file_->write(chunk) != chunk.size()) {
                failure_ = "Package exceeds expected size or cannot be written.";
                return;
            }
            received_ += chunk.size();
            hash_.addData(chunk);
        }
    }
public:
    using QObject::QObject;
    bool start(const UpdatePackage& package, const QString& destination) {
        if (reply_ || (!cleanHttps(package.url) && !developmentLoopback(package.url))) return false;
        package_ = package;
        destination_ = destination;
        received_ = 0;
        failure_.clear();
        hash_.reset();
        file_ = std::make_unique<QSaveFile>(destination);
        file_->setDirectWriteFallback(false);
        if (!file_->open(QIODevice::WriteOnly)) {
            file_.reset();
            emit failed("Cannot open update staging file.");
            return false;
        }
        QNetworkRequest request(package.url);
        request.setTransferTimeout(30000);
        request.setMaximumRedirectsAllowed(3);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                             package.url.scheme() == "http" ? QNetworkRequest::ManualRedirectPolicy :
                             QNetworkRequest::UserVerifiedRedirectPolicy);
        reply_ = network_.get(request);
        connect(reply_, &QNetworkReply::redirected, this, [this](const QUrl& url) {
            if (assetRedirect(url)) emit reply_->redirectAllowed();
            else {
                failure_ = "Package redirected to an unexpected origin.";
                reply_->abort();
            }
        });
        reply_->setReadBufferSize(262144);
        connect(reply_, &QNetworkReply::readyRead, this, [this] {
            consume();
            if (!failure_.isEmpty()) reply_->abort();
        });
        connect(reply_, &QNetworkReply::finished, this, [this] {
            consume();
            if (failure_.isEmpty() && (reply_->error() != QNetworkReply::NoError ||
                reply_->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200))
                failure_ = "Unexpected package HTTP response: " + reply_->errorString();
            if (failure_.isEmpty() &&
                (received_ != package_.size || hash_.result() != package_.sha256))
                failure_ = "Update package integrity verification failed.";
            if (failure_.isEmpty() && !file_->commit())
                failure_ = "Cannot commit verified staging file.";
            const auto error = failure_;
            const auto path = destination_;
            reply_->deleteLater();
            reply_ = nullptr;
            file_.reset();
            if (error.isEmpty()) emit completed(path);
            else emit failed(error);
        });
        return true;
    }
    void cancel() {
        if (reply_) {
            failure_ = "Download cancelled.";
            reply_->abort();
        }
    }
signals:
    void completed(const QString& path);
    void failed(const QString& reason);
};
}
