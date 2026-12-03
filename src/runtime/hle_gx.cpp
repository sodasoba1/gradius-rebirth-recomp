// GXDrawDone with a configurable amount of CPU/GPU overlap.
//
// The game ends every frame with GXDrawDone, GXCopyDisp, GXDrawDone. On the Wii the GPU draws while
// the CPU builds the frame, so those waits are short. Here the GX thread does the rendering work
// (FIFO parsing, vertex transform, GL submission) and the game logic runs first and draws last, so
// waiting for each frame to finish serialises the two: a frame costs logic time + render time.
//
// This replacement issues the draw-done command exactly like the SDK (GXSetDrawDone), but the wait
// (GXWaitDrawDone) only waits for the draw-done issued `2 * gpu_frames_ahead` calls earlier (two calls
// per frame), so the game builds frame N+1 while the GX thread renders frame N. Draw-done interrupts
// still arrive for every command, in order, and the SDK's finish handler still runs for each one.
// gpu_frames_ahead = 0 waits for the command just issued (the original behaviour).
#include "hle.h"
#include "config.h"
#include "funcs.h"
#include <atomic>
#include <chrono>
#include <deque>

uint64_t gx_fifo_write_pos();   // gx_fifo.cpp: stream position written by the game
uint64_t gx_drawdone_pos();     // gx_fifo.cpp: end of the last draw-done the GX thread executed
std::atomic<uint64_t> g_ns_ddwait{0};   // time the game spent waiting in GXDrawDone (perf log)

// SDK addresses (Gradius ReBirth USA v257 main.dol, see config/symbols.txt; offsets from GXDrawDone f_800DEB30)
#define F_OSDisableInterrupts f_800CBAA0
#define F_OSRestoreInterrupts f_800CBAE0
#define F_OSSleepThread       f_800CF9E0
#define F_GXSetDirtyState     f_800DEF80
#define F_PPCSync             f_800C4F90
static const uint32_t kGXDataPtr   = 0xFFFF9A80u;   // r2-relative: __GXData
static const uint32_t kDrawDoneFlg = 0xFFFFA6E0u;   // r13-relative: DrawDone (u8)
static const uint32_t kFinishQueue = 0xFFFFA6D8u;   // r13-relative: FinishQueue (OSThreadQueue)
static const uint32_t kWGPipe      = 0xCC008000u;

void hle_GXDrawDone(Ctx* c) {
    const uint32_t lr = c->lr, sp = c->r[1];
    // own stack frame, so callees save their LR where the SDK's GXDrawDone would let them
    c->r[1] = sp - 0x20; W32S(c->r[1], sp);

    // ---- GXSetDrawDone
    F_OSDisableInterrupts(c);
    const uint32_t lvl = c->r[3];
    W8(kWGPipe, 0x61);
    W32(kWGPipe, 0x45000002u);                 // BP PE_DONE
    const uint64_t mine = gx_fifo_write_pos();
    const uint32_t gx = R32(c->r[2] + kGXDataPtr);
    if (R32(gx + 0x5FC)) { c->r[3] = lvl; F_GXSetDirtyState(c); }
    for (int i = 0; i < 8; i++) W32(kWGPipe, 0);   // GXFlush padding
    F_PPCSync(c);
    W8(c->r[13] + kDrawDoneFlg, 0);
    c->r[3] = lvl; F_OSRestoreInterrupts(c);
    W16(gx + 2, 0);

    // ---- GXWaitDrawDone, relaxed by gpu_frames_ahead
    static std::deque<uint64_t> issued;
    const size_t ahead = 2u * (size_t)std::max(0, g_cfg.gpu_frames_ahead);
    issued.push_back(mine);
    while (issued.size() > ahead + 1) issued.pop_front();
    const uint64_t need = issued.size() > ahead ? issued.front() : 0;

    if (gx_drawdone_pos() < need) {
        auto t0 = std::chrono::steady_clock::now();
        F_OSDisableInterrupts(c);
        const uint32_t lvl2 = c->r[3];
        while (gx_drawdone_pos() < need) {
            // a draw-done for an earlier command set the flag: not ours yet, wait for the next one
            if (R8(c->r[13] + kDrawDoneFlg)) { W8(c->r[13] + kDrawDoneFlg, 0); continue; }
            c->r[3] = c->r[13] + kFinishQueue;
            F_OSSleepThread(c);                // woken by GXFinishInterruptHandler
            IRQCHK(c);
        }
        c->r[3] = lvl2; F_OSRestoreInterrupts(c);
        g_ns_ddwait += (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
    }

    c->r[1] = sp;
    c->lr = lr;
}
