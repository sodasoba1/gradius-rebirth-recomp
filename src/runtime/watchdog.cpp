// Stall watchdog (see watchdog.h). One [stall] line per stall of 25 ms or more:
//   guest   = an interrupt (retrace/audio) was posted but the guest thread had not run it yet
//   vi      = time since the retrace thread last woke (normal: up to ~17 ms)
//   wd late = this thread woke late itself (the whole core/process was not scheduled)
//   gx/swap/fsync/oslog/gxlog = how long that thread had been inside that call (0 = not inside),
//   with "ended N ms ago" for a call that finished during the stall.
// calls = the guest's last function entries, newest first (look them up in config/symbols.txt).
#include "watchdog.h"
#include "host_thread.h"
#include "ppc.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <thread>

std::atomic<uint64_t> g_wd_in[WD_N], g_wd_beg[WD_N], g_wd_end[WD_N];

static const auto s_t0 = std::chrono::steady_clock::now();
uint64_t wd_now_ns() {
    return (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - s_t0).count();
}

extern std::atomic<unsigned long> g_irq_posted, g_irq_done;
extern std::atomic<uint64_t> g_idle_ns;
extern int g_log_level;

static const char* const k_name[WD_N] = {"vi", "gx", "swap", "fsync", "oslog", "gxlog"};

static void watchdog_thread() {
    const uint64_t period = 5000000ull, limit = 25000000ull;
    uint64_t next = wd_now_ns() + period;
    uint64_t pend_since = next, last_done = 0;
    bool in_stall = false;
    uint64_t st_t0 = 0, st_idle0 = 0, mx_guest = 0, mx_vi = 0, mx_late = 0, mx_in[WD_N] = {};
    uint32_t calls[8] = {};
    for (;;) {
        uint64_t now = wd_now_ns();
        if (next > now) std::this_thread::sleep_for(std::chrono::nanoseconds(next - now));
        now = wd_now_ns();
        uint64_t late = now > next ? now - next : 0;
        next = now + period;

        unsigned long posted = g_irq_posted.load(), done = g_irq_done.load();
        if (done != last_done || posted == done) { pend_since = now; last_done = done; }
        uint64_t guest = posted != done ? now - pend_since : 0;
        uint64_t vib = g_wd_beg[WD_VI].load(std::memory_order_relaxed);
        uint64_t vi = vib && now > vib ? now - vib : 0;
        uint64_t in[WD_N] = {};
        for (int s = 1; s < WD_N; s++) { uint64_t b = g_wd_in[s].load(std::memory_order_relaxed); in[s] = b && now > b ? now - b : 0; }

        bool bad = late >= limit || guest >= limit || vi >= limit + 17000000ull;
        for (int s = 1; s < WD_N; s++) if (s != WD_FSYNC && in[s] >= limit) bad = true;

        if (bad) {
            if (!in_stall) {
                in_stall = true; uint64_t vx = vi > 17000000ull ? vi - 17000000ull : 0; st_t0 = now - std::max(late, std::max(guest, vx));
                st_idle0 = g_idle_ns.load(); mx_guest = mx_vi = mx_late = 0;
                for (auto& m : mx_in) m = 0;
            }
            if (guest >= mx_guest) {   // the guest's call ring at the worst moment
                mx_guest = guest;
                unsigned i = g_call_ring_i;
                for (int k = 0; k < 8; k++) calls[k] = g_call_ring[(i - 1 - k) & 63];
            }
            mx_vi = std::max(mx_vi, vi); mx_late = std::max(mx_late, late);
            for (int s = 1; s < WD_N; s++) mx_in[s] = std::max(mx_in[s], in[s]);
        } else if (in_stall) {
            in_stall = false;
            if (g_log_level < 1) continue;
            char buf[512]; int n = 0;
            n += snprintf(buf + n, sizeof buf - n, "[stall] at %.2f s, %.0f ms: guest %.0f, vi %.0f, wd late %.0f, guest idle %.0f |",
                          st_t0 / 1e9, (now - st_t0) / 1e6, mx_guest / 1e6, mx_vi / 1e6, mx_late / 1e6, (g_idle_ns.load() - st_idle0) / 1e6);
            for (int s = 1; s < WD_N; s++) {
                uint64_t e = g_wd_end[s].load(std::memory_order_relaxed), b = g_wd_beg[s].load(std::memory_order_relaxed);
                if (mx_in[s]) n += snprintf(buf + n, sizeof buf - n, " %s %.0f", k_name[s], mx_in[s] / 1e6);
                else if (e >= st_t0 && b) n += snprintf(buf + n, sizeof buf - n, " %s %.0f (ended %.0f ms ago)", k_name[s], (e - b) / 1e6, (now - e) / 1e6);
            }
            n += snprintf(buf + n, sizeof buf - n, " | calls");
            for (int k = 0; k < 8 && n < (int)sizeof buf - 10; k++) n += snprintf(buf + n, sizeof buf - n, " %08X", calls[k]);
            fprintf(stderr, "%s\n", buf);
        }
    }
}

void watchdog_start() {
    if (g_log_level < 1 || getenv("NO_WATCHDOG")) return;   // log off: nothing to report, no 5 ms thread
    host_thread_spawn(watchdog_thread, 64u << 10, HOST_CORE_IO, true);
}
