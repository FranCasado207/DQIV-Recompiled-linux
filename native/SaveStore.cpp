#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include "PosixFile.hpp"
#endif
#include "SaveStore.hpp"
#include "AssetPack.hpp"
#include <algorithm>
#include <atomic>
#include <fstream>
#include <stdexcept>
#include <string>

namespace pc {
std::filesystem::path saveDirectory() {return executablePath().parent_path()/L"saves";}
std::filesystem::path defaultSavePath() {return saveDirectory()/L"dqiv_eur.sav";}
std::filesystem::path previousSaveDirectory() {
#ifdef _WIN32
    const DWORD count=GetEnvironmentVariableW(L"LOCALAPPDATA",nullptr,0);
    if(!count) return {};
    std::wstring value(count,L'\0');
    const DWORD copied=GetEnvironmentVariableW(L"LOCALAPPDATA",value.data(),count);
    if(!copied || copied>=count) return {};
    value.resize(copied);
    return std::filesystem::path(value)/L"DQIV-PC";
#else
    return {}; // Linux had no earlier version
#endif
}
namespace {
#ifdef _WIN32
struct Handle {
    HANDLE value=INVALID_HANDLE_VALUE;
    ~Handle() { if(value!=INVALID_HANDLE_VALUE) CloseHandle(value); }
};
#endif
void checkRange(std::uint32_t offset,std::size_t count) {
    if(offset>SaveStore::size || count>SaveStore::size-offset) throw std::out_of_range("Backup range exceeds 64 KiB");
}
std::array<std::uint8_t,SaveStore::size> readImage(const std::filesystem::path& path) {
    std::ifstream stream(path,std::ios::binary|std::ios::ate);
    if(!stream || stream.tellg()!=SaveStore::size) throw std::runtime_error("Invalid save file: expected exactly 65536 bytes");
    std::array<std::uint8_t,SaveStore::size> bytes;
    stream.seekg(0);
    if(!stream.read(reinterpret_cast<char*>(bytes.data()),bytes.size())) throw std::runtime_error("Cannot read save file");
    return bytes;
}
}
SaveStore::SaveStore(std::filesystem::path path):path_(std::filesystem::absolute(std::move(path))) {
    std::filesystem::create_directories(path_.parent_path());
    auto lockPath=path_; lockPath += L".lock";
#ifdef _WIN32
    Handle lock{CreateFileW(lockPath.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,
                          FILE_ATTRIBUTE_HIDDEN|FILE_FLAG_DELETE_ON_CLOSE,nullptr)};
    if(lock.value==INVALID_HANDLE_VALUE) throw std::runtime_error("Save file is in use or its directory is not writable");
#else
    PosixFile lock{lockFile(lockPath)};
    if(lock.value<0) throw std::runtime_error("Save file is in use or its directory is not writable");
#endif
    bytes_.fill(0xff);
    if(std::filesystem::exists(path_)) bytes_=readImage(path_);
#ifdef _WIN32
    lock_=lock.value; lock.value=INVALID_HANDLE_VALUE;
#else
    // Kept as descriptor + 1: a null pointer means none.
    lock_=reinterpret_cast<void*>(lock.value+1); lock.value=-1;
#endif
}
SaveStore::~SaveStore() {
#ifdef _WIN32
    if(lock_) CloseHandle(lock_);
#else
    if(lock_) close(static_cast<int>(reinterpret_cast<std::intptr_t>(lock_)-1));
#endif
}
void SaveStore::read(std::uint32_t offset,std::span<std::uint8_t> destination) const {
    checkRange(offset,destination.size());
    std::copy_n(bytes_.begin()+offset,destination.size(),destination.begin());
}
void SaveStore::write(std::uint32_t offset,std::span<const std::uint8_t> source) {
    checkRange(offset,source.size());
    if(source.empty()) return;
    auto candidate=bytes_;
    std::copy(source.begin(),source.end(),candidate.begin()+offset);
    static std::atomic<unsigned> sequence=0;
    auto temporary=path_;
#ifdef _WIN32
    temporary += L".pending-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64())+L"-"+std::to_wstring(sequence++);
#else
    temporary += L".pending-"+std::to_wstring(getpid())+L"-"+std::to_wstring(sequence++);
#endif
    bool owned=false;
    try {
        {
#ifdef _WIN32
            Handle file{CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr)};
            if(file.value==INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot create save transaction");
            owned=true;
            DWORD written=0;
            if(!WriteFile(file.value,candidate.data(),static_cast<DWORD>(candidate.size()),&written,nullptr) || written!=candidate.size() || !FlushFileBuffers(file.value))
                throw std::runtime_error("Cannot flush save transaction");
#else
            writeNewFile(temporary,candidate,owned,"save transaction");
#endif
        }
        if(readImage(temporary)!=candidate) throw std::runtime_error("Save readback verification failed");
#ifdef _WIN32
        if(!MoveFileExW(temporary.c_str(),path_.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
#else
        if(!publishFile(temporary,path_))
#endif
            throw std::runtime_error("Cannot publish save transaction");
        bytes_=candidate;
    } catch(...) {
        if(owned) { std::error_code ignored; std::filesystem::remove(temporary,ignored); }
        throw;
    }
}
}
