#pragma once
#include <Windows.h>
#include <winternl.h>
#include <bit>
#include <sstream>
#include <stdexcept>

namespace scalpel {
// Inspect the granted mask; a non-null OpenProcess handle alone is insufficient.
inline ACCESS_MASK granted_process_access(HANDLE process) {
    const auto symbol=GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"NtQueryObject");
    if(!symbol) throw std::runtime_error("NtQueryObject unavailable; cannot validate process access");
    const auto query=std::bit_cast<decltype(&NtQueryObject)>(symbol);
    PUBLIC_OBJECT_BASIC_INFORMATION info{};
    const auto status=query(process,ObjectBasicInformation,&info,sizeof(info),nullptr);
    if(status<0) {
        std::ostringstream message;
        message<<"Process access query failed: NTSTATUS=0x"<<std::hex<<static_cast<ULONG>(status);
        throw std::runtime_error(message.str());
    }
    return info.GrantedAccess;
}
inline void require_process_access(HANDLE process,ACCESS_MASK required,const char* operation) {
    const auto granted=granted_process_access(process);
    const auto missing=required&~granted;
    if(missing) {
        std::ostringstream message;
        message<<"Process access restricted for "<<operation<<": required=0x"<<std::hex<<required
            <<" granted=0x"<<granted<<" missing=0x"<<missing
            <<"; OpenProcess returned a handle without the required rights; startup stopped";
        throw std::runtime_error(message.str());
    }
}
}
