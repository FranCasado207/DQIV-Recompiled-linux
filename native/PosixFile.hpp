#pragma once
// The Linux side of the save and identity files: a lock beside them, and a new
// file written and flushed before it takes the old one's place.
#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <sys/file.h>
#include <unistd.h>

namespace pc {
struct PosixFile {
    int value = -1;

    ~PosixFile() {
        if (value >= 0) {
            close(value);
        }
    }
};

// -1 when another process holds it. The lock goes with the descriptor; the
// empty file stays (removing it would let two processes lock different files).
inline int lockFile(const std::filesystem::path& path) {
    const int file = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (file >= 0 && flock(file, LOCK_EX | LOCK_NB)) {
        close(file);
        return -1;
    }
    return file;
}

inline void writeNewFile(const std::filesystem::path& path, std::span<const std::uint8_t> bytes, bool& owned,
                         const char* what) {
    PosixFile file{open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644)};
    if (file.value < 0) {
        throw std::runtime_error(std::string("Cannot create ") + what);
    }
    owned = true;
    while (!bytes.empty()) {
        const auto written = write(file.value, bytes.data(), bytes.size());
        if (written < 0 && errno == EINTR) {
            continue;
        }
        if (written <= 0) {
            throw std::runtime_error(std::string("Cannot write ") + what);
        }
        bytes = bytes.subspan(static_cast<std::size_t>(written));
    }
    if (fsync(file.value)) {
        throw std::runtime_error(std::string("Cannot flush ") + what);
    }
}

// Atomic, and on disk: the directory's entry is flushed too.
inline bool publishFile(const std::filesystem::path& from, const std::filesystem::path& to) {
    std::error_code error;
    std::filesystem::rename(from, to, error);
    if (error) {
        return false;
    }
    if (PosixFile directory{open(to.parent_path().c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)};
        directory.value >= 0) {
        fsync(directory.value);
    }
    return true;
}
} // namespace pc
