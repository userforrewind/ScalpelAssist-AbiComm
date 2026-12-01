#pragma once
#include <Windows.h>
#include <cstdint>
#include <cstring>
#include <functional>
#include <stdexcept>
#include <string>

namespace scalpel {
class SharedMemoryDriver {
    static constexpr DWORD max_transfer = 0x10000;
    static constexpr DWORD batch_max = 64;
#pragma pack(push, 1)
    struct Region { std::uint64_t base, size; std::uint32_t state, protect, type, pad; };
    struct Item { std::uint64_t address; std::uint32_t offset, size; };
    struct Shared {
        volatile LONG seq, seq_out;
        std::uint32_t key, cmd, pid, size;
        std::uint64_t address;
        std::uint32_t protect, count, total;
        LONG status;
        std::uint32_t pad;
        Region region;
        Item items[batch_max];
        unsigned char data[max_transfer];
    };
#pragma pack(pop)
    HANDLE mapping_{}, mutex_{}, event_{};
    Shared* shared_{};
    DWORD pid_{}, key_{};
    static std::runtime_error error(const char* message, DWORD code) {
        return std::runtime_error(std::string(message) + ": Win32=" + std::to_string(code));
    }
    void send(std::uint32_t command, const std::function<void()>& prepare,
              const std::function<void()>& finish = {}) {
        // ESP/assist and the one-shot SQF client share this channel. A long
        // read batch may legitimately hold it for several seconds.
        DWORD wait = WaitForSingleObject(mutex_, 15000);
        if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED)
            throw error("Shared driver mutex", wait == WAIT_TIMEOUT ? ERROR_TIMEOUT : GetLastError());
        try {
            if (shared_->seq != shared_->seq_out)
                throw error("Shared driver busy", ERROR_BUSY);
            prepare();
            shared_->key = key_;
            shared_->cmd = command;
            const LONG target = InterlockedIncrement(&shared_->seq);
            // Older single-channel NaCoreFilter workers poll seq and have no request event.
            if (event_ && !SetEvent(event_)) throw error("Shared driver signal", GetLastError());
            const ULONGLONG deadline = GetTickCount64() + (command == 10 ? 15000 : 2000);
            while (shared_->seq_out != target) {
                if (GetTickCount64() >= deadline) throw error("Shared driver timeout", ERROR_TIMEOUT);
                SwitchToThread();
            }
            if (shared_->status < 0)
                throw std::runtime_error("Shared driver command=" + std::to_string(command) +
                    " pid=" + std::to_string(pid_) + " address=" +
                    std::to_string(shared_->address) + " NTSTATUS=" +
                    std::to_string(shared_->status));
            if (finish) finish();
        } catch (...) { ReleaseMutex(mutex_); throw; }
        ReleaseMutex(mutex_);
    }
public:
    explicit SharedMemoryDriver(DWORD pid) : pid_(pid) {
        HKEY registry{};
        LONG result = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\NaCoreFilter", 0, KEY_READ, &registry);
        if (result != ERROR_SUCCESS) throw error("NaCoreFilter registry", static_cast<DWORD>(result));
        wchar_t suffix[16]{};
        DWORD type{}, size = sizeof(key_);
        result = RegQueryValueExW(registry, L"Key", nullptr, &type, reinterpret_cast<BYTE*>(&key_), &size);
        if (result == ERROR_SUCCESS && (type != REG_DWORD || size != sizeof(key_) || !key_)) result = ERROR_INVALID_DATA;
        if (result == ERROR_SUCCESS) {
            size = sizeof(suffix);
            result = RegQueryValueExW(registry, L"Shm", nullptr, &type, reinterpret_cast<BYTE*>(suffix), &size);
            if (result == ERROR_SUCCESS && (type != REG_SZ || size != 18 || suffix[8] != 0 ||
                wcsspn(suffix, L"0123456789ABCDEFabcdef") != 8)) result = ERROR_INVALID_DATA;
        }
        RegCloseKey(registry);
        if (result != ERROR_SUCCESS) throw error("NaCoreFilter configuration", static_cast<DWORD>(result));
        const std::wstring name = std::wstring(L"Global\\") + suffix;
        mapping_ = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, name.c_str());
        if (!mapping_) throw error("Open NaCoreFilter mapping", GetLastError());
        try {
            shared_ = static_cast<Shared*>(MapViewOfFile(mapping_, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(Shared)));
            if (!shared_) throw error("Map NaCoreFilter mapping", GetLastError());
            mutex_ = CreateMutexW(nullptr, FALSE, L"Global\\RobRunSharedMemClient");
            if (!mutex_) throw error("NaCoreFilter client mutex", GetLastError());
            event_ = OpenEventW(EVENT_MODIFY_STATE, FALSE, (name + L"_Req").c_str());
            if (!event_ && GetLastError() != ERROR_FILE_NOT_FOUND)
                throw error("NaCoreFilter request event", GetLastError());
        } catch (...) { close(); throw; }
    }
    ~SharedMemoryDriver() { close(); }
    SharedMemoryDriver(const SharedMemoryDriver&) = delete;
    SharedMemoryDriver& operator=(const SharedMemoryDriver&) = delete;
    void close() {
        if (event_) CloseHandle(event_);
        if (mutex_) CloseHandle(mutex_);
        if (shared_) UnmapViewOfFile(shared_);
        if (mapping_) CloseHandle(mapping_);
        event_ = mutex_ = mapping_ = nullptr;
        shared_ = nullptr;
    }
    void bytes(std::uint64_t address, void* destination, DWORD size) {
        if (!destination || !size || size > max_transfer) throw std::runtime_error("Invalid shared read size");
        send(1, [&] { shared_->pid = pid_; shared_->address = address; shared_->size = size; },
            [&] { std::memcpy(destination, shared_->data, size); });
    }
    void write(std::uint64_t address, const void* source, DWORD size) {
        if (!source || !size || size > max_transfer) throw std::runtime_error("Invalid shared write size");
        send(2, [&] {
            shared_->pid = pid_; shared_->address = address; shared_->size = size;
            std::memcpy(shared_->data, source, size);
        });
    }
    std::uint64_t image_base() {
        std::uint64_t base{};
        send(3, [&] { shared_->pid = pid_; },
            [&] { std::memcpy(&base, shared_->data, sizeof(base)); });
        if (base < 0x10000 || base > 0x7ffffffeffff) throw std::runtime_error("Invalid shared image base");
        return base;
    }
    std::uint64_t allocate(std::uint64_t size, DWORD protection) {
        if (!size || size > 0x1000000) throw std::runtime_error("Invalid shared allocation size");
        std::uint64_t address{};
        send(7, [&] { shared_->pid = pid_; shared_->address = size; shared_->protect = protection; },
            [&] { std::memcpy(&address, shared_->data, sizeof(address)); });
        if (address < 0x10000 || address > 0x7ffffffeffff) throw std::runtime_error("Invalid shared allocation address");
        return address;
    }
    DWORD execute(std::uint64_t address) {
        if (address < 0x10000 || address > 0x7ffffffeffff) throw std::runtime_error("Invalid shared execution address");
        DWORD result{};
        send(10, [&] { shared_->pid = pid_; shared_->address = address; },
            [&] { std::memcpy(&result, shared_->data, sizeof(result)); });
        return result;
    }
    void free(std::uint64_t address) {
        if (address < 0x10000 || address > 0x7ffffffeffff) throw std::runtime_error("Invalid shared free address");
        send(11, [&] { shared_->pid = pid_; shared_->address = address; });
    }
    void flush(std::uint64_t address, DWORD size) {
        if (address < 0x10000 || address > 0x7ffffffeffff || !size || size > max_transfer)
            throw std::runtime_error("Invalid shared flush range");
        send(12, [&] { shared_->pid = pid_; shared_->address = address; shared_->size = size; });
    }
};
}
