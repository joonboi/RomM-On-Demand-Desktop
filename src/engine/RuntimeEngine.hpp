#pragma once
#include <QLibrary>
#include <QVersionNumber>
#include <QRegularExpression>
#include <QDebug>
#include <QString>
#include <romm/romm.h>
#include <stdexcept>

namespace desktop {
class RuntimeEngine {
    QLibrary library_;
    QString version_;
public:
    explicit RuntimeEngine(const QString& path) : library_(path) {
        library_.setLoadHints(QLibrary::PreventUnloadHint);
        if (!library_.load())
            throw std::runtime_error(library_.errorString().toStdString());
        auto version = resolve<decltype(&romm_version_string)>("romm_version_string");
        auto abi = resolve<decltype(&romm_abi_version)>("romm_abi_version");
        const char* raw = version();
        version_ = raw ? QString::fromUtf8(raw) : QString();
        qsizetype suffix = 0;
        const auto parsed = QVersionNumber::fromString(version_, &suffix);
        const auto prerelease = version_.mid(suffix);

#if defined(ROMM_DESKTOP_PRODUCTION) && !ROMM_DESKTOP_PRODUCTION
        const QRegularExpression allowedPrerelease(
            QStringLiteral("^-(alpha|beta|rc)[.][0-9]+$"));

        const bool validSuffix = prerelease.isEmpty() ||
            allowedPrerelease.match(prerelease).hasMatch();
#else
        const bool validSuffix = prerelease.isEmpty();
#endif

        if (parsed.isNull() || !validSuffix ||
            parsed.segmentCount() != 3 ||
            parsed < QVersionNumber(1,0,0) || abi() != ROMM_ABI_VERSION) {
            qWarning() << "Incompatible engine:" << version_ << "ABI:" << abi();
            throw std::runtime_error("The RomM engine needs updating.");
        }
    }
    template<class T> T resolveOptional(const char* name) {
        return reinterpret_cast<T>(library_.resolve(name));
    }

    template<class T> T resolve(const char* name) {
        auto symbol = library_.resolve(name);
        if (!symbol)
            throw std::runtime_error(QString("Missing engine API: %1").arg(QString::fromLatin1(name)).toStdString());
        return reinterpret_cast<T>(symbol);
    }
    QString version() const { return version_; }
};
}
