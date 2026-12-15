#pragma once

#if __has_include(<archive.h>) && __has_include(<archive_entry.h>)
#include <archive.h>
#include <archive_entry.h>
#elif defined(__linux__) && !ROMM_DESKTOP_PRODUCTION
// Stable libarchive 3 C ABI for development hosts with the runtime alone.
// Release builds always use the library's installed development headers.
#include <cstddef>
#include <cstdint>
#include <sys/types.h>
struct archive;
struct archive_entry;
extern "C" {
archive* archive_read_new();
int archive_read_support_format_tar(archive*);
int archive_read_open_filename(archive*, const char*, size_t);
int archive_read_next_header(archive*, archive_entry**);
ssize_t archive_read_data(archive*, void*, size_t);
int archive_read_free(archive*);
const char* archive_entry_pathname(archive_entry*);
mode_t archive_entry_filetype(archive_entry*);
const char* archive_entry_hardlink(archive_entry*);
const char* archive_entry_symlink(archive_entry*);
int64_t archive_entry_size(archive_entry*);
int archive_entry_sparse_count(archive_entry*);
}
#define ARCHIVE_OK 0
#define ARCHIVE_EOF 1
#define AE_IFREG 0100000
#define AE_IFDIR 0040000
#define AE_IFLNK 0120000
#else
#error "Libarchive development headers are required"
#endif
