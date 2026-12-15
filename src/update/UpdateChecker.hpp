#pragma once
#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDateTime>
#include <QSettings>
#include <QTimer>
#include <QVersionNumber>
#include <QRegularExpression>
#include <QDebug>
#include <QUrl>
#include <QProcess>
#include <memory>
#include "ReleaseOrigin.hpp"

namespace desktop {
class UpdateChecker final : public QObject {
    Q_OBJECT
    QNetworkAccessManager network_;
    QTimer timer_;
    int pending_ = 0;
    bool manual_ = false;
    QString engine_, desktop_, errors_;
#if ROMM_DESKTOP_PRODUCTION
    QProcess discovery_;
    QString helper_, engineInstalled_, desktopInstalled_;

    void discoveryFinished(const QString& errors) {
        pending_ = 0;
        if (errors.isEmpty())
            QSettings().setValue(settingsKey(), QDateTime::currentDateTimeUtc());
        emit completed(engine_, desktop_, errors, manual_);
    }
#else
    static QString endpoint(const char* repo, const char* overrideName) {
#if !ROMM_DESKTOP_PRODUCTION
        const auto overrideUrl = qEnvironmentVariable(overrideName);
        if (!overrideUrl.isEmpty()) return overrideUrl;
#endif
        return QString("https://api.github.com/repos/joonboi/%1/releases/latest").arg(QString::fromLatin1(repo));
    }
    void fetch(const QString& url, QString* result) {
        if (!developmentLoopback(QUrl(url))) {
            if (--pending_ == 0) emit completed(engine_, desktop_, errors_, manual_);
            return;
        }
        QNetworkRequest request{QUrl(url)};
        request.setRawHeader("Accept", "application/vnd.github+json");
        request.setRawHeader("User-Agent", "RomM-On-Demand-Desktop");
        request.setTransferTimeout(15000);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                             QNetworkRequest::ManualRedirectPolicy);
        auto* reply = network_.get(request);
        auto bytes = std::make_shared<QByteArray>();
        reply->setReadBufferSize(65536);
        connect(reply, &QNetworkReply::readyRead, this, [reply, bytes] {
            *bytes += reply->readAll();
            if (bytes->size() > 1048576) reply->abort();
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply, result, bytes] {
            const auto obj = QJsonDocument::fromJson(*bytes).object();
            const auto tag = obj.value("tag_name").toString();
            static const QRegularExpression stable("^v?([0-9]+\\.[0-9]+\\.[0-9]+)$");
            const auto match = stable.match(tag);
            if (reply->error() != QNetworkReply::NoError || !match.hasMatch() ||
                obj.value("draft").toBool() || obj.value("prerelease").toBool()) {
                errors_ += QString("Release check failed: %1\n").arg(reply->url().host());
            } else {
                *result = match.captured(1);
            }
            reply->deleteLater();
            if (--pending_ == 0) {
                if (errors_.isEmpty()) {
                    QSettings settings;
                    settings.setValue(settingsKey(), QDateTime::currentDateTimeUtc());
                }
                emit completed(engine_, desktop_, errors_, manual_);
            }
        });
    }
#endif
    static QString settingsKey() {
#if ROMM_DESKTOP_PRODUCTION
        return "updates/production/lastSuccessfulCheck";
#else
        return "updates/development/lastSuccessfulCheck";
#endif
    }
public:
    explicit UpdateChecker(QObject* parent = nullptr) : QObject(parent) {
#if ROMM_DESKTOP_PRODUCTION
        connect(&discovery_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) discoveryFinished("Cannot start update discovery.");
        });
        connect(&discovery_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
                [this](int code, QProcess::ExitStatus status) {
            const auto result = QJsonDocument::fromJson(discovery_.readAllStandardOutput()).object();
            engine_ = result.value("engine").toString();
            desktop_ = result.value("desktop").toString();
            discoveryFinished(code == 0 && status == QProcess::NormalExit && !result.isEmpty() ?
                result.value("errors").toString() : QString("Update discovery failed."));
        });
#endif
        timer_.setInterval(3600000);
        connect(&timer_, &QTimer::timeout, this, &UpdateChecker::checkIfDue);
    }
    void setInstalled(const QString& helper, const QString& engine, const QString& desktop) {
#if ROMM_DESKTOP_PRODUCTION
        helper_ = helper;
        engineInstalled_ = engine;
        desktopInstalled_ = desktop;
#else
        Q_UNUSED(helper); Q_UNUSED(engine); Q_UNUSED(desktop);
#endif
    }
    void start() { timer_.start(); checkIfDue(); }
    void checkIfDue() {
        const auto last = QSettings().value(settingsKey()).toDateTime();
        const auto age = last.secsTo(QDateTime::currentDateTimeUtc());
        if (!last.isValid() || age < 0 || age >= 86400) check(false);
    }
    void check(bool manual) {
        if (pending_) { manual_ = manual_ || manual; return; }
        manual_ = manual;
        engine_.clear(); desktop_.clear(); errors_.clear();
#if ROMM_DESKTOP_PRODUCTION
        pending_ = 1;
        discovery_.start(helper_, {"--discover", engineInstalled_, desktopInstalled_});
#else
        pending_ = 2;
        fetch(endpoint("RomM-On-Demand", "ROMM_TEST_ENGINE_RELEASE_URL"), &engine_);
        fetch(endpoint("RomM-On-Demand-Desktop", "ROMM_TEST_DESKTOP_RELEASE_URL"), &desktop_);
#endif
    }
    static bool newer(const QString& available, const QString& installed) {
        return !available.isEmpty() && !installed.isEmpty() &&
            stableVersion(available) > stableVersion(installed);
    }
signals:
    void completed(const QString& engine, const QString& desktop,
                   const QString& errors, bool manual);
};
}
