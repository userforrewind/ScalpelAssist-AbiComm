#pragma once
#include <Windows.h>
#include <winioctl.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>
#include <memory>
#include "shared_memory_driver.hpp"
namespace scalpel {
class KernelMemoryReader {
    struct Command { unsigned long key; unsigned long pid; std::uintptr_t address; std::size_t size; };
    HANDLE device_ = INVALID_HANDLE_VALUE;
    std::unique_ptr<SharedMemoryDriver> shared_;
    DWORD pid_;
    unsigned long key_;
    std::array<unsigned char, 65536> buffer_{};
    static unsigned long xorshift(unsigned long x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
public:
    static constexpr DWORD max_read = 65536;
    static constexpr std::uint64_t lowest_address = 0x10000;
    static constexpr std::uint64_t highest_address = 0x7ffffffeffff;
    explicit KernelMemoryReader(DWORD pid) : pid_(pid) {
        std::string shared_error;
        try { shared_ = std::make_unique<SharedMemoryDriver>(pid); return; }
        catch (const std::exception& e) { shared_error = e.what(); }
        HKEY registry{}; DWORD boot = 0, length = sizeof boot;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Memory Management\\PrefetchParameters", 0, KEY_READ, &registry) != ERROR_SUCCESS)
            throw std::runtime_error("BootId registry open failed");
        auto result = RegQueryValueExW(registry, L"BootId", nullptr, nullptr, reinterpret_cast<BYTE*>(&boot), &length);
        RegCloseKey(registry);
        if (result != ERROR_SUCCESS || length != sizeof boot || !boot) throw std::runtime_error("BootId unavailable");
        key_ = xorshift(boot ^ 0x8F2A9C4Bul);
        if (!key_) key_ = 0xA5A5A5A5ul;
        device_ = CreateFileW(L"\\\\.\\AbiComm", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (device_ == INVALID_HANDLE_VALUE) throw std::runtime_error(
            "Open AbiComm: Win32=" + std::to_string(GetLastError()) + "; " + shared_error);
    }
    ~KernelMemoryReader() { if (device_ != INVALID_HANDLE_VALUE) CloseHandle(device_); }
    KernelMemoryReader(const KernelMemoryReader&) = delete;
    KernelMemoryReader& operator=(const KernelMemoryReader&) = delete;
    void bytes(std::uint64_t address, void* destination, DWORD size) {
        if (!destination || !size || size > max_read || address < lowest_address || address > highest_address || size - 1 > highest_address - address)
            throw std::runtime_error("Invalid kernel read range");
        if (shared_) { shared_->bytes(address, destination, size); return; }
        Command command{key_, pid_, static_cast<std::uintptr_t>(address), size}; DWORD returned = 0;
        if (!DeviceIoControl(device_, 0x222004, &command, sizeof command, buffer_.data(), size, &returned, nullptr) || returned != size)
            throw std::runtime_error("AbiComm read failed: Win32=" + std::to_string(GetLastError()) + " received=" + std::to_string(returned));
        std::memcpy(destination, buffer_.data(), size);
    }
    std::uint64_t image_base() {
        if (shared_) return shared_->image_base();
        Command command{key_, pid_, 0, 0};
        std::uintptr_t base = 0;
        DWORD returned = 0;
        if (!DeviceIoControl(device_, 0x222008, &command, sizeof command,
                &base, sizeof base, &returned, nullptr))
            throw std::runtime_error("AbiComm get base failed: Win32=" + std::to_string(GetLastError()));
        if (returned != sizeof base || base < lowest_address || base > highest_address)
            throw std::runtime_error("AbiComm returned invalid image base");
        return base;
    }
    void write(std::uint64_t address, const void* source, DWORD size) {
        if (!source || !size || size > max_read || address < lowest_address ||
            address > highest_address || size - 1 > highest_address - address)
            throw std::runtime_error("Invalid kernel write range");
        if (shared_) { shared_->write(address, source, size); return; }
        std::vector<unsigned char> input(sizeof(Command) + size);
        const Command command{key_, pid_, static_cast<std::uintptr_t>(address), size};
        std::memcpy(input.data(), &command, sizeof command);
        std::memcpy(input.data() + sizeof command, source, size);
        DWORD returned = 0;
        if (!DeviceIoControl(device_, 0x222010, input.data(),
                static_cast<DWORD>(sizeof command + size), nullptr, 0, &returned, nullptr))
            throw std::runtime_error("AbiComm write failed: Win32=" + std::to_string(GetLastError()));
    }
};
}
