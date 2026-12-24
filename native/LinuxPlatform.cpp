#include "LinuxPlatform.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <link.h>
#include <stdexcept>
#include <sys/mman.h>
#include <unistd.h>

namespace pc {
namespace {
std::size_t pageSize() {
    return static_cast<std::size_t>(sysconf(_SC_PAGESIZE));
}

// The program headers of the executable itself: the first object listed.
template <typename Function>
void forEachLoadSegment(Function function) {
    auto callback = [](dl_phdr_info* info, std::size_t, void* data) {
        for (int i = 0; i < info->dlpi_phnum; ++i) {
            const auto& header = info->dlpi_phdr[i];
            if (header.p_type == PT_LOAD) {
                (*static_cast<Function*>(data))(info->dlpi_addr + header.p_vaddr, header.p_memsz,
                                                header.p_flags);
            }
        }
        return 1;
    };
    dl_iterate_phdr(callback, &function);
}

// The end of the process's first stack.
std::uintptr_t initialStackEnd() {
    std::uintptr_t end = 0;
    if (FILE* maps = std::fopen("/proc/self/maps", "r")) {
        char line[512];
        while (std::fgets(line, sizeof(line), maps)) {
            unsigned long low = 0, high = 0;
            if (std::strstr(line, "[stack]") && std::sscanf(line, "%lx-%lx", &low, &high) == 2) {
                end = high;
            }
        }
        std::fclose(maps);
    }
    return end;
}
} // namespace

StackBounds& currentStack() {
    static thread_local StackBounds bounds;
    return bounds;
}

StackBounds mapStack(std::size_t size) {
    const auto page = pageSize();
    size = (size + page - 1) & ~(page - 1);
    void* memory =
        mmap(nullptr, size + page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_STACK, -1, 0);
    if (memory == MAP_FAILED) {
        throw std::runtime_error("Could not allocate a native stack");
    }
    mprotect(memory, page, PROT_NONE);
    const auto low = reinterpret_cast<std::uintptr_t>(memory) + page;
    return {low, low + size};
}

void unmapStack(StackBounds stack) {
    if (stack.low) {
        const auto page = pageSize();
        munmap(reinterpret_cast<void*>(stack.low - page), stack.high - stack.low + page);
    }
}

void reserveHighAddresses() {
    // Room for the first stack (still in use until main moves off it) to grow.
    constexpr std::uintptr_t stackRoom = 64 * 1024 * 1024;
    const auto stackEnd = initialStackEnd();
    const std::uint64_t keepLow = stackEnd > stackRoom ? stackEnd - stackRoom : 0, keepHigh = stackEnd;
    const std::uint64_t page = pageSize(), limit = 0x100000000ull;
    std::uint64_t address = 0x80000000ull, size = 0x10000000;
    while (address < limit) {
        auto length = std::min(size, limit - address);
        if (address < keepHigh && address + length > keepLow) {
            if (address >= keepLow) {
                address = keepHigh;
                continue;
            }
            length = keepLow - address;
        }
        void* wanted = reinterpret_cast<void*>(static_cast<std::uintptr_t>(address));
        void* got = mmap(wanted, static_cast<std::size_t>(length), PROT_NONE,
                         MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
        if (got == wanted) {
            address += length;
            size = 0x10000000;
            continue;
        }
        if (got != MAP_FAILED) {
            munmap(got, static_cast<std::size_t>(length));
        }
        // Something is mapped there: smaller pieces, then step over it.
        if (size > page) {
            size /= 2;
        } else {
            address += page;
            size = 0x10000000;
        }
    }
}

void makeConstantDataWritable() {
    const auto page = pageSize();
    forEachLoadSegment([page](std::uintptr_t address, std::size_t size, unsigned flags) {
        if (flags & (PF_W | PF_X)) {
            return;
        }
        const auto begin = address & ~(page - 1), end = (address + size + page - 1) & ~(page - 1);
        if (mprotect(reinterpret_cast<void*>(begin), end - begin, PROT_READ | PROT_WRITE)) {
            std::fprintf(stderr, "Constant data stays read-only: %s\n", std::strerror(errno));
        }
    });
}

bool isExecutableData(std::uintptr_t value) {
    bool found = false;
    forEachLoadSegment([&](std::uintptr_t address, std::size_t size, unsigned flags) {
        found = found || (!(flags & PF_X) && value >= address && value - address < size);
    });
    return found;
}
} // namespace pc
