// Stall watchdog: finds where the whole-process stalls come from (VI and audio both lose ~50 ms).
// Threads mark the start and end of anything that may block (log writes, fsync, GX parse, swap);
// a 5 ms watchdog thread logs one [stall] line per stall with what each of them was doing.
#pragma once
#include <atomic>
#include <cstdint>

enum WdSlot {
    WD_VI,          // retrace thread: begin = woke up (no end)
    WD_GX_PARSE,    // GX thread: parsing a FIFO burst
    WD_SWAP,        // GX/present thread: gl_thread_finish + eglSwapBuffers
    WD_FSYNC,       // UI thread: log fflush + fsync every 2 s
    WD_GUEST_LOG,   // guest thread: OSReport write
    WD_GX_LOG,      // GX thread: [perf] block write
    WD_N
};

uint64_t wd_now_ns();
extern std::atomic<uint64_t> g_wd_in[WD_N];    // start time while inside, 0 = not inside
extern std::atomic<uint64_t> g_wd_beg[WD_N];   // last start
extern std::atomic<uint64_t> g_wd_end[WD_N];   // last end

inline void wd_begin(int s) {
    uint64_t t = wd_now_ns();
    g_wd_in[s].store(t, std::memory_order_relaxed);
    g_wd_beg[s].store(t, std::memory_order_relaxed);
}
inline void wd_end(int s) {
    g_wd_in[s].store(0, std::memory_order_relaxed);
    g_wd_end[s].store(wd_now_ns(), std::memory_order_relaxed);
}

void watchdog_start();
