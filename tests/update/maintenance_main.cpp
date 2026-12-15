#include "../../src/update/EngineReplacement.hpp"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QLibrary>
#include <QDebug>
#include <QTemporaryDir>
#include "../../src/update/PackageDownload.hpp"
#include <QEventLoop>
#include <QTimer>
#include "../../src/update/ManifestAuthentication.hpp"

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    using namespace desktop;
    const auto args = app.arguments();
    if (args.size() != 5 && args.size() != 6) {
        qCritical() << "Usage: romm-update-maintenance-test MANIFEST REFERENCE_LIBRARY SIGNATURE PUBLIC_KEY_HEX [PREVIOUS_LIBRARY]";
        return 2;
    }
    try {
        QFile manifest(args.at(1));
        if (!manifest.open(QIODevice::ReadOnly) || manifest.size() > 1048576)
            throw std::runtime_error("Cannot read test manifest");
        const auto bytes = manifest.readAll();
        QFile signature(args.at(3));
        if (!signature.open(QIODevice::ReadOnly) || signature.size() != 64 ||
            !authenticateManifest(bytes, signature.readAll(), QByteArray::fromHex(args.at(4).toLatin1())))
            throw std::runtime_error("Manifest authentication failed");
        const auto package = UpdatePackage::parse(
            QJsonDocument::fromJson(bytes).object(), "engine");
        QTemporaryDir root;
        if (!root.isValid()) throw std::runtime_error("Cannot create isolated installation");
        const auto staged = root.filePath("downloaded.so");
        PackageDownload download;
        QEventLoop loop;
        QString failure;
        bool success = false;
        QObject::connect(&download, &PackageDownload::completed, &loop, [&](const QString&) {
            success = true; loop.quit();
        });
        QObject::connect(&download, &PackageDownload::failed, &loop, [&](const QString& reason) {
            failure = reason; loop.quit();
        });
        QTimer deadline;
        deadline.setSingleShot(true);
        QObject::connect(&deadline, &QTimer::timeout, &download, &PackageDownload::cancel);
        deadline.start(60000);
        if (download.start(package, staged)) loop.exec();
        if (!success) throw std::runtime_error(failure.toStdString());
        if (!package.verify(args.at(2))) throw std::runtime_error("Reference fixture mismatch");
        const auto installed = root.filePath("lib/libromm.so.1");
        if (args.size() == 6) {
            if (!QDir().mkpath(root.filePath("lib")) || !copyAtomically(args.at(5), installed))
                throw std::runtime_error("Cannot stage previous engine");
        }
        replaceLinuxEngine(package, staged, root.path());
        try {
        QLibrary library(root.filePath("lib/libromm.so.1"));
        if (!library.load()) throw std::runtime_error(library.errorString().toStdString());
        using Version = const char* (*)();
        using Abi = unsigned int (*)();
        const auto version = reinterpret_cast<Version>(library.resolve("romm_version_string"));
        const auto abi = reinterpret_cast<Abi>(library.resolve("romm_abi_version"));
        if (!version || !abi || abi() != 1 || QString::fromUtf8(version()) != package.version)
            throw std::runtime_error("Installed fixture runtime identity mismatch");
        qInfo() << "Installed and loaded isolated engine" << package.version;
        library.unload();
        } catch (const std::exception&) {
            if (args.size() != 6) throw;
            rollbackLinuxEngine(root.path());
            QFile restored(installed), original(args.at(5));
            if (!restored.open(QIODevice::ReadOnly) || !original.open(QIODevice::ReadOnly))
                throw std::runtime_error("Cannot verify recovery");
            QCryptographicHash a(QCryptographicHash::Sha256), b(QCryptographicHash::Sha256);
            if (!a.addData(&restored) || !b.addData(&original) || a.result() != b.result())
                throw std::runtime_error("Recovered engine differs from original");
            qInfo() << "Runtime failure: previous engine restored and verified";
            return 3;
        }
        return 0;
    } catch (const std::exception& error) {
        qCritical() << error.what();
        return 1;
    }
}
