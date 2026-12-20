// Redirects one 5-byte call or jmp, after checking that it goes where the caller expects.
#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <initializer_list>

inline uint8_t* near_page(uint8_t* around) {
    for (uintptr_t step = 0x10000; step < 0x70000000; step += 0x10000)
        for (uintptr_t at : {uintptr_t(around) - step, uintptr_t(around) + step})
            if (void* p = VirtualAlloc((void*)(at & ~uintptr_t(0xffff)), 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE))
                return (uint8_t*)p;
    return nullptr;
}

inline bool hook_call(uint8_t* game, uint32_t site_rva, uint32_t target_rva, void* fn, void** orig) {
    uint8_t* site = game + site_rva;
    int32_t offset;
    std::memcpy(&offset, site + 1, 4);
    if ((site[0] != 0xe8 && site[0] != 0xe9) || site + 5 + offset != game + target_rva) return false;

    uint8_t* stub = near_page(site);
    if (!stub) return false;
    const uint8_t jump[] = {0xff, 0x25, 0, 0, 0, 0};  // jmp [rip], the address follows
    std::memcpy(stub, jump, 6);
    std::memcpy(stub + 6, &fn, 8);
    DWORD old;
    const int64_t to_stub = stub - (site + 5);
    if (to_stub != int32_t(to_stub) || !VirtualProtect(stub, 0x1000, PAGE_EXECUTE_READ, &old) ||
        !VirtualProtect(site, 5, PAGE_EXECUTE_READWRITE, &old))
        return false;
    *orig = game + target_rva;
    offset = int32_t(to_stub);
    std::memcpy(site + 1, &offset, 4);
    VirtualProtect(site, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), site, 5);
    return true;
}
