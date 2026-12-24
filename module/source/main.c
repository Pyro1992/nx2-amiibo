// nx2amiibo: virtual amiibo for a Switch 2 game under kaiHEN, like emuiibo on Atmosphere.
//
// Goes to one game as sdmc:/kaihen/contents/<program id>/exefs/subsdk9 (LayeredFS gives it
// the next free subsdk slot). rtld runs its initializer after it relocated the game's
// modules, before the game's main. It points the game's import slots for nn::nfp's
// functions at its own, which pass everything through to the SDK until the overlay
// places a virtual amiibo; then the game sees that amiibo on its NFC reader.
//
// The overlay (NX2 Amiibo) finds Nx2AmiiboBlock, first in this module's read-write data,
// through kaiHEN's ro:dmnt (needs [modules] attach = 1), writes the figure into it and
// bumps place_seq. A thread of this module signals the game's activate / deactivate
// events; the real reader's events are forwarded, so real amiibo keep working.
//
// Built with -mbranch-protection=standard: the game's indirect calls need landing pads.
// Module walking and import patching come from NX2 Monitor's fpsmod, which is based on
// kaiHEN's attach module (GPL-2.0, ouncebrew); so is this file.
#include <string.h>
#include <switch/types.h>
#include <switch/result.h>
#include <switch/arm/counter.h>
#include <switch/kernel/svc.h>
#include "../../common/nx2amiibo_block.h"

#if defined(NX2AMIIBO_ATTACH) || defined(NX2AMIIBO_GLOBAL)
// For a game kaiHEN's attach module is off for (kaihen.ini [game.<id>] attach = 0, TotK):
// the module gives RO the game's process itself, as kaiHEN's attach.c does, so the
// overlay can reach it. Never together with the attach module in the same game.
#include <switch/sf/service.h>
#include <kaihen/protocol.h>

extern Result nnSmInitialize(void) __asm__("_ZN2nn2sm10InitializeEv") __attribute__((weak));
extern void nnSmFinalize(void) __asm__("_ZN2nn2sm8FinalizeEv") __attribute__((weak));
extern Result nnSmGetServiceHandle(Handle* out, const char* name, size_t length)
    __asm__("_ZN2nn2sm16GetServiceHandleEPNS_3svc6HandleEPKcm") __attribute__((weak));

static void attach(void) {
    if (!nnSmInitialize || !nnSmFinalize || !nnSmGetServiceHandle) return;
    if (R_FAILED(nnSmInitialize())) return;
    static const char Name[] = "ldr:ro";
    Handle session = INVALID_HANDLE;
    const Result rc = nnSmGetServiceHandle(&session, Name, sizeof(Name) - 1);
    nnSmFinalize();
    if (R_FAILED(rc)) return;
    Service ro;
    serviceCreate(&ro, session);
    const u64 pid_placeholder = 0;
    if (R_FAILED(serviceDispatchIn(&ro, KaihenRoCommand_AttachProcess, pid_placeholder,
            .in_send_pid = true, .in_num_handles = 1, .in_handles = {CUR_PROCESS_HANDLE})))
        serviceClose(&ro);
}
#endif

#define HIDDEN __attribute__((visibility("hidden")))

#ifdef NX2AMIIBO_FPS
HIDDEN void nx2amiiboGameStats(void);
#endif

/// rtld keeps its record of this module here; MOD0 points at it.
HIDDEN __attribute__((aligned(16))) u8 kaihenModuleObject[0x400];

HIDDEN __attribute__((section(".data.nx2amiibo_block"), aligned(16), used))
volatile Nx2AmiiboBlock g_block = {
    .magic = NX2AMIIBO_MAGIC,
    .version = NX2AMIIBO_VERSION,
#ifdef NX2AMIIBO_GLOBAL
    .status = NX2AMIIBO_IS_GLOBAL,
#endif
};

#include "../walk.inc"

// ---------------------------------------------------------------- the SDK's nn::os

typedef struct { u8 raw[0x80]; } __attribute__((aligned(16))) SysEvent;   // nn::os::SystemEventType
typedef struct { u8 raw[0x400]; } __attribute__((aligned(16))) OsThread;  // nn::os::ThreadType

extern u32 osCreateSystemEvent(void* ev, int clearMode, bool interProcess)
    __asm__("_ZN2nn2os17CreateSystemEventEPNS0_15SystemEventTypeENS0_14EventClearModeEb") __attribute__((weak));
extern void osSignalSystemEvent(void* ev)
    __asm__("_ZN2nn2os17SignalSystemEventEPNS0_15SystemEventTypeE") __attribute__((weak));
extern bool osTryWaitSystemEvent(void* ev)
    __asm__("_ZN2nn2os18TryWaitSystemEventEPNS0_15SystemEventTypeE") __attribute__((weak));
extern u32 osCreateThread(void* t, void (*fn)(void*), void* arg, void* stack, size_t size, int prio)
    __asm__("_ZN2nn2os12CreateThreadEPNS0_10ThreadTypeEPFvPvES3_S3_mi") __attribute__((weak));
extern void osStartThread(void* t) __asm__("_ZN2nn2os11StartThreadEPNS0_10ThreadTypeE") __attribute__((weak));
extern void osSleepThread(s64 ns) __asm__("_ZN2nn2os11SleepThreadENS_8TimeSpanE") __attribute__((weak));

// ---------------------------------------------------------------- nn::nfp

typedef struct { u8 raw[8]; } DeviceHandle;
enum { StateInit = 0, StateSearch = 1, StateActive = 2, StateDeactive = 3, StateMount = 4, StateUnexpected = 5 };

// nfp results (module 115), as emuiibo returns them
#define ResultDeviceNotFound MAKERESULT(115, 64)
#define ResultNeedRestart MAKERESULT(115, 96)
#define ResultAreaNeedsToBeCreated MAKERESULT(115, 128)
#define ResultNotRegistered MAKERESULT(115, 120)
#define ResultAccessIdMisMatch MAKERESULT(115, 152)
#define ResultAreaAlreadyCreated MAKERESULT(115, 168)

typedef u64 (*Fn)(u64, u64, u64, u64);
enum {
    F_Initialize, F_Finalize, F_ListDevices, F_StartDetection, F_StopDetection, F_GetDeviceState,
    F_Mount3, F_Mount2, F_Unmount, F_GetModelInfo, F_GetTagInfo, F_GetCommonInfo,
    F_AttachActivate, F_AttachDeactivate, F_GetNpadId, F_GetRegisterInfo, F_OpenArea, F_GetArea,
    F_SetArea, F_Flush, F_CreateArea, F_RecreateArea,
    F_InitExt, F_ExtInfo, F_GetExt, F_SetExt, F_Count
};
static Fn s_real[F_Count];

#define MAX_DEV 4
static const DeviceHandle kFakeHandle = {{'N', 'X', '2', 'A', 'M', 'B', 0, 1}};
static DeviceHandle s_dev[MAX_DEV];
static int s_ndev;
static bool s_fake;                       // the virtual reader is listed (no real one)
static int s_vdev = -1;                   // index of the reader the virtual amiibo is on

static void* s_gameAct[MAX_DEV];          // the game's events
static void* s_gameDeact[MAX_DEV];
static SysEvent s_realAct[MAX_DEV], s_realDeact[MAX_DEV];   // the real reader's
static bool s_realActOk[MAX_DEV], s_realDeactOk[MAX_DEV];

static volatile bool s_detecting[MAX_DEV];
static volatile bool s_tagOn;             // virtual tag on the reader
static volatile bool s_mounted;
static volatile u64 s_removeAt;           // tick: take the tag off (after the game read it)
static volatile int s_removedDev = -1;     // the virtual tag was lifted off this reader: "removed"

static OsThread s_thread;
static u8 s_stack[0x4000] __attribute__((aligned(0x1000)));
static bool s_threadStarted;

static int devIndex(const DeviceHandle* h) {
    if (!h) return -1;
    for (int i = 0; i < s_ndev; i++)
        if (memcmp(&s_dev[i], h, sizeof(*h)) == 0) return i;
    return -1;
}
static bool isFake(const DeviceHandle* h) { return h && memcmp(h, &kFakeHandle, sizeof(*h)) == 0; }

/// The call is about the reader the virtual amiibo is on, while it lies there.
static bool virtualFor(const DeviceHandle* h) {
    if (isFake(h)) return true;
    const int i = devIndex(h);
    return i >= 0 && i == s_vdev && s_tagOn;
}

static void setStatus(u32 bit, bool on) {
    if (on) g_block.status |= bit;
    else g_block.status &= ~bit;
}

static void signal(void* ev) {
    if (ev && osSignalSystemEvent) osSignalSystemEvent(ev);
}

static void tagOn(void) {
    s_removedDev = -1;
    const int d = s_vdev >= 0 ? s_vdev : 0;
    s_vdev = d;
    s_tagOn = true;
    s_mounted = false;
    s_removeAt = 0;
    setStatus(NX2AMIIBO_TAG_ON, true);
    g_block.calls[NX2C_Activated]++;
    signal(s_gameAct[d]);
}

static void tagOff(void) {
    if (!s_tagOn) return;
    // as on a real reader: after the tag is lifted it reads "removed" (Deactive) until the
    // game starts or stops detection again, not "searching"
    if (s_vdev >= 0 && s_detecting[s_vdev]) s_removedDev = s_vdev;
    s_tagOn = false;
    s_mounted = false;
    s_removeAt = 0;
    setStatus(NX2AMIIBO_TAG_ON | NX2AMIIBO_MOUNTED, false);
    g_block.calls[NX2C_Deactivated]++;
    if (s_vdev >= 0) signal(s_gameDeact[s_vdev]);
}

static void eventThread(void* arg) {
    (void)arg;
    setStatus(NX2AMIIBO_THREAD, true);
    for (;;) {
        // the overlay's requests
        if (g_block.remove_seq != g_block.removed_seq) {
            g_block.removed_seq = g_block.remove_seq;
            tagOff();
        }
        if (g_block.place_seq != g_block.taken_seq) {
            g_block.taken_seq = g_block.place_seq;
            if (s_tagOn) tagOff();
            s_vdev = s_vdev >= 0 ? s_vdev : 0;
            for (int i = 0; i < s_ndev; i++)
                if (s_detecting[i]) { s_vdev = i; break; }
            if (s_detecting[s_vdev]) tagOn();
            else s_tagOn = true, setStatus(NX2AMIIBO_TAG_ON, true);   // shown once detection starts
        }
        // a tap: off the reader a moment after the game read it
        if (s_removeAt && armGetSystemTick() >= s_removeAt && !g_block.keep) tagOff();
        // the real reader's events, passed on to the game's
        for (int i = 0; i < s_ndev; i++) {
            if (s_realActOk[i] && osTryWaitSystemEvent(&s_realAct[i]) && !(i == s_vdev && s_tagOn))
                signal(s_gameAct[i]);
            if (s_realDeactOk[i] && osTryWaitSystemEvent(&s_realDeact[i]) && !(i == s_vdev && s_tagOn))
                signal(s_gameDeact[i]);
        }
        osSleepThread(50 * 1000 * 1000);
    }
}

static void startThread(void) {
    if (s_threadStarted || !osCreateThread || !osStartThread || !osSleepThread || !osTryWaitSystemEvent)
        return;
    if (osCreateThread(&s_thread, eventThread, NULL, s_stack, sizeof(s_stack), 16) == 0) {
        osStartThread(&s_thread);
        s_threadStarted = true;
    }
}

// ---------------------------------------------------------------- the hooks

static u64 hInitialize(void) {
    g_block.calls[NX2C_Initialize]++;
    const u64 r = s_real[F_Initialize](0, 0, 0, 0);
    setStatus(NX2AMIIBO_INITIALIZED, true);
    startThread();
    return r;
}

/// The variant a game uses for figures with an extended area (Kirby Air Riders): same as Initialize
static u64 hInitializeExt(void) {
    g_block.calls[NX2C_Initialize]++;
    const u64 r = s_real[F_InitExt](0, 0, 0, 0);
    setStatus(NX2AMIIBO_INITIALIZED, true);
    startThread();
    return r;
}

static u64 hFinalize(void) {
    g_block.calls[NX2C_Finalize]++;
    setStatus(NX2AMIIBO_INITIALIZED | NX2AMIIBO_DETECTING, false);
    for (int i = 0; i < MAX_DEV; i++) s_detecting[i] = false;
    return s_real[F_Finalize](0, 0, 0, 0);
}

static u32 hListDevices(DeviceHandle* out, int* count, int max) {
    g_block.calls[NX2C_ListDevices]++;
    u32 rc = (u32)s_real[F_ListDevices]((u64)out, (u64)count, (u64)max, 0);
    if (rc == 0 && count && *count > 0) {
        s_fake = false;
        s_ndev = *count < MAX_DEV ? *count : MAX_DEV;
        memcpy(s_dev, out, (size_t)s_ndev * sizeof(DeviceHandle));
    } else if (out && count && max > 0) {
        // no real reader: list a virtual one
        s_fake = true;
        s_ndev = 1;
        s_dev[0] = kFakeHandle;
        out[0] = kFakeHandle;
        *count = 1;
        rc = 0;
    }
    setStatus(NX2AMIIBO_FAKE_DEVICE, s_fake);
    return rc;
}

static u32 hAttachEvent(int which, void* ev, const DeviceHandle* h) {
    g_block.calls[which ? NX2C_AttachDeactivate : NX2C_AttachActivate]++;
    const int i = devIndex(h);
    if (i < 0 || !osCreateSystemEvent)
        return (u32)s_real[which ? F_AttachDeactivate : F_AttachActivate]((u64)ev, (u64)h, 0, 0);
    // the game gets an event of ours; the real reader's goes to the thread
    if (!isFake(h)) {
        SysEvent* real = which ? &s_realDeact[i] : &s_realAct[i];
        const u32 rc = (u32)s_real[which ? F_AttachDeactivate : F_AttachActivate]((u64)real, (u64)h, 0, 0);
        if (which) s_realDeactOk[i] = rc == 0;
        else s_realActOk[i] = rc == 0;
    }
    osCreateSystemEvent(ev, 1 /* AutoClear */, false);
    if (which) s_gameDeact[i] = ev;
    else s_gameAct[i] = ev;
    startThread();
    return 0;
}
static u32 hAttachActivate(void* ev, const DeviceHandle* h) { return hAttachEvent(0, ev, h); }
static u32 hAttachDeactivate(void* ev, const DeviceHandle* h) { return hAttachEvent(1, ev, h); }

static u32 hStartDetection(const DeviceHandle* h) {
    g_block.calls[NX2C_StartDetection]++;
    const int i = devIndex(h);
    u32 rc = 0;
    if (!isFake(h)) rc = (u32)s_real[F_StartDetection]((u64)h, 0, 0, 0);
    if (i >= 0) {
        if (i == s_removedDev) s_removedDev = -1;
        if (rc == 0 || (s_tagOn && i == s_vdev)) s_detecting[i] = true;
        setStatus(NX2AMIIBO_DETECTING, true);
        // an amiibo placed before the game looked for one
        if (s_tagOn && (s_vdev < 0 || s_vdev == i)) {
            s_vdev = i;
            tagOn();
            rc = 0;
        }
    }
    return rc;
}

static u32 hStopDetection(const DeviceHandle* h) {
    g_block.calls[NX2C_StopDetection]++;
    const int i = devIndex(h);
    u32 rc = 0;
    if (!isFake(h)) rc = (u32)s_real[F_StopDetection]((u64)h, 0, 0, 0);
    if (i >= 0) {
        s_detecting[i] = false;
        if (i == s_removedDev) s_removedDev = -1;
        if (i == s_vdev && s_tagOn) {
            // detection ends: the game is done with it. A tapped amiibo is off now;
            // one that stays is shown again at the next StartDetection.
            s_mounted = false;
            setStatus(NX2AMIIBO_MOUNTED, false);
            if (!g_block.keep) tagOff();
            rc = 0;
        }
    }
    bool any = false;
    for (int k = 0; k < MAX_DEV; k++) any |= s_detecting[k];
    setStatus(NX2AMIIBO_DETECTING, any);
    return rc;
}

static u32 hGetDeviceState(const DeviceHandle* h) {
    g_block.calls[NX2C_GetDeviceState]++;
    u32 st;
    const int i = devIndex(h);
    if (i >= 0 && i == s_removedDev && !s_tagOn && s_detecting[i]) {
        st = StateDeactive;
    } else if (virtualFor(h)) {
        if (!s_detecting[i < 0 ? 0 : i]) st = StateInit;
        else if (!s_tagOn) st = StateSearch;
        else st = s_mounted ? StateMount : StateActive;
    } else if (isFake(h)) {
        st = s_detecting[0] ? StateSearch : StateInit;
    } else {
        st = (u32)s_real[F_GetDeviceState]((u64)h, 0, 0, 0);
    }
    g_block.game_state = st;
    return st;
}

static volatile bool s_areaOpen;

static u32 mountCommon(const DeviceHandle* h) {
    s_mounted = true;
    s_areaOpen = false;
    setStatus(NX2AMIIBO_MOUNTED, true);
    (void)h;
    return 0;
}
static u32 hMount3(const DeviceHandle* h, u32 type, u32 target) {
    g_block.calls[NX2C_Mount]++;
    if (virtualFor(h)) return mountCommon(h);
    if (isFake(h)) return ResultDeviceNotFound;
    return (u32)s_real[F_Mount3]((u64)h, type, target, 0);
}
static u32 hMount2(const DeviceHandle* h, u32 type) {
    g_block.calls[NX2C_Mount]++;
    if (virtualFor(h)) return mountCommon(h);
    if (isFake(h)) return ResultDeviceNotFound;
    return (u32)s_real[F_Mount2]((u64)h, type, 0, 0);
}

static u32 hUnmount(const DeviceHandle* h) {
    g_block.calls[NX2C_Unmount]++;
    if (virtualFor(h)) {
        s_mounted = false;
        setStatus(NX2AMIIBO_MOUNTED, false);
        // a tap: lifted 1.5 s after the game is done with it
        s_removeAt = armGetSystemTick() + armGetSystemTickFreq() * 3 / 2;
        return 0;
    }
    if (isFake(h)) return ResultDeviceNotFound;
    return (u32)s_real[F_Unmount]((u64)h, 0, 0, 0);
}

static u32 hGetModelInfo(u8* out, const DeviceHandle* h) {
    g_block.calls[NX2C_GetModelInfo]++;
    if (virtualFor(h)) {
        if (!s_mounted) return ResultNeedRestart;
        for (int k = 0; k < 0x40; k++) out[k] = g_block.model[k];
        g_block.served++;
        return 0;
    }
    if (isFake(h)) return ResultDeviceNotFound;
    return (u32)s_real[F_GetModelInfo]((u64)out, (u64)h, 0, 0);
}

static u32 hGetTagInfo(u8* out, const DeviceHandle* h) {
    g_block.calls[NX2C_GetTagInfo]++;
    if (virtualFor(h)) {
        memset(out, 0, 0x58);
        for (int k = 0; k < 10; k++) out[k] = g_block.uid[k];
        out[10] = g_block.uid_len ? g_block.uid_len : 7;
        *(u32*)(out + 0x20) = 1;   // protocol: type A
        *(u32*)(out + 0x24) = 2;   // tag type: type 2
        return 0;
    }
    if (isFake(h)) return ResultDeviceNotFound;
    return (u32)s_real[F_GetTagInfo]((u64)out, (u64)h, 0, 0);
}

static u32 hGetCommonInfo(u8* out, const DeviceHandle* h) {
    g_block.calls[NX2C_GetCommonInfo]++;
    if (virtualFor(h)) {
        if (!s_mounted) return ResultNeedRestart;
        memset(out, 0, 0x40);
        *(u16*)(out + 0) = g_block.year ? g_block.year : 2024;
        out[2] = g_block.month ? g_block.month : 1;
        out[3] = g_block.day ? g_block.day : 1;
        *(u16*)(out + 4) = g_block.write_counter;
        out[6] = g_block.version_byte;
        *(u32*)(out + 8) = 0xD8;   // application area size
        return 0;
    }
    if (isFake(h)) return ResultDeviceNotFound;
    return (u32)s_real[F_GetCommonInfo]((u64)out, (u64)h, 0, 0);
}

static u32 hGetNpadId(u32* out, const DeviceHandle* h) {
    g_block.calls[NX2C_GetNpadId]++;
    if (isFake(h)) {
        *out = 0;   // player 1
        return 0;
    }
    return (u32)s_real[F_GetNpadId]((u64)out, (u64)h, 0, 0);
}

static u32 hGetRegisterInfo(u8* out, const DeviceHandle* h) {
    g_block.calls[NX2C_GetRegisterInfo]++;
    if (virtualFor(h)) {
        if (!s_mounted) return ResultNeedRestart;
        if (!g_block.has_mii) return ResultNotRegistered;   // like an unregistered real figure
        memset(out, 0, 0x100);
        for (int k = 0; k < 0x58; k++) out[k] = g_block.mii[k];
        *(u16*)(out + 0x58) = g_block.reg_year ? g_block.reg_year : 2024;
        out[0x5A] = g_block.reg_month ? g_block.reg_month : 1;
        out[0x5B] = g_block.reg_day ? g_block.reg_day : 1;
        for (int k = 0; k < 40 && g_block.nickname[k]; k++) out[0x5C + k] = (u8)g_block.nickname[k];
        out[0x5C + 41] = g_block.font_region;
        return 0;
    }
    if (isFake(h)) return ResultDeviceNotFound;
    return (u32)s_real[F_GetRegisterInfo]((u64)out, (u64)h, 0, 0);
}

static u32 hOpenArea(const DeviceHandle* h, u32 accessId) {
    g_block.calls[NX2C_OpenArea]++;
    if (virtualFor(h)) {
        if (!s_mounted) return ResultNeedRestart;
        if (!g_block.area_exists) return ResultAreaNeedsToBeCreated;
        if (g_block.area_access_id != accessId) return ResultAccessIdMisMatch;
        s_areaOpen = true;
        return 0;
    }
    if (isFake(h)) return ResultDeviceNotFound;
    return (u32)s_real[F_OpenArea]((u64)h, accessId, 0, 0);
}

static u32 hGetArea(u8* buf, u64* outSize, const DeviceHandle* h, u64 size) {
    g_block.calls[NX2C_GetArea]++;
    if (virtualFor(h)) {
        if (!s_mounted || !s_areaOpen) return ResultNeedRestart;
        const u64 n = size < 0xD8 ? size : 0xD8;
        for (u64 k = 0; k < n; k++) buf[k] = g_block.area[k];
        if (outSize) *outSize = n;
        return 0;
    }
    if (isFake(h)) return ResultDeviceNotFound;
    return (u32)s_real[F_GetArea]((u64)buf, (u64)outSize, (u64)h, size);
}

static u32 hSetArea(const DeviceHandle* h, const u8* data, u64 size) {
    g_block.calls[NX2C_SetArea]++;
    if (virtualFor(h)) {
        if (!s_mounted || !s_areaOpen) return ResultNeedRestart;
        const u64 n = size < 0xD8 ? size : 0xD8;
        for (u64 k = 0; k < 0xD8; k++) g_block.area[k] = k < n ? data[k] : 0;
        return 0;
    }
    if (isFake(h)) return ResultDeviceNotFound;
    return (u32)s_real[F_SetArea]((u64)h, (u64)data, size, 0);
}

static u32 hFlush(const DeviceHandle* h) {
    g_block.calls[NX2C_Flush]++;
    if (virtualFor(h)) {
        if (!s_mounted) return ResultNeedRestart;
        g_block.write_counter++;
        g_block.area_dirty_seq++;   // the overlay saves it to the SD card
        return 0;
    }
    if (isFake(h)) return ResultDeviceNotFound;
    return (u32)s_real[F_Flush]((u64)h, 0, 0, 0);
}

/// nn::nfp::ApplicationAreaCreateInfo: access id, initial data, its size
typedef struct { u32 accessId; u32 _pad; const u8* data; u32 size; } CreateInfo;

static u32 createArea(const DeviceHandle* h, const CreateInfo* ci, bool recreate) {
    g_block.calls[NX2C_CreateArea]++;
    if (virtualFor(h)) {
        if (!s_mounted) return ResultNeedRestart;
        if (g_block.area_exists && !recreate) return ResultAreaAlreadyCreated;
        const u32 n = ci->size < 0xD8 ? ci->size : 0xD8;
        for (u32 k = 0; k < 0xD8; k++) g_block.area[k] = (ci->data && k < n) ? ci->data[k] : 0;
        g_block.area_access_id = ci->accessId;
        g_block.area_exists = 1;
        g_block.write_counter++;
        g_block.area_dirty_seq++;
        s_areaOpen = true;
        return 0;
    }
    if (isFake(h)) return ResultDeviceNotFound;
    return (u32)s_real[recreate ? F_RecreateArea : F_CreateArea]((u64)h, (u64)ci, 0, 0);
}
static u32 hCreateArea(const DeviceHandle* h, const CreateInfo* ci) { return createArea(h, ci, false); }

// Extended application area: format 3 figures (Kirby Air Riders) have 0x60 more bytes next to the
// normal area, reached while the normal one is open; saved with Flush like it.
#define EXT_SIZE 0x60u
static bool isFormat3(void) { return g_block.format == 3; }

/// nn::nfp::ExtendedApplicationAreaInfo: only its first word (the size) is known; nothing else is written
static u32 hExtInfo(u8* out, const DeviceHandle* h) {
    g_block.ext_calls++;
    if (virtualFor(h)) {
        if (!s_mounted || !s_areaOpen) return ResultNeedRestart;
        if (out) *(u32*)out = isFormat3() ? EXT_SIZE : 0;
        return 0;
    }
    if (isFake(h)) return ResultDeviceNotFound;
    return (u32)s_real[F_ExtInfo]((u64)out, (u64)h, 0, 0);
}

static u32 hGetExt(u8* buf, u64* outSize, const DeviceHandle* h, u64 size) {
    g_block.ext_calls++;
    if (virtualFor(h)) {
        if (!s_mounted || !s_areaOpen) return ResultNeedRestart;
        const u64 n = !isFormat3() ? 0 : size < EXT_SIZE ? size : EXT_SIZE;
        for (u64 k = 0; k < n; k++) buf[k] = g_block.extended[k];
        if (outSize) *outSize = n;
        return 0;
    }
    if (isFake(h)) return ResultDeviceNotFound;
    return (u32)s_real[F_GetExt]((u64)buf, (u64)outSize, (u64)h, size);
}

static u32 hSetExt(const DeviceHandle* h, const u8* data, u64 size) {
    g_block.ext_calls++;
    if (virtualFor(h)) {
        if (!s_mounted || !s_areaOpen || !isFormat3() || !data) return ResultNeedRestart;
        const u64 n = size < EXT_SIZE ? size : EXT_SIZE;
        for (u64 k = 0; k < EXT_SIZE; k++) g_block.extended[k] = k < n ? data[k] : 0;
        g_block.ext_exists = 1;   // saved with the next Flush (area_dirty_seq)
        return 0;
    }
    if (isFake(h)) return ResultDeviceNotFound;
    return (u32)s_real[F_SetExt]((u64)h, (u64)data, size, 0);
}
static u32 hRecreateArea(const DeviceHandle* h, const CreateInfo* ci) { return createArea(h, ci, true); }

// ---------------------------------------------------------------- install

typedef struct { const char* sym; int idx; const void* hook; } HookDef;
static const HookDef kHooks[] = {
    {"_ZN2nn3nfp10InitializeEv", F_Initialize, (const void*)hInitialize},
    {"_ZN2nn3nfp8FinalizeEv", F_Finalize, (const void*)hFinalize},
    {"_ZN2nn3nfp11ListDevicesEPNS0_12DeviceHandleEPii", F_ListDevices, (const void*)hListDevices},
    {"_ZN2nn3nfp14StartDetectionERKNS0_12DeviceHandleE", F_StartDetection, (const void*)hStartDetection},
    {"_ZN2nn3nfp13StopDetectionERKNS0_12DeviceHandleE", F_StopDetection, (const void*)hStopDetection},
    {"_ZN2nn3nfp14GetDeviceStateERKNS0_12DeviceHandleE", F_GetDeviceState, (const void*)hGetDeviceState},
    {"_ZN2nn3nfp5MountERKNS0_12DeviceHandleENS0_9ModelTypeENS0_11MountTargetE", F_Mount3, (const void*)hMount3},
    {"_ZN2nn3nfp5MountERKNS0_12DeviceHandleENS0_9ModelTypeE", F_Mount2, (const void*)hMount2},
    {"_ZN2nn3nfp7UnmountERKNS0_12DeviceHandleE", F_Unmount, (const void*)hUnmount},
    {"_ZN2nn3nfp12GetModelInfoEPNS0_9ModelInfoERKNS0_12DeviceHandleE", F_GetModelInfo, (const void*)hGetModelInfo},
    {"_ZN2nn3nfp10GetTagInfoEPNS0_7TagInfoERKNS0_12DeviceHandleE", F_GetTagInfo, (const void*)hGetTagInfo},
    {"_ZN2nn3nfp13GetCommonInfoEPNS0_10CommonInfoERKNS0_12DeviceHandleE", F_GetCommonInfo, (const void*)hGetCommonInfo},
    {"_ZN2nn3nfp19AttachActivateEventEPNS_2os15SystemEventTypeERKNS0_12DeviceHandleE", F_AttachActivate, (const void*)hAttachActivate},
    {"_ZN2nn3nfp21AttachDeactivateEventEPNS_2os15SystemEventTypeERKNS0_12DeviceHandleE", F_AttachDeactivate, (const void*)hAttachDeactivate},
    {"_ZN2nn3nfp9GetNpadIdEPjRKNS0_12DeviceHandleE", F_GetNpadId, (const void*)hGetNpadId},
    {"_ZN2nn3nfp15GetRegisterInfoEPNS0_12RegisterInfoERKNS0_12DeviceHandleE", F_GetRegisterInfo, (const void*)hGetRegisterInfo},
    {"_ZN2nn3nfp19OpenApplicationAreaERKNS0_12DeviceHandleEj", F_OpenArea, (const void*)hOpenArea},
    {"_ZN2nn3nfp18GetApplicationAreaEPvPmRKNS0_12DeviceHandleEm", F_GetArea, (const void*)hGetArea},
    {"_ZN2nn3nfp18SetApplicationAreaERKNS0_12DeviceHandleEPKvm", F_SetArea, (const void*)hSetArea},
    {"_ZN2nn3nfp5FlushERKNS0_12DeviceHandleE", F_Flush, (const void*)hFlush},
    {"_ZN2nn3nfp21CreateApplicationAreaERKNS0_12DeviceHandleERKNS0_25ApplicationAreaCreateInfoE", F_CreateArea, (const void*)hCreateArea},
    {"_ZN2nn3nfp23RecreateApplicationAreaERKNS0_12DeviceHandleERKNS0_25ApplicationAreaCreateInfoE", F_RecreateArea, (const void*)hRecreateArea},
    {"_ZN2nn3nfp37InitializeWithExtendedApplicationAreaEv", F_InitExt, (const void*)hInitializeExt},
    {"_ZN2nn3nfp30GetExtendedApplicationAreaInfoEPNS0_27ExtendedApplicationAreaInfoERKNS0_12DeviceHandleE", F_ExtInfo, (const void*)hExtInfo},
    {"_ZN2nn3nfp26GetExtendedApplicationAreaEPvPmRKNS0_12DeviceHandleEm", F_GetExt, (const void*)hGetExt},
    {"_ZN2nn3nfp26SetExtendedApplicationAreaERKNS0_12DeviceHandleEPKvm", F_SetExt, (const void*)hSetExt},
};

/// How many modules other than this one have an import slot for name
static u32 countImports(const char* name, u64 self) {
    u32 n = 0;
    for (int i = 0; i < s_nmods; i++) {
        const Module* m = &s_mods[i];
        if (m->base <= self && self < m->end) continue;
        const Rela* tables[2] = {m->rela, m->jmprel};
        const u64 sizes[2] = {m->relasz, m->jmprelsz};
        for (int t = 0; t < 2; t++) {
            if (!tables[t]) continue;
            for (u64 r = 0; r < sizes[t] / sizeof(Rela); r++) {
                const u32 symIdx = (u32)(tables[t][r].r_info >> 32);
                const char* n2 = symIdx ? symName(m, symIdx) : NULL;
                if (n2 && strcmp(n2, name) == 0) { n++; break; }
            }
        }
    }
    return n;
}

static void hook(void) {
    findModules();
    const u64 self = (u64)&hook;
    // everything or nothing: a game must not see half of the hooks
    for (unsigned k = 0; k < sizeof(kHooks) / sizeof(kHooks[0]); k++) {
        const u64 real = findDefinition(kHooks[k].sym, self, NULL, NULL);
        s_real[kHooks[k].idx] = (Fn)real;
        if (real) g_block.defs_found |= 1u << kHooks[k].idx;
        if (countImports(kHooks[k].sym, self))
            g_block.imports_seen |= 1u << kHooks[k].idx;
    }
    const void* const os[6] = {(const void*)osCreateSystemEvent, (const void*)osSignalSystemEvent,
                               (const void*)osTryWaitSystemEvent, (const void*)osCreateThread,
                               (const void*)osStartThread, (const void*)osSleepThread};
    for (int k = 0; k < 6; k++)
        if (os[k]) g_block.os_found |= 1u << k;
    static const int kNeeded[] = {F_Initialize, F_ListDevices, F_StartDetection, F_StopDetection,
                                  F_GetDeviceState, F_Unmount, F_GetModelInfo, F_AttachActivate,
                                  F_AttachDeactivate};
    for (unsigned k = 0; k < sizeof(kNeeded) / sizeof(kNeeded[0]); k++)
        if (!s_real[kNeeded[k]]) { g_block.fail_step = 1; return; }
    if (!osCreateSystemEvent || !osSignalSystemEvent || !osTryWaitSystemEvent || !osCreateThread)
        { g_block.fail_step = 2; return; }
    u32 patched = 0;
    for (unsigned k = 0; k < sizeof(kHooks) / sizeof(kHooks[0]); k++) {
        const u64 real = (u64)s_real[kHooks[k].idx];
        if (real) patched += patchImports(kHooks[k].sym, real, (u64)kHooks[k].hook, self, 0);
    }
    g_block.hooked_slots = patched;
    if (!patched) g_block.fail_step = 3;
    setStatus(NX2AMIIBO_HOOKED, patched != 0);
}

#ifdef NX2AMIIBO_GLOBAL
// The global build (sdmc:/kaihen/subsdks/nx2-amiibo.nso): kaiHEN loads one file into every
// 64-bit game, also into those that read no amiibo or have the per-game module.

/// A module other than this one whose read-write data starts with @p magic (first 0x400
/// bytes, on 16 bytes: where the overlay and the FPS readers look, too)
static bool otherModuleHas(const char* magic, u64 self) {
    for (int i = 0; i < s_nmods; i++) {
        const Module* m = &s_mods[i];
        if (m->base <= self && self < m->end) continue;
        for (u64 at = m->base; at < m->end;) {
            MemoryInfo mi;
            u32 pi;
            if (R_FAILED(svcQueryMemory(&mi, &pi, at))) break;
            const u64 next = mi.addr + mi.size;
            if (next <= at) break;
            if ((mi.perm & Perm_Rw) == Perm_Rw && mi.type != MemType_Unmapped)
                for (u64 off = 0; off < 0x400 && off + 8 <= mi.size; off += 16)
                    if (memcmp((const void*)(mi.addr + off), magic, 8) == 0) return true;
            at = next;
        }
    }
    return false;
}

/// A module other than the SDK links nn::nfp: the game reads amiibo
static bool gameUsesNfp(u64 self) {
    static const char* const kNames[] = {"_ZN2nn3nfp10InitializeEv",
                                         "_ZN2nn3nfp37InitializeWithExtendedApplicationAreaEv"};
    for (unsigned k = 0; k < sizeof(kNames) / sizeof(kNames[0]); k++) {
        int def = -1;
        if (!findDefinition(kNames[k], self, NULL, &def)) continue;
        for (int i = 0; i < s_nmods; i++) {
            const Module* m = &s_mods[i];
            if (i == def || (m->base <= self && self < m->end)) continue;
            const Rela* tables[2] = {m->rela, m->jmprel};
            const u64 sizes[2] = {m->relasz, m->jmprelsz};
            for (int t = 0; t < 2; t++) {
                if (!tables[t]) continue;
                for (u64 r = 0; r < sizes[t] / sizeof(Rela); r++) {
                    const u32 symIdx = (u32)(tables[t][r].r_info >> 32);
                    const char* n = symIdx ? symName(m, symIdx) : NULL;
                    if (n && strcmp(n, kNames[k]) == 0) return true;
                }
            }
        }
    }
    return false;
}

// Mario Tennis Fever's modules name no nn::nfp function: the game's own code is not in them as
// rtld loads it, so there is no import slot to redirect. In such a game the SDK's functions
// themselves lead here. Each begins "pacibsp; sub sp, sp, #n" and gets "bti jc; b <hook>" instead;
// the two instructions move to a stub in this module that goes on behind them. Only the SDK and
// this module are written (kaiHEN's WriteCode, which checks every range before it writes one).
#define SYM_LOAD "_ZN2nn2ro10LoadModuleEPNS0_6ModuleEPKvPvmi"
#define SYM_LOAD_FLAG "_ZN2nn2ro10LoadModuleEPNS0_6ModuleEPKvPvmib"
#define HOOKS (sizeof(kHooks) / sizeof(kHooks[0]))
#define INSN_BTI_C 0xd503245fu
#define INSN_BTI_JC 0xd50324dfu
#define INSN_PACIBSP 0xd503237fu

// HOOKS stubs of 4 instructions; brk until they are written
__asm__(".section .text.nx2stubs,\"ax\",%progbits\n.balign 16\n.hidden nx2_stubs\nnx2_stubs:\n"
        ".rept 128\nbrk #0\n.endr\n.hidden nx2_stubs_end\nnx2_stubs_end:\n.previous\n");
extern const u32 nx2_stubs[] __asm__("nx2_stubs");
_Static_assert(HOOKS * 4 <= 128, "room for the stubs");

/// b from at to target; 0 when it is out of reach
static u32 branch(u64 at, u64 target) {
    const s64 d = (s64)(target - at);
    if (d < -0x8000000ll || d >= 0x8000000ll || (d & 3)) return 0;
    return 0x14000000u | ((u32)(d >> 2) & 0x03ffffffu);
}

/// An ldr:ro session of this module's own, bound to the game
static bool openRo(Service* ro) {
    if (!nnSmInitialize || !nnSmFinalize || !nnSmGetServiceHandle) return false;
    if (R_FAILED(nnSmInitialize())) return false;
    static const char Name[] = "ldr:ro";
    Handle session = INVALID_HANDLE;
    const Result rc = nnSmGetServiceHandle(&session, Name, sizeof(Name) - 1);
    nnSmFinalize();
    if (R_FAILED(rc)) return false;
    serviceCreate(ro, session);
    const u64 pid_placeholder = 0;
    if (R_SUCCEEDED(serviceDispatchIn(ro, KaihenRoCommand_AttachProcess, pid_placeholder,
            .in_send_pid = true, .in_num_handles = 1, .in_handles = {CUR_PROCESS_HANDLE})))
        return true;
    serviceClose(ro);
    return false;
}

/// Leads the SDK's nn::nfp functions to the hooks. All or none; returns how many.
static u32 hookSdk(Service* ro) {
    static KaihenCodeWrite ranges[HOOKS * 2];
    static u32 payload[HOOKS * 8];
    static u64 stubOf[HOOKS];
    u32 n = 0, words = 0, hooked = 0;
    for (unsigned k = 0; k < HOOKS; k++) {   // the stubs first: they must be there when an entry changes
        const int idx = kHooks[k].idx;
        const u64 real = (u64)s_real[idx];
        stubOf[k] = 0;
        if (!real || idx == F_Mount2) continue;   // Mount2 only sets a parameter and jumps to Mount3
        const u32* const code = (const u32*)real;
        const u64 stub = (u64)&nx2_stubs[k * 4];
        const u32 back = branch(stub + 12, real + 8);
        if (code[0] != INSN_PACIBSP || (code[1] & 0xffc003ffu) != 0xd10003ffu || !back ||
            !branch(real + 4, (u64)kHooks[k].hook))
            return 0;
        stubOf[k] = stub;
        ranges[n++] = (KaihenCodeWrite){stub, 16, 0};
        payload[words++] = INSN_BTI_C;
        payload[words++] = code[0];
        payload[words++] = code[1];
        payload[words++] = back;
    }
    for (unsigned k = 0; k < HOOKS; k++) {
        if (!stubOf[k]) continue;
        const u64 real = (u64)s_real[kHooks[k].idx];
        ranges[n++] = (KaihenCodeWrite){real, 8, KaihenCodeWriteFlag_CheckExpected};
        payload[words++] = ((const u32*)real)[0];
        payload[words++] = ((const u32*)real)[1];
        payload[words++] = INSN_BTI_JC;
        payload[words++] = branch(real + 4, (u64)kHooks[k].hook);
        hooked++;
    }
    const struct { u64 pid_placeholder, count; } in = {0, n};
    u64 written = 0;
    const Result rc = serviceDispatchInOut(ro, KaihenRoCommand_WriteCode, in, written,
        .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In, SfBufferAttr_HipcMapAlias | SfBufferAttr_In},
        .buffers = {{ranges, n * sizeof(ranges[0])}, {payload, words * sizeof(u32)}},
        .in_send_pid = true);
    g_block.cand[11].base = rc;
    if (R_FAILED(rc)) return 0;
    for (unsigned k = 0; k < HOOKS; k++)
        if (stubOf[k]) s_real[kHooks[k].idx] = (Fn)stubOf[k];
    return hooked;
}

/// The game loads more code later (it links nn::ro::LoadModule)
static bool loadsCode(u64 self) {
    return countImports(SYM_LOAD, self) || countImports(SYM_LOAD_FLAG, self);
}

static void sdkStart(u64 self) {
    hook();   // finds the SDK's functions; there is no slot to patch
    if (g_block.fail_step != 3) return;   // the SDK lacks something: the overlay says so
    Service ro;
    g_block.fail_step = NX2AMIIBO_FAIL_SDK_PATCH;
    g_block.cand[11].base = ~0ull;
    if (!openRo(&ro)) return;
    const u32 n = hookSdk(&ro);
    if (n) {
        g_block.hooked_slots = n;
        g_block.fail_step = 0;
        setStatus(NX2AMIIBO_HOOKED, true);
    }
    // kaiHEN's attach module gives RO the process already, unless attach is off for the game:
    // then this session stays open, for the overlay
    if (otherModuleHas("HKFPS001", self)) serviceClose(&ro);
}

/// Returns false when nothing is left for hook() to do in the game.
static bool globalStart(void) {
    const u64 self = (u64)&globalStart;
    findModules();
    if (otherModuleHas(NX2AMIIBO_MAGIC, self)) {
        // the per-game module is there: the overlay must find that one, not this
        for (int i = 0; i < 8; i++) g_block.magic[i] = 0;
        return false;
    }
    if (!gameUsesNfp(self)) {
        if (loadsCode(self)) {
            sdkStart(self);
            return false;
        }
        g_block.fail_step = NX2AMIIBO_FAIL_NO_NFP_USE;
        return false;
    }
    g_block.cand_used = 0;   // hook() walks again and notes them itself
    // kaiHEN's attach module gives RO the process already, unless attach is off for the game
    if (!otherModuleHas("HKFPS001", self)) attach();
    return true;
}
#endif

/// rtld runs this (DT_INIT) after it relocated the game's modules, before the game's main.
HIDDEN void nx2amiiboInit(void) {
#ifdef NX2AMIIBO_GLOBAL
    if (!globalStart()) return;
#endif
#ifdef NX2AMIIBO_ATTACH
    attach();
#endif
#ifdef NX2AMIIBO_FPS
    nx2amiiboGameStats();   // (gamestats.c: core load + frame rate, like kaiHEN's subsdk_fps)
#endif
    hook();
}
