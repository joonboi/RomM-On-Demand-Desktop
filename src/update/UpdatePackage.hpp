#pragma once
#include "ReleaseOrigin.hpp"
#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>
#include <QCryptographicHash>
#include <QFile>
#include <QUrl>
#include <QSysInfo>
#include <QVersionNumber>
#include <cmath>
#include <stdexcept>

namespace desktop {
struct UpdatePackage {
    QString version;
    QUrl url;
    QByteArray sha256;
    qint64 size = 0;
    QString format;
    QString component;
    QString sourceCommit;
    QString minimumEngine;
    QJsonObject files;

    static QString engineLibrary() {
#ifdef Q_OS_WIN
        return "romm.dll";
#elif defined(Q_OS_MACOS)
        return "libromm.1.dylib";
#else
        return "libromm.so.1";
#endif
    }

    static UpdatePackage fileIdentity(const QJsonObject& object) {
        UpdatePackage file;
        static const QRegularExpression hashPattern("\\A[a-fA-F0-9]{64}\\z");
        const auto hash = object.value("sha256").toString();
        const auto bytes = object.value("size").toDouble(-1);
        if (!hashPattern.match(hash).hasMatch() || !std::isfinite(bytes) ||
            bytes < 0 || bytes > 2147483648.0 || std::floor(bytes) != bytes)
            throw std::runtime_error("Invalid package file identity");
        file.sha256 = QByteArray::fromHex(hash.toLatin1());
        file.size = static_cast<qint64>(bytes);
        return file;
    }

    static QString platform() {
#ifdef Q_OS_MACOS
        return "macos-universal2";
#else
#if defined(Q_PROCESSOR_ARM_64)
        const QString arch = "arm64";
#elif defined(Q_PROCESSOR_X86_64)
        const QString arch = "amd64";
#else
        throw std::runtime_error("Unsupported update architecture");
        const QString arch;
#endif
#ifdef Q_OS_WIN
        return "windows-" + arch;
#else
        return "linux-" + arch;
#endif
#endif
    }

    // Production callers must authenticate the manifest before parsing it.
    static UpdatePackage parse(const QJsonObject& manifest, const QString& component) {
        if (manifest.value("schema").toInt() != 1 ||
            (component != "engine" && component != "desktop"))
            throw std::runtime_error("Unsupported update manifest");
        const auto entry = manifest.value(component).toObject();
        const auto package = entry.value("packages").toObject().value(platform()).toObject();
        auto result = fileIdentity(package);
        result.component = component;
        result.version = entry.value("version").toString();
        result.url = QUrl(package.value("url").toString(), QUrl::StrictMode);
        result.format = package.value("format").toString("raw");
        result.sourceCommit = entry.value("source_commit").toString();
        result.minimumEngine = entry.value("minimum_engine").toString();
        if (stableVersion(result.version).isNull() || result.size == 0 ||
            (!cleanHttps(result.url) && !developmentLoopback(result.url)))
            throw std::runtime_error("Invalid update package metadata");
        if (component == "engine" && (entry.value("abi").toDouble() != 1 ||
            stableVersion(result.version) < QVersionNumber(1, 0, 0)))
            throw std::runtime_error("Incompatible engine ABI or version");
        if (component == "desktop" && (stableVersion(result.minimumEngine).isNull() ||
            stableVersion(result.minimumEngine) < QVersionNumber(1, 0, 0)))
            throw std::runtime_error("Invalid desktop minimum engine version");
#if !ROMM_DESKTOP_PRODUCTION
        if (result.format == "raw") return result;
#endif
        static const QRegularExpression commitPattern("\\A[a-f0-9]{40}\\z");
        if (result.format != "tar.gz" || !commitPattern.match(result.sourceCommit).hasMatch() ||
            (cleanHttps(result.url) &&
             result.url != releaseAsset(component, result.version,
                                        packageAsset(component, result.version, platform()))))
            throw std::runtime_error("Invalid release archive provenance or origin");
        if (component == "engine") {
            if (package.value("library").toString() != engineLibrary())
                throw std::runtime_error("Unexpected engine library");
            result.files.insert(engineLibrary(), QJsonObject{
                {"sha256", package.value("library_sha256")}, {"size", package.value("library_size")}});
            if (!fileIdentity(result.files.value(engineLibrary()).toObject()).size)
                throw std::runtime_error("Empty engine library");
        } else {
            if (entry.value("engine_abi").toDouble() != 1)
                throw std::runtime_error("Desktop requires an unsupported engine ABI");
            result.files = package.value("files").toObject();
            if (result.files.isEmpty() || result.files.size() > 4096)
                throw std::runtime_error("Missing or oversized desktop inventory");
        }
        return result;
    }

    bool verify(const QString& path) const {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly) || file.size() != size) return false;
        QCryptographicHash hash(QCryptographicHash::Sha256);
        return hash.addData(&file) && hash.result() == sha256;
    }
};
}
