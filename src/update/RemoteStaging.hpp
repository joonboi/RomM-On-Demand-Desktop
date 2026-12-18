#pragma once
#include "ManifestAuthentication.hpp"
#include "PackageDownload.hpp"
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QElapsedTimer>
#include <algorithm>
#include <QTimer>
#include <QSet>

namespace desktop {

// Only callers that construct an approved repository URL can enable redirects.
inline QByteArray fetchUpdateMetadata(QNetworkAccessManager& network,
                                      const QUrl& url, qsizetype limit, int timeout = 15000) {
    const bool asset = cleanHttps(url) && url.host() == "github.com";
    const bool api = cleanHttps(url) && url.host() == "api.github.com";
    if (!asset && !api && !developmentLoopback(url))
        throw std::runtime_error("Unexpected update metadata origin");
    QNetworkRequest request(url);
    request.setRawHeader("User-Agent", "RomM-On-Demand-Desktop");
    if (api) request.setRawHeader("Accept", "application/vnd.github+json");
    request.setTransferTimeout(timeout);
    request.setMaximumRedirectsAllowed(3);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         asset ? QNetworkRequest::UserVerifiedRedirectPolicy :
                         QNetworkRequest::ManualRedirectPolicy);
    auto* reply = network.get(request);
    QObject::connect(reply, &QNetworkReply::redirected, reply, [reply](const QUrl& target) {
        if (assetRedirect(target)) emit reply->redirectAllowed();
        else reply->abort();
    });
    reply->setReadBufferSize(65536);
    QEventLoop loop;
    QTimer deadline;
    deadline.setSingleShot(true);
    QByteArray bytes;
    bool excessive = false;
    bool timedOut = false;
    auto consume = [&] {
        if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) return;
        while (reply->bytesAvailable() > 0) {
            const auto part = reply->read(65536);
            if (part.isEmpty()) break;
            if (part.size() > limit - bytes.size()) {
                excessive = true;
                reply->abort();
                return;
            }
            bytes += part;
        }
    };
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, consume);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&deadline, &QTimer::timeout, &loop, [&] {
        timedOut = true;
        reply->abort();
        loop.quit();
    });
    deadline.start(timeout);
    if (!reply->isFinished()) loop.exec();
    if (!excessive) consume();
    deadline.stop();
    const bool success = !excessive && !timedOut &&
        reply->error() == QNetworkReply::NoError &&
        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200;
    const auto error = reply->errorString();
    delete reply;
    if (!success)
        throw std::runtime_error(("Update metadata request failed: " + url.host() +
            (excessive ? QString(" response exceeds limit") : timedOut ? QString(" timeout") :
             QString(" ") + error)).toStdString());
    return bytes;
}

inline void writeUpdateMetadata(const QString& path, const QByteArray& bytes) {
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) ||
        !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) ||
        file.write(bytes) != bytes.size() || !file.commit())
        throw std::runtime_error("Cannot save authenticated update metadata");
}

struct SignedUpdate {
    QByteArray manifest, signature;
    UpdatePackage package;
    QString releaseNotes{};
};

inline QStringList stableReleaseAssets(const QJsonArray& releases, const QString& component) {
    QStringList result;
    for (const auto& item : releases) {
        const auto release = item.toObject();
        const auto tag = release.value("tag_name").toString();
        const auto version = tag.mid(1);
        if (release.value("draft") != QJsonValue(false) ||
            release.value("prerelease") != QJsonValue(false) || !tag.startsWith('v') ||
            stableVersion(version).isNull()) continue;
        QSet<QString> names;
        for (const auto& value : release.value("assets").toArray())
            names.insert(value.toObject().value("name").toString());
        if (names.contains("manifest.json") && names.contains("manifest.sig") &&
            names.contains(packageAsset(component, version, UpdatePackage::platform())))
            result.append(version);
    }
    std::sort(result.begin(), result.end(), [](const QString& left, const QString& right) {
        return stableVersion(left) > stableVersion(right);
    });
    result.removeDuplicates();
    return result;
}

inline SignedUpdate discoverUpdate(const QString& component, const QByteArray& key,
                                  const QString& installed, const QString& engine,
                                  const QString& requested = {}) {
    QNetworkAccessManager network;
    QElapsedTimer elapsed;
    elapsed.start();
    const auto fetch = [&](const QUrl& url, qsizetype limit) {
        const auto remaining = 35000 - elapsed.elapsed();
        if (remaining <= 0) throw std::runtime_error("Release discovery timed out");
        return fetchUpdateMetadata(network, url, limit, qMin<qint64>(remaining, 8000));
    };
    QJsonArray releases;
    constexpr int pageSize = 20;
    for (int page = 1; page <= 4; ++page) {
        const auto url = QUrl("https://api.github.com/repos/joonboi/" + releaseRepository(component) +
                              "/releases?per_page=20&page=" + QString::number(page));
        const auto results = QJsonDocument::fromJson(fetch(url, 2 * 1024 * 1024));
        if (!results.isArray() || results.array().size() > pageSize)
            throw std::runtime_error("Invalid release listing");
        for (const auto& release : results.array()) releases.append(release);
        if (results.array().size() < pageSize) break;
    }
    int attempts = 0;
    QString failure;
    for (const auto& version : stableReleaseAssets(releases, component)) {
        if ((!requested.isEmpty() && version != requested) ||
            stableVersion(version) <= stableVersion(installed)) continue;
        if (++attempts > 12) break;
        try {
            auto manifest = fetch(releaseAsset(component, version, "manifest.json"), 1048576);
            auto signature = fetch(releaseAsset(component, version, "manifest.sig"), 64);
            if (!authenticateManifest(manifest, signature, key))
                throw std::runtime_error("Release manifest signature is invalid");
            auto package = UpdatePackage::parse(QJsonDocument::fromJson(manifest).object(), component);
            if (package.version != version || package.format != "tar.gz")
                throw std::runtime_error("Signed version or archive format disagrees with release");
            if (component == "desktop" && stableVersion(engine) < stableVersion(package.minimumEngine))
                continue;
            QString notes;
            for (const auto& value : releases) {
                const auto release = value.toObject();
                if (release.value("tag_name").toString() == "v" + version &&
                    release.value("draft") == QJsonValue(false) &&
                    release.value("prerelease") == QJsonValue(false)) {
                    const auto body = release.value("body").toString();
                    notes = body.left(32768);
                    if (body.size() > 32768)
                        notes += "\n\n[Release notes truncated.]";
                    break;
                }
            }
            return {manifest, signature, package, notes};
        } catch (const std::exception& error) {
            failure = QString::fromUtf8(error.what());
        }
    }
    if (!failure.isEmpty()) throw std::runtime_error(failure.toStdString());
    return {};
}

inline void stageSelectedUpdate(const SignedUpdate& selected, const QString& staging) {
    if (!QDir::isAbsolutePath(staging) || QFileInfo(staging).canonicalFilePath() != staging ||
        !QDir(staging).entryList(QDir::AllEntries | QDir::Hidden | QDir::System |
                                 QDir::NoDotAndDotDot).isEmpty())
        throw std::runtime_error("Expected a new private staging directory");
    const auto& package = selected.package;
    if (package.size == 0) throw std::runtime_error("No compatible signed update is available");
    PackageDownload download;
    QEventLoop loop;
    QTimer deadline;
    deadline.setSingleShot(true);
    bool completed = false;
    QString failure;
    QObject::connect(&download, &PackageDownload::completed, &loop, [&](const QString&) {
        completed = true;
        loop.quit();
    });
    QObject::connect(&download, &PackageDownload::failed, &loop, [&](const QString& error) {
        failure = error;
        loop.quit();
    });
    QObject::connect(&deadline, &QTimer::timeout, &download, &PackageDownload::cancel);
    deadline.start(300000);
    const auto payload = QDir(staging).filePath("component.bin");
    if (download.start(package, payload) && !completed && failure.isEmpty()) loop.exec();
    if (!completed || !package.verify(payload))
        throw std::runtime_error(("Package download failed: " + failure).toStdString());
    writeUpdateMetadata(QDir(staging).filePath("manifest.json"), selected.manifest);
    writeUpdateMetadata(QDir(staging).filePath("manifest.sig"), selected.signature);
}

inline void stageDevelopmentUpdate(const QString& component, const QString& version,
                                   const QUrl& manifestUrl, const QByteArray& key,
                                   const QString& staging) {
#if ROMM_DESKTOP_PRODUCTION
    Q_UNUSED(component); Q_UNUSED(version); Q_UNUSED(manifestUrl); Q_UNUSED(key); Q_UNUSED(staging);
    throw std::runtime_error("Production remote staging is not enabled");
#else
    if (!QDir::isAbsolutePath(staging) || QFileInfo(staging).canonicalFilePath() != staging ||
        !QDir(staging).entryList(QDir::AllEntries | QDir::Hidden | QDir::System |
                                 QDir::NoDotAndDotDot).isEmpty())
        throw std::runtime_error("Expected a new private staging directory");
    if (key.size() != 32 || key == QByteArray(32, '\0'))
        throw std::runtime_error("Configure the trusted development public key");
    QNetworkAccessManager network;
    const auto manifest = fetchUpdateMetadata(network, manifestUrl, 1048576);
    const auto signature = fetchUpdateMetadata(network, manifestUrl.resolved(QUrl("manifest.sig")), 64);
    if (!authenticateManifest(manifest, signature, key))
        throw std::runtime_error("Remote manifest authentication failed");
    const auto package = UpdatePackage::parse(QJsonDocument::fromJson(manifest).object(), component);
    if (package.version != version)
        throw std::runtime_error("Signed package version differs from discovered release");
    if (package.url.scheme() != "http" || package.url.host() != "127.0.0.1" ||
        package.url.port(80) != manifestUrl.port(80))
        throw std::runtime_error("Development package must use the configured loopback server");
    stageSelectedUpdate({manifest, signature, package}, staging);
#endif
}
}
