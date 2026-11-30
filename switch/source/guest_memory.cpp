#include "guest_memory.h"

#include <switch.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
constexpr uint64_t kGuestWindowSize = 0x100000000ull;
constexpr size_t kGuestLargePage = 0x200000;
constexpr size_t kGuestPage = 0x1000;
constexpr size_t kGuestAllocationGranularity = 0x10000;

struct GuestStore {
    uint32_t guest_base;
    size_t guest_size;
    uint8_t* allocation;
    bool mapped;
};

uint8_t* g_guest_window = nullptr;
VirtmemReservation* g_guest_reservation = nullptr;
Handle g_guest_process = INVALID_HANDLE;

GuestStore g_guest_stores[] = {
    {0x80000000u, 0x01800000u, nullptr, false}, // Wii MEM1: 24 MiB
    {0x90000000u, 0x04000000u, nullptr, false}, // Wii MEM2: 64 MiB
    {0xE0000000u, 0x00010000u, nullptr, false}, // locked L1 cache: 64 KiB
};

size_t round_up_size(size_t value, size_t alignment) {
    return (value + alignment - 1u) & ~(alignment - 1u);
}

void log_svc_error(const char* operation, Result result) {
    std::fprintf(stderr,
                 "[switch] guest memory: %s failed: 0x%X (module %u, description %u)\n",
                 operation, result, R_MODULE(result), R_DESCRIPTION(result));
}

bool map_guest_store(GuestStore& store) {
    const size_t map_size = round_up_size(store.guest_size, kGuestPage);
    const size_t allocation_size = round_up_size(map_size, kGuestLargePage);

    store.allocation = static_cast<uint8_t*>(std::aligned_alloc(kGuestLargePage, allocation_size));
    if (!store.allocation) {
        std::fprintf(stderr,
                     "[switch] guest memory: unable to allocate %zu bytes for guest region 0x%08X\n",
                     allocation_size, store.guest_base);
        return false;
    }
    std::memset(store.allocation, 0, allocation_size);

    const u64 destination = reinterpret_cast<u64>(g_guest_window + store.guest_base);
    Result result = svcMapProcessCodeMemory(
        g_guest_process, destination, reinterpret_cast<u64>(store.allocation), map_size);
    if (R_FAILED(result)) {
        log_svc_error("svcMapProcessCodeMemory", result);
        return false;
    }
    store.mapped = true;

    result = svcSetProcessMemoryPermission(g_guest_process, destination, map_size, Perm_Rw);
    if (R_FAILED(result)) {
        log_svc_error("svcSetProcessMemoryPermission", result);
        return false;
    }
    return true;
}
} // namespace

uint8_t* g_guest_mem = nullptr;

void guest_memory_release() {
    bool can_release_window = true;

    for (size_t i = sizeof(g_guest_stores) / sizeof(g_guest_stores[0]); i-- > 0;) {
        GuestStore& store = g_guest_stores[i];
        if (store.mapped) {
            const u64 destination = reinterpret_cast<u64>(g_guest_window + store.guest_base);
            const Result result = svcUnmapProcessCodeMemory(
                g_guest_process, destination, reinterpret_cast<u64>(store.allocation),
                round_up_size(store.guest_size, kGuestPage));
            if (R_FAILED(result)) {
                log_svc_error("svcUnmapProcessCodeMemory", result);
                can_release_window = false;
                continue;
            }
            store.mapped = false;
        }

        if (store.allocation) {
            std::free(store.allocation);
            store.allocation = nullptr;
        }
    }

    g_guest_mem = nullptr;
    if (can_release_window && g_guest_reservation) {
        virtmemLock();
        virtmemRemoveReservation(g_guest_reservation);
        virtmemUnlock();
        g_guest_reservation = nullptr;
        g_guest_window = nullptr;
        g_guest_process = INVALID_HANDLE;
    } else if (g_guest_reservation) {
        std::fprintf(stderr,
                     "[switch] guest memory: retaining reservation because a mapped store could not be released\n");
    }
}

bool guest_memory_init() {
    if (g_guest_mem) return true;

    struct RequiredSvc { unsigned id; const char* name; };
    static const RequiredSvc required[] = {
        {0x73, "SetProcessMemoryPermission"},
        {0x77, "MapProcessCodeMemory"},
        {0x78, "UnmapProcessCodeMemory"},
    };
    for (const RequiredSvc& svc : required) {
        if (!envIsSyscallHinted(svc.id)) {
            std::fprintf(stderr,
                         "[switch] guest memory requires svc 0x%02X (%s). Launch with title takeover; album applet mode is unsupported.\n",
                         svc.id, svc.name);
            return false;
        }
    }

    g_guest_process = envGetOwnProcessHandle();
    const size_t reservation_size = kGuestWindowSize + kGuestLargePage;

    virtmemLock();
    void* found = virtmemFindCodeMemory(reservation_size, kGuestAllocationGranularity);
    if (found) g_guest_reservation = virtmemAddReservation(found, reservation_size);
    virtmemUnlock();

    if (!g_guest_reservation) {
        std::fprintf(stderr,
                     "[switch] guest memory: no free 4 GiB range in Horizon code memory\n");
        return false;
    }

    const uintptr_t aligned =
        (reinterpret_cast<uintptr_t>(found) + kGuestLargePage - 1u) &
        ~(static_cast<uintptr_t>(kGuestLargePage) - 1u);
    g_guest_window = reinterpret_cast<uint8_t*>(aligned);

    for (GuestStore& store : g_guest_stores) {
        if (!map_guest_store(store)) {
            guest_memory_release();
            return false;
        }
    }

    // Expose the base only when all three regions are mapped and writable.
    g_guest_mem = g_guest_window;
    std::atexit(guest_memory_release);

    std::fprintf(stderr,
                 "[switch] guest memory: 4 GiB virtual window at %p; 88.0625 MiB guest-visible, 90 MiB allocated (2 MiB alignment)\n",
                 static_cast<void*>(g_guest_window));
    return true;
}
