#include "../../src/update/UpdatePackage.hpp"
#include "../../src/update/EngineReplacement.hpp"
#include "../../src/update/ManifestAuthentication.hpp"
#include "../../src/update/UpdateChecker.hpp"
#include "../../src/update/RemoteStaging.hpp"
#include <QJsonArray>
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QDebug>
#include <cstdlib>

static void require(bool condition, const char* message) {
    if (!condition) qFatal("%s", message);
}
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    using namespace desktop;
    require(UpdateChecker::newer("1.2.3", "1.0.0"), "upgrade");
    require(!UpdateChecker::newer("1.0.0", "1.0.0"), "same version");
    require(!UpdateChecker::newer("1.0.0", "1.2.3"), "downgrade");
    require(UpdateChecker::newer("1.10.0", "1.2.0"), "numeric comparison");
    const auto release = [](const QString& version, bool assets, bool draft, bool prerelease) {
        QJsonArray entries;
        if (assets) {
            for (const auto& name : {QString("manifest.json"), QString("manifest.sig"),
                     packageAsset("engine", version, UpdatePackage::platform())})
                entries.append(QJsonObject{{"name", name}});
        }
        return QJsonObject{{"tag_name", "v" + version}, {"assets", entries},
                           {"draft", draft}, {"prerelease", prerelease}};
    };
    require(stableReleaseAssets({release("1.2.0", true, false, false),
                release("1.3.0", true, false, true), release("2.0.0", false, false, false),
                release("3.0.0", true, true, false), release("01.2.0", true, false, false),
                release("1.10.0", true, false, false)}, "engine") ==
                QStringList({"1.10.0", "1.2.0"}), "stable assets, source-only and numeric selection");
    require(assetRedirect(QUrl("https://release-assets.githubusercontent.com/object?signature=x")) &&
            !assetRedirect(QUrl("http://release-assets.githubusercontent.com/object")) &&
            !assetRedirect(QUrl("https://release-assets.githubusercontent.com.example.com/object")),
            "asset redirect restrictions");
    QTemporaryDir dir;
    require(dir.isValid(), "temporary directory");
    const auto path = dir.filePath("package");
    QFile file(path);
    require(file.open(QIODevice::WriteOnly), "fixture open");
    require(file.write("abc") == 3, "fixture write");
    file.close();
    QJsonObject metadata{{"url", "https://example.invalid/package"},
        {"sha256", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
        {"size", 3}};
    auto manifest = [&](int abi) {
        return QJsonObject{{"schema", 1}, {"engine", QJsonObject{
            {"version", "1.2.3"}, {"abi", abi},
            {"packages", QJsonObject{{UpdatePackage::platform(), metadata}}}}}};
    };
    auto package = UpdatePackage::parse(manifest(1), "engine");
    require(package.verify(path), "valid package");
    require(file.open(QIODevice::Append), "corruption open");
    file.write("x"); file.close();
    require(!package.verify(path), "corrupt package");
    bool rejected = false;
    try { UpdatePackage::parse(manifest(2), "engine"); }
    catch (const std::exception&) { rejected = true; }
    require(rejected, "wrong ABI");
    require(!authenticateManifest("manifest", QByteArray(64, 0), QByteArray(32, 0)),
            "invalid signature");
    // RFC 8032 test vector 2: one-byte message.
    const auto key = QByteArray::fromHex("3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c");
    const auto signature = QByteArray::fromHex(
        "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da"
        "085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00");
    require(authenticateManifest(QByteArray::fromHex("72"), signature, key), "valid RFC 8032 signature");
    require(!authenticateManifest(QByteArray::fromHex("73"), signature, key), "tampered message");
    auto damaged = signature;
    damaged[0] = char(damaged.at(0) ^ 1);
    require(!authenticateManifest(QByteArray::fromHex("72"), damaged, key), "tampered signature");
    require(!authenticateManifest(QByteArray::fromHex("72"), QByteArray(64, 0), key), "zero signature with valid key");
#ifdef Q_OS_LINUX
    require(QDir().mkpath(dir.filePath("installation/lib")), "installation directory");
    const auto root = dir.filePath("installation");
    const auto target = QDir(root).filePath("lib/libromm.so.1");
    QFile old(target);
    require(old.open(QIODevice::WriteOnly), "old engine open");
    require(old.write("old") == 3, "old engine write");
    old.close();
    require(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "restore fixture");
    require(file.write("abc") == 3, "restore fixture bytes");
    file.close();
    replaceLinuxEngine(package, path, root);
    require(package.verify(target), "installed engine integrity");
    QFile backup(target + ".previous");
    require(backup.open(QIODevice::ReadOnly), "backup exists");
    require(backup.readAll() == "old", "backup preserves original");
    backup.close();
    rejected = false;
    try { replaceLinuxEngine(package, path, root); }
    catch (const std::exception&) { rejected = true; }
    require(rejected && package.verify(target), "unresolved update blocks replacement");
    rollbackLinuxEngine(root);
    require(!QFileInfo::exists(target + ".previous"), "recovery backup cleanup");
    require(old.open(QIODevice::ReadOnly), "recovered engine open");
    require(old.readAll() == "old", "recovery restores original bytes");
    old.close();
    rejected = false;
    try { rollbackLinuxEngine(root); }
    catch (const std::exception&) { rejected = true; }
    require(rejected, "recovery without backup rejected");
    replaceLinuxEngine(package, path, root);
    require(file.open(QIODevice::Append), "corrupt staging");
    file.write("x"); file.close();
    rejected = false;
    try { replaceLinuxEngine(package, path, root); }
    catch (const std::exception&) { rejected = true; }
    require(rejected && package.verify(target), "corrupt staging preserves installed engine");
#endif
    qInfo() << "Updater metadata and replacement regression checks passed";
}
