// NX2 Amiibo's kaiHEN plugin (sdmc:/kaihen/plugins/nx2-amiibo/nx2-amiibo.nso), for the global
// module: it asks HEN to add /config/nx2-amiibo/module/core.nso to every 64-bit game that starts,
// and holds the session that keeps this so. Games in that folder's exceptions.txt ("X<title id>")
// are left out by kaiHEN. When the plugin ends, HEN takes the module back; a running game keeps it.
// Needs kaiHEN 1.0.0 (HenHomebrewCommand_AddGameModules). An older one refuses: the plugin ends.
#include <string.h>
#include <switch.h>
#include <kaihen.h>
#include <kaihen/plugin.h>

u32 __nx_applet_type = AppletType_None;
void __appInit(void) {}
void __appExit(void) {}

// a little for newlib and the thread's stack: no heap from the kernel (2 MiB at least)
void __libnx_initheap(void) {
    static __attribute__((aligned(0x1000))) char s_heap[0x10000];
    extern char* fake_heap_start;
    extern char* fake_heap_end;
    fake_heap_start = s_heap;
    fake_heap_end = s_heap + sizeof(s_heap);
}

static Result handleCommand(u32 command, const void* in, size_t inSize, void* out, size_t* outSize, void* context) {
    (void)command; (void)in; (void)inSize; (void)out; (void)outSize; (void)context;
    return KAIHEN_RESULT_UNKNOWN_COMMAND;
}

/// HEN's homebrew session, through RO. RO's own session is not needed after it.
static Result openHen(Service* out) {
    Service ro;
    Result rc = smGetService(&ro, "ldr:ro");
    if (R_FAILED(rc)) return rc;
    rc = kaihenAttachProcess(&ro);
    if (R_SUCCEEDED(rc)) rc = kaihenOpenHomebrewSession(&ro, out);
    serviceClose(&ro);
    return rc;
}

static int pluginMain(void* context) {
    (void)context;
    Handle ready = INVALID_HANDLE, control = INVALID_HANDLE, exitEvent = INVALID_HANDLE;
    Result rc = pluginRuntimeInitializeWithService(&ready, &control);
    if (R_FAILED(rc)) return rc;

    static PluginService s_service;
    rc = pluginServiceStart(&s_service, control, handleCommand, NULL);
    if (R_FAILED(rc)) {
        pluginRuntimeExit();
        return rc;
    }
    rc = pluginServiceAcceptExit(&s_service, &exitEvent);
    svcSignalEvent(ready);

    Service hen = {0};
    if (R_SUCCEEDED(rc)) rc = openHen(&hen);
    if (R_SUCCEEDED(rc)) {
        const HenGameModuleFolder folder = {"/config/nx2-amiibo/module"};
        rc = henAddGameModules(&hen, &folder);
    }
    if (R_SUCCEEDED(rc)) svcWaitSynchronizationSingle(exitEvent, UINT64_MAX);

    serviceClose(&hen);
    pluginServiceStop(&s_service);
    pluginRuntimeExit();
    return rc;
}

/// A plugin's main thread has an 8 KiB stack.
int main(void) { return pluginRunWithStack(pluginMain, NULL, 0x4000); }
