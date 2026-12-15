#pragma once
#include <QtGlobal>
#if defined(Q_OS_MACOS) && ROMM_DESKTOP_PRODUCTION
#include "MacEngineStore.hpp"
#include "UpdateTransaction.hpp"
#include <QTemporaryDir>
#include <cstdio>
#include <fcntl.h>

namespace desktop {
inline QString macBundleTransactionPath(const QString& bundle) {
    const auto suffix = QCryptographicHash::hash(bundle.toUtf8(), QCryptographicHash::Sha256)
        .toHex().left(20);
    return QDir(QFileInfo(bundle).absolutePath()).filePath(".romm-bundle-update-" + QString::fromLatin1(suffix));
}

inline void copyMacBundle(const QString& from, const QString& to) {
    QProcess copy;
    copy.start("/usr/bin/ditto", {from, to});
    if (!copy.waitForStarted(5000) || !copy.waitForFinished(180000) ||
        copy.exitStatus() != QProcess::NormalExit || copy.exitCode() != 0) {
        copy.kill();
        copy.waitForFinished(3000);
        throw std::runtime_error("Cannot copy the signed application bundle");
    }
}

inline bool assessMacBundle(const QString& bundle) {
    if (!verifyMacReleaseCode(bundle)) return false;
#if ROMM_MACOS_ADHOC
    // Release identity is authenticated by the Ed25519 manifest.
    // Ad-hoc signing verifies bundle integrity, not publisher identity.
    return true;
#else
    QProcess assessment;
    assessment.start("/usr/sbin/spctl", {"--assess", "--type", "execute", bundle});
    if (!assessment.waitForStarted(5000) || !assessment.waitForFinished(30000)) {
        assessment.kill();
        assessment.waitForFinished(3000);
        return false;
    }
    return assessment.exitStatus() == QProcess::NormalExit && assessment.exitCode() == 0;
#endif
}

class MacBundleTransaction {
    static constexpr auto executable = "Contents/MacOS/romm-on-demand-desktop";
    QString live_;
    QDir directory_;

    void swap() const {
        if (::renameatx_np(AT_FDCWD, QFile::encodeName(live_).constData(),
                          AT_FDCWD, QFile::encodeName(directory_.filePath("candidate.app")).constData(),
                          RENAME_SWAP) != 0)
            throw std::runtime_error("Cannot atomically exchange the application bundles");
    }

public:
    explicit MacBundleTransaction(const QString& bundle)
        : live_(bundle), directory_(macBundleTransactionPath(bundle)) {}

    void recover() const {
        if (!QFileInfo::exists(directory_.absolutePath())) return;
        if (!privateMacEngineStore(directory_.absolutePath()))
            throw std::runtime_error("Unsafe macOS transaction directory");
        const auto journal = directory_.filePath("state.json");
        if (!QFileInfo::exists(journal) && QDir().rmdir(directory_.absolutePath())) return;
        const auto state = QJsonDocument::fromJson(macEngineMetadata(journal, 4096)).object();
        const auto slot = directory_.filePath("candidate.app");
        const auto previous = UpdatePackage::fileIdentity(state.value("previous").toObject());
        const auto next = UpdatePackage::fileIdentity(state.value("next").toObject());
        const auto phase = state.value("phase").toString();
        const auto matches = [](const QString& path, const UpdatePackage& identity) {
            return !QFileInfo(path).isSymLink() &&
                   identity.verify(QDir(path).filePath(executable)) && verifyMacReleaseCode(path);
        };
        if (phase == "verified") {
            if (!matches(live_, next)) throw std::runtime_error("Installed macOS application changed");
        } else if (phase == "replacing") {
            if (!matches(live_, previous)) {
                if (!matches(slot, previous))
                    throw std::runtime_error("Cannot verify the previous macOS application");
                swap();
                if (!matches(live_, previous))
                    throw std::runtime_error("Restored macOS application failed verification");
            }
        } else {
            throw std::runtime_error("Invalid macOS transaction journal");
        }
        if (QFileInfo::exists(slot) && !QDir(slot).removeRecursively())
            throw std::runtime_error("Cannot remove the resolved macOS update slot");
        if (!QFile::remove(journal))
            throw std::runtime_error("Cannot clean the resolved macOS update journal");
        QDir().rmdir(directory_.absolutePath());
    }

    template<typename Probe>
    void install(const QString& staged, Probe probe) const {
        if (QFileInfo(live_).canonicalFilePath() != live_ || !verifyMacReleaseCode(live_) ||
            !assessMacBundle(staged))
            throw std::runtime_error("Installed or candidate bundle failed the configured macOS signing policy");
        const auto parent = QFileInfo(live_).absolutePath();
        QTemporaryDir prepared(QDir(parent).filePath(".romm-bundle-incoming-XXXXXX"));
        if (!prepared.isValid())
            throw std::runtime_error("The application directory is protected; use the macOS installer");
        const auto candidate = prepared.filePath("candidate.app");
        copyMacBundle(staged, candidate);
        if (!assessMacBundle(candidate))
            throw std::runtime_error("Copied macOS application failed release verification");
        QJsonObject state{{"phase", "replacing"},
            {"previous", identifyFile(QDir(live_).filePath(executable))},
            {"next", identifyFile(QDir(candidate).filePath(executable))}};
        writeUpdateMetadata(prepared.filePath("state.json"), QJsonDocument(state).toJson(QJsonDocument::Compact));
        if (QFileInfo::exists(directory_.absolutePath()) ||
            !QDir(parent).rename(QFileInfo(prepared.path()).fileName(), QFileInfo(directory_.absolutePath()).fileName()))
            throw std::runtime_error("A macOS update transaction already exists");
        try {
            swap();
            if (!verifyMacReleaseCode(live_))
                throw std::runtime_error("Installed bundle signature verification failed");
            probe();
            state.insert("phase", "verified");
            writeUpdateMetadata(directory_.filePath("state.json"), QJsonDocument(state).toJson(QJsonDocument::Compact));
        } catch (...) {
            recover();
            throw;
        }
        recover();
    }
};
}
#endif
