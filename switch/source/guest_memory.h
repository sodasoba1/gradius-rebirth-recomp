#pragma once

#include <cstdint>

// Horizon-backed 4 GiB Wii guest address window. The pointer is published only
// after all required backing regions have been mapped successfully.
extern uint8_t* g_guest_mem;

bool guest_memory_init();
void guest_memory_release();
