#pragma once
#include <Windows.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>

namespace scalpel {
// Borrowed handle: the owner must keep it open for the reader's lifetime.
// Single sampling thread; caller receives data only after an exact read.
class UserMemoryReader {
public:
    static constexpr DWORD max_read=65536;
    static constexpr std::uint64_t lowest_address=0x10000;
    static constexpr std::uint64_t highest_address=0x7ffffffeffff;
private:
    HANDLE process_;
    std::array<unsigned char,max_read> buffer_{};
public:
    explicit UserMemoryReader(HANDLE process):process_(process) {}
    void bytes(std::uint64_t address,void* destination,DWORD size) {
        if(!destination || !size || size>max_read || address<lowest_address ||
            address>highest_address || size-1>highest_address-address)
            throw std::runtime_error("Invalid user-memory read range/destination");
        SIZE_T received=0;
        const BOOL ok=ReadProcessMemory(process_,reinterpret_cast<const void*>(address),
            buffer_.data(),size,&received);
        const DWORD error=ok?ERROR_SUCCESS:GetLastError();
        if(!ok || received!=size)
            throw std::runtime_error("ReadProcessMemory: Win32="+std::to_string(error)+
                " requested="+std::to_string(size)+" received="+std::to_string(received)+
                "; complete sample discarded");
        std::memcpy(destination,buffer_.data(),size);
    }
};
}
