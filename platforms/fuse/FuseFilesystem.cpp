#include "../../src/platform/ContentPaths.hpp"
#include "../../src/engine/EngineApi.hpp"
#define FUSE_USE_VERSION 31

#include "FuseFilesystem.hpp"

#include <fuse3/fuse.h>

#include <QProcess>
#include <QStringList>
#include <nlohmann/json.hpp>

#include <atomic>
#include <cerrno>
#include <climits>
#include <cstring>
#include <filesystem>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <stdexcept>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <unistd.h>
#ifdef __APPLE__
#include <sys/mount.h>
#endif

namespace desktop {

namespace fs = std::filesystem;
using Json = nlohmann::json;

#ifdef __APPLE__
using FuseAttributes = struct fuse_darwin_attr;
using FuseDirectoryFiller = fuse_darwin_fill_dir_t;
#else
using FuseAttributes = struct stat;
using FuseDirectoryFiller = fuse_fill_dir_t;
#endif

#ifndef __APPLE__
static void rejectExistingMount(const fs::path& location)
{
    QProcess inspect;

    inspect.start(
        "mountpoint",
        QStringList{
            "--quiet",
            "--",
            QString::fromStdString(location.string())
        });

    if (!inspect.waitForStarted(5000) ||
        !inspect.waitForFinished(5000) ||
        inspect.exitStatus() != QProcess::NormalExit) {

        throw std::runtime_error(
            "Unable to inspect library mount location");
    }

    if (inspect.exitCode() == 0)
        throw std::runtime_error(
            "Library location is already a mount point");

    // util-linux mountpoint returns 32 for a path that
    // is not a mount point.
    if (inspect.exitCode() != 32)
        throw std::runtime_error(
            "Unable to verify library mount location");
}

static void recoverStaleMount(const fs::path& location)
{
    struct stat status{};

    if (::lstat(location.c_str(), &status) == 0) {
        if (S_ISLNK(status.st_mode))
            throw std::runtime_error(
                "Library location must not be a symbolic link");

        return;
    }

    const int statError = errno;

    if (statError != ENOTCONN)
        return;

    const auto target =
        QString::fromStdString(location.string());

    QProcess inspect;

    inspect.start(
        "findmnt",
        QStringList{
            "--json",
            "--mountpoint", target,
            "--output", "TARGET,SOURCE,FSTYPE,OPTIONS"
        });

    if (!inspect.waitForStarted(5000) ||
        !inspect.waitForFinished(5000) ||
        inspect.exitStatus() != QProcess::NormalExit ||
        inspect.exitCode() != 0) {

        throw std::runtime_error(
            "Unable to identify disconnected filesystem");
    }

    const auto mounts = Json::parse(
        inspect.readAllStandardOutput().toStdString());

    const auto& filesystems = mounts.at("filesystems");

    if (filesystems.size() != 1)
        throw std::runtime_error(
            "Ambiguous disconnected filesystem");

    const auto& entry = filesystems.at(0);

    const auto options = QString::fromStdString(
        entry.at("options").get<std::string>())
        .split(',');

    const auto expectedOwner =
        QString("user_id=%1").arg(getuid());

    if (entry.at("target").get<std::string>() !=
            location.string() ||
        entry.at("source").get<std::string>() !=
            "RomM-On-Demand-Desktop" ||
        entry.at("fstype").get<std::string>() != "fuse" ||
        !options.contains(expectedOwner)) {

        throw std::runtime_error(
            "Refusing to unmount an unrelated filesystem");
    }

    // Recheck that the filesystem is still disconnected.
    if (::stat(location.c_str(), &status) == 0 ||
        errno != ENOTCONN) {

        throw std::runtime_error(
            "Filesystem state changed during recovery");
    }

    QProcess cleanup;

    cleanup.start(
        "fusermount3",
        QStringList{"-u", target});

    if (!cleanup.waitForStarted(5000) ||
        !cleanup.waitForFinished(10000) ||
        cleanup.exitStatus() != QProcess::NormalExit ||
        cleanup.exitCode() != 0) {

        throw std::runtime_error(
            "Unable to recover stale RomM filesystem");
    }

    if (::stat(location.c_str(), &status) != 0)
        throw std::runtime_error(
            "Library location remains inaccessible");
}

#else
static void rejectExistingMount(const fs::path& location)
{
    struct statfs* mounts = nullptr;
    const int count = getmntinfo(&mounts, MNT_NOWAIT);
    if (count <= 0)
        throw std::runtime_error("Unable to inspect mount table");
    const auto target = fs::canonical(location);
    for (int i = 0; i < count; ++i)
        if (target == fs::path(mounts[i].f_mntonname))
            throw std::runtime_error("Library location is already a mount point");
}
static void recoverStaleMount(const fs::path& location)
{
    struct stat status{};
    if (::lstat(location.c_str(), &status) == 0) {
        if (S_ISLNK(status.st_mode))
            throw std::runtime_error("Library location must not be a symbolic link");
    } else if (errno != ENOENT) {
        throw std::runtime_error("Library location is inaccessible; unmount any stale filesystem in Finder first");
    }
}
#endif

struct FuseFilesystem::Impl {
    static bool isIndexMarker(const char* path)
    {
        if (!path) return false;
        return std::strcmp(path, "/.nomedia") == 0
#ifdef __APPLE__
            || std::strcmp(path, "/.metadata_never_index") == 0
#endif
            ;
    }

    struct File {
        romm_file_id_t id;
        uint64_t size;
    };

    struct Catalog {
        std::map<std::string, File> files;
        std::map<std::string, std::set<std::string>> directories;
    };

    romm_engine_t* engine = nullptr;
    struct fuse* instance = nullptr;

    std::thread worker;
    std::atomic<bool> running{false};
    std::atomic<bool> acceptingOpens{false};
    std::atomic<unsigned> openFiles{0};

    mutable std::shared_mutex catalogMutex;
    std::mutex openMutex;

    Catalog catalog;

    static Impl& current()
    {
        return *static_cast<Impl*>(
            fuse_get_context()->private_data);
    }

    static int error(romm_result_t result)
    {
        switch (result) {
        case ROMM_OK:
            return 0;
        case ROMM_ERROR_NOT_FOUND:
            return -ENOENT;
        case ROMM_ERROR_INVALID_HANDLE:
            return -EBADF;
        case ROMM_ERROR_AUTHENTICATION:
            return -EACCES;
        case ROMM_ERROR_CANCELLED:
            return -EINTR;
        default:
            return -EIO;
        }
    }

    void loadCatalog()
    {
        size_t required = 0;

        auto result = desktop::engineApi().listContent(
            engine, nullptr, 0, &required);

        if (result != ROMM_ERROR_BUFFER_TOO_SMALL)
            throw std::runtime_error(
                desktop::engineApi().romm_result_string(result));

        std::vector<char> buffer;

        do {
            buffer.resize(required);

            result = desktop::engineApi().listContent(
                engine,
                buffer.data(),
                buffer.size(),
                &required);

        } while (result == ROMM_ERROR_BUFFER_TOO_SMALL);

        if (result != ROMM_OK)
            throw std::runtime_error(
                desktop::engineApi().romm_result_string(result));

        Catalog next;
        next.directories["/"].insert(".nomedia");
        next.directories["/"].insert("ROMs");
        next.directories["/"].insert("Firmware");
        next.directories["/ROMs"];
        next.directories["/Firmware"];
#ifdef __APPLE__
        next.directories["/"].insert(".metadata_never_index");
#endif

        for (const auto& entry : Json::parse(buffer.data())) {
            const auto path = desktop::mountedContentPath(entry);

            fs::path child(path);

            if (!child.is_absolute() ||
                child == "/" ||
                child.lexically_normal() != child)
                throw std::runtime_error(
                    "Invalid virtual catalog path");

            for (const auto& component : child) {
                if (component == "." || component == "..")
                    throw std::runtime_error(
                        "Unsafe virtual catalog path");
            }

            next.files.emplace(
                path,
                File{
                    entry.at("file_id").get<romm_file_id_t>(),
                    entry.at("size_bytes").get<uint64_t>()
                });

            while (child != "/") {
                const auto parent = child.parent_path();

                next.directories[parent.string()].insert(
                    child.filename().string());

                child = parent;
            }
        }

        std::unique_lock lock(catalogMutex);
        catalog = std::move(next);
    }

    static int attributes(
        const char* path,
        FuseAttributes* st,
        struct fuse_file_info*)
    {
        auto& self = current();

        std::shared_lock lock(self.catalogMutex);

        std::memset(st, 0, sizeof(*st));

#ifndef __APPLE__
        auto& uid = st->st_uid;
        auto& gid = st->st_gid;
        auto& mode = st->st_mode;
        auto& nlink = st->st_nlink;
        auto& size = st->st_size;
#else
        auto& uid = st->uid;
        auto& gid = st->gid;
        auto& mode = st->mode;
        auto& nlink = st->nlink;
        auto& size = st->size;
#endif
        uid = getuid();
        gid = getgid();

        if (isIndexMarker(path)) {
            mode = S_IFREG | 0444;
            nlink = 1;
            return 0;
        }

        if (self.catalog.directories.count(path)) {
            mode = S_IFDIR | 0555;
            nlink = 2;
            return 0;
        }

        const auto it = self.catalog.files.find(path);

        if (it == self.catalog.files.end())
            return -ENOENT;

        if (it->second.size >
            static_cast<uint64_t>(
                std::numeric_limits<off_t>::max()))
            return -EOVERFLOW;

        mode = S_IFREG | 0444;
        nlink = 1;
        size = static_cast<off_t>(it->second.size);

        return 0;
    }

    static int directory(
        const char* path,
        void* buffer,
        FuseDirectoryFiller fill,
        off_t offset,
        struct fuse_file_info*,
        enum fuse_readdir_flags)
    {
        if (offset < 0)
            return -EINVAL;

        auto& self = current();

        std::shared_lock lock(self.catalogMutex);

        const auto it =
            self.catalog.directories.find(path);

        if (it == self.catalog.directories.end())
            return -ENOENT;

        off_t position = 0;

        auto emitEntry = [&](const char* name) {
            ++position;

            if (position <= offset)
                return false;

            return fill(
                buffer, name, nullptr, position,
                static_cast<fuse_fill_dir_flags>(0)) != 0;
        };

        if (emitEntry(".") || emitEntry(".."))
            return 0;

        for (const auto& name : it->second) {
            if (emitEntry(name.c_str()))
                break;
        }

        return 0;
    }

    static int openRom(
        const char* path,
        struct fuse_file_info* info)
    {
        auto& self = current();

        if ((info->flags & O_ACCMODE) != O_RDONLY)
            return -EROFS;

        std::lock_guard openLock(self.openMutex);

        if (!self.acceptingOpens)
            return -EBUSY;

        if (isIndexMarker(path)) {
            info->fh = 0;
            return 0;
        }

        std::shared_lock catalogLock(self.catalogMutex);

        const auto it = self.catalog.files.find(path);

        if (it == self.catalog.files.end())
            return -ENOENT;

        romm_handle_t handle = 0;

        const auto result = desktop::engineApi().romm_engine_open_file(
            self.engine, it->second.id, &handle);

        if (result != ROMM_OK)
            return error(result);

        info->fh = handle;
        info->direct_io = 1;

        ++self.openFiles;

        return 0;
    }

    static int readRom(
        const char* path,
        char* buffer,
        size_t size,
        off_t offset,
        struct fuse_file_info* info)
    {
        if (offset < 0 || size > INT_MAX)
            return -EINVAL;

        auto& self = current();

        if (isIndexMarker(path)) return 0;

        size_t count = 0;

        const auto result = desktop::engineApi().romm_engine_read_at(
            self.engine,
            info->fh,
            static_cast<uint64_t>(offset),
            buffer,
            size,
            &count);

        if (result != ROMM_OK)
            return error(result);

        return static_cast<int>(count);
    }

    static int releaseRom(
        const char* path,
        struct fuse_file_info* info)
    {
        auto& self = current();

        if (isIndexMarker(path)) return 0;

        const auto result = desktop::engineApi().romm_engine_close_file(
            self.engine, info->fh);

        --self.openFiles;

        return error(result);
    }
};

FuseFilesystem::FuseFilesystem()
    : impl_(std::make_unique<Impl>())
{
}

FuseFilesystem::~FuseFilesystem()
{
    if (impl_->instance) {
        impl_->acceptingOpens = false;

        fuse_exit(impl_->instance);
        fuse_unmount(impl_->instance);

        if (impl_->worker.joinable())
            impl_->worker.join();

        fuse_destroy(impl_->instance);
    }
}

void FuseFilesystem::mount(
    romm_engine_t* engine,
    const std::string& location)
{
    auto& self = *impl_;

    if (!engine || self.instance)
        throw std::runtime_error(
            "Invalid filesystem mount state");

    const fs::path mountpoint(location);

    if (!mountpoint.is_absolute())
        throw std::runtime_error(
            "Mount location must be an absolute path");

    recoverStaleMount(mountpoint);

    fs::create_directories(mountpoint);

    rejectExistingMount(mountpoint);

    if (!fs::is_directory(mountpoint) ||
        !fs::is_empty(mountpoint))
        throw std::runtime_error(
            "Mount location must be an empty directory");

    self.engine = engine;
    self.loadCatalog();

    fuse_operations operations{};

    operations.getattr = Impl::attributes;
    operations.readdir = Impl::directory;
    operations.open = Impl::openRom;
    operations.read = Impl::readRom;
    operations.release = Impl::releaseRom;

    std::string options = "ro,default_permissions,";
#ifdef __APPLE__
    options += "volname=";
    for (char ch : mountpoint.lexically_normal().filename().string()) {
        if (ch == ',' || ch == '\\') options += '\\';
        options += ch;
    }
    options += ",";
#else
    options += "auto_unmount,";
#endif
    options += "fsname=RomM-On-Demand-Desktop,"
               "attr_timeout=0,entry_timeout=0,negative_timeout=0";
    struct fuse_args args = FUSE_ARGS_INIT(0, nullptr);

    if (fuse_opt_add_arg(&args, "romm-on-demand-desktop") != 0 ||
        fuse_opt_add_arg(&args, "-o") != 0 ||
        fuse_opt_add_arg(
            &args,
            options.c_str()) != 0) {

        fuse_opt_free_args(&args);

        throw std::runtime_error(
            "Unable to allocate FUSE arguments");
    }

    self.instance = fuse_new(
        &args,
        &operations,
        sizeof(operations),
        &self);

    fuse_opt_free_args(&args);

    if (!self.instance)
        throw std::runtime_error(
            "Unable to initialize FUSE");

    if (fuse_mount(
            self.instance,
            mountpoint.c_str()) != 0) {

        fuse_destroy(self.instance);
        self.instance = nullptr;

        throw std::runtime_error(
            "Unable to mount virtual library");
    }

    self.acceptingOpens = true;
    self.running = true;

    try {
        self.worker = std::thread([&self] {
            fuse_loop_mt(self.instance, 0);

            self.running = false;
            self.acceptingOpens = false;
        });
    } catch (...) {
        self.running = false;
        self.acceptingOpens = false;

        fuse_unmount(self.instance);
        fuse_destroy(self.instance);

        self.instance = nullptr;

        throw;
    }
}

void FuseFilesystem::unmount()
{
    auto& self = *impl_;

    if (!self.instance)
        return;

    {
        std::lock_guard lock(self.openMutex);

        const bool wasAccepting =
            self.acceptingOpens.exchange(false);

        if (self.running && self.openFiles != 0) {
            self.acceptingOpens = wasAccepting;

            throw std::runtime_error(
                "Close all running games before disconnecting");
        }
    }

    fuse_exit(self.instance);
    fuse_unmount(self.instance);

    if (self.worker.joinable())
        self.worker.join();

    fuse_destroy(self.instance);

    self.instance = nullptr;
    self.engine = nullptr;
    self.running = false;
    self.acceptingOpens = false;
    self.openFiles = 0;
}

bool FuseFilesystem::isMounted() const noexcept
{
    return impl_->running.load();
}

bool FuseFilesystem::hasOpenFiles() const noexcept
{
    return impl_->running.load() &&
           impl_->openFiles.load() != 0;
}

bool FuseFilesystem::refreshCatalog(bool reuseStaged)
{
    auto& self = *impl_;

    std::lock_guard lock(self.openMutex);

    if (!isMounted())
        throw std::runtime_error(
            "Virtual library is not mounted");

    int published = 0;

    const auto result = desktop::engineApi().romm_engine_refresh_catalog(
        self.engine,
        reuseStaged ? 1 : 0,
        &published);

    if (result != ROMM_OK)
        throw std::runtime_error(
            desktop::engineApi().romm_result_string(result));

    if (!published)
        return false;

    try {
        self.loadCatalog();
    } catch (...) {
        // The engine may already have published new file IDs.
        // Never allow new opens against an outdated mapping.
        self.acceptingOpens = false;
        throw;
    }

    self.acceptingOpens = self.running.load();

    return true;
}

}
