#pragma once
#include <QRegularExpression>
#include <QUrl>
#include <QVersionNumber>

namespace desktop {
inline QVersionNumber stableVersion(const QString& version) {
    static const QRegularExpression pattern(
        "\\A(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\z");
    if (!pattern.match(version).hasMatch()) return {};
    const auto parsed = QVersionNumber::fromString(version);
    return parsed.segmentCount() == 3 && parsed.toString() == version ? parsed : QVersionNumber{};
}

inline QString releaseRepository(const QString& component) {
    return component == "engine" ? "RomM-On-Demand" : "RomM-On-Demand-Desktop";
}

inline QUrl releaseAsset(const QString& component, const QString& version, const QString& name) {
    return QUrl("https://github.com/joonboi/" + releaseRepository(component) +
                "/releases/download/v" + version + "/" + name);
}

inline QString packageAsset(const QString& component, const QString& version, const QString& platform) {
    const QString prefix = component == "engine" ? "RomM-Engine-" : "RomM-Desktop-Update-";
    return prefix + version + "-" + platform + ".tar.gz";
}

inline bool cleanHttps(const QUrl& url) {
    return url.isValid() && url.scheme() == "https" && url.port(443) == 443 &&
           url.userInfo().isEmpty() && !url.hasFragment();
}

inline bool assetRedirect(const QUrl& url) {
    return cleanHttps(url) &&
        (url.host() == "release-assets.githubusercontent.com" ||
         url.host() == "objects.githubusercontent.com");
}

inline bool developmentLoopback(const QUrl& url) {
#if !ROMM_DESKTOP_PRODUCTION
    return url.isValid() && url.scheme() == "http" && url.host() == "127.0.0.1" &&
           url.userInfo().isEmpty() && !url.hasFragment();
#else
    Q_UNUSED(url);
    return false;
#endif
}
}
