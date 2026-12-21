/*
 * Copyright (c) ouncebrew
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 */

// FPS build only (ATTACH=1 FPS=1, the manager's expert setting, for games that attach themselves):
// kaiHEN adds its attach module (core load + frame rate
// for NX2 Monitor / Sky-OC / Status Monitor) to 04... games only, so this module brings the same
// blocks along. Taken from kaiHEN's attach.c (subsdk_fps, ppkantorski main-sean-attach_fps): the
// core sampler, and fps.c unchanged. KaihenBlocks lies first in the module's read-write data
// (module.ld), Nx2AmiiboBlock after it, so the readers find both near the start of the region.
#include <switch/types.h>
#include <switch/result.h>
#include <switch/kernel/svc.h>
#include "fps.h"

__attribute__((visibility("hidden"), section(".data.kaihen_cpu"), aligned(64), used))
volatile KaihenBlocks kaihenBlocks = { 0 };

#define CPU_SAMPLE_NS   100000000LL   /* each core's window: 100 ms */
#define CPU_SETTLE_NS     1000000LL   /* waits for the move to a core: 1 ms */

static __attribute__((aligned(16))) u8 s_samplerStack[0x1000];

static inline u64 systemTick(void) {
    u64 tick;
    __asm__ __volatile__("mrs %0, cntpct_el0" : "=r"(tick));
    return tick;
}

static bool readIdleOn(s32 core, u64* out) {
    for (int attempt = 0; attempt < 20; attempt++) {
        if (R_SUCCEEDED(svcGetInfo(out, InfoType_IdleTickCount, INVALID_HANDLE, (u64)core)))
            return true;
        svcSleepThread(CPU_SETTLE_NS);
    }
    return false;
}

static void sampler(void* arg) {
    const u32 mask = (u32)(uintptr_t)arg;
    for (;;) {
        for (s32 core = 0; core < KAIHEN_CPU_CORES; core++) {
            if (!(mask & (1u << core)))
                continue;
            if (R_FAILED(svcSetThreadCoreMask(CUR_THREAD_HANDLE, core, 1u << core)))
                continue;
            u64 before = 0, after = 0;
            if (!readIdleOn(core, &before))
                continue;
            const u64 t0 = systemTick();
            svcSleepThread(CPU_SAMPLE_NS);
            if (!readIdleOn(core, &after))
                continue;
            const u64 t1 = systemTick();

            __atomic_add_fetch(&kaihenCpuLoad.seq, 1, __ATOMIC_RELEASE);   /* odd: writing */
            kaihenCpuLoad.idle[core]    = after - before;
            kaihenCpuLoad.window[core]  = t1 - t0;
            kaihenCpuLoad.updated[core] = t1;
            __atomic_add_fetch(&kaihenCpuLoad.seq, 1, __ATOMIC_RELEASE);   /* even: done */
            kaihenFpsPoll();   // (every 100 ms: the SDK's present variables, once filled)
        }
    }
}

static void startCpuSampler(void) {
    u64 cores = 0, priorities = 0;
    Result rc = svcGetInfo(&cores, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0);
    if (R_SUCCEEDED(rc))
        rc = svcGetInfo(&priorities, InfoType_PriorityMask, CUR_PROCESS_HANDLE, 0);
    const u32 mask = (u32)(cores & 0xFF);
    if (R_SUCCEEDED(rc) && (!mask || !priorities))
        rc = MAKERESULT(Module_Libnx, LibnxError_NotFound);

    kaihenCpuLoad.version   = KAIHEN_CPU_VERSION;
    kaihenCpuLoad.core_mask = mask;

    if (R_SUCCEEDED(rc)) {
        int lowest = 63;   /* the highest number is the lowest priority */
        while (lowest > 0 && !(priorities & (1ull << lowest)))
            lowest--;
        Handle thread = INVALID_HANDLE;
        rc = svcCreateThread(&thread, (void*)sampler, (void*)(uintptr_t)mask,
                             s_samplerStack + sizeof(s_samplerStack), lowest, -2);
        if (R_SUCCEEDED(rc)) {
            rc = svcStartThread(thread);
            svcCloseHandle(thread);
        }
    }
    kaihenCpuLoad.status = rc;
    __atomic_store_n(&kaihenCpuLoad.magic, KAIHEN_CPU_MAGIC, __ATOMIC_RELEASE);
}

/// Called from nx2amiiboInit after attach(): never in a game that also has kaiHEN's attach module
/// (the manager gives this build only to games that attach themselves).
__attribute__((visibility("hidden"))) void nx2amiiboGameStats(void) {
    startCpuSampler();
    kaihenFpsInit();
}
