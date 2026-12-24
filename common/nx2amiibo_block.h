// The block the in-game amiibo module keeps first in its read-write data. The overlay
// finds it through kaiHEN's ro:dmnt (magic at the start of the region), reads the
// status and writes the amiibo to place. Shared by both; plain C.
#pragma once
#include <stdint.h>

#define NX2AMIIBO_MAGIC "NX2AMB01"
#define NX2AMIIBO_VERSION 1

// status bits (module)
#define NX2AMIIBO_HOOKED        (1u << 0)   // at least one nn::nfp import redirected
#define NX2AMIIBO_THREAD        (1u << 1)   // the event thread runs
#define NX2AMIIBO_INITIALIZED   (1u << 2)   // the game called nn::nfp::Initialize
#define NX2AMIIBO_DETECTING     (1u << 3)   // the game searches for a tag
#define NX2AMIIBO_TAG_ON        (1u << 4)   // the virtual amiibo lies on the reader
#define NX2AMIIBO_MOUNTED       (1u << 5)   // the game has it mounted
#define NX2AMIIBO_FAKE_DEVICE   (1u << 6)   // no real NFC reader: a virtual one is listed
#define NX2AMIIBO_IS_GLOBAL     (1u << 7)   // the global module, not one in the game's own folder

// fail_step of the global module in a game that does not link nn::nfp: it stays idle
#define NX2AMIIBO_FAIL_NO_NFP_USE 4
// (global module) no module names nn::nfp, but the game loads more code: the SDK's functions
// themselves were to be redirected, and that failed: cand[11].base holds kaiHEN's result (all ones: not asked)
#define NX2AMIIBO_FAIL_SDK_PATCH 5

// call counters (module), index into calls[]
enum {
    NX2C_Initialize, NX2C_Finalize, NX2C_ListDevices, NX2C_StartDetection, NX2C_StopDetection,
    NX2C_GetDeviceState, NX2C_Mount, NX2C_Unmount, NX2C_GetModelInfo, NX2C_GetTagInfo,
    NX2C_GetCommonInfo, NX2C_AttachActivate, NX2C_AttachDeactivate, NX2C_GetNpadId,
    NX2C_Activated, NX2C_Deactivated, NX2C_GetRegisterInfo, NX2C_OpenArea, NX2C_GetArea,
    NX2C_SetArea, NX2C_Flush, NX2C_CreateArea, NX2C_Count
};

typedef struct Nx2AmiiboBlock {
    char magic[8] __attribute__((nonstring));   // NX2AMIIBO_MAGIC, no NUL
    uint32_t version;
    uint32_t status;          // NX2AMIIBO_* (module)
    uint32_t hooked_slots;    // import slots redirected (module)
    uint32_t modules;         // modules seen (module)
    uint32_t calls[NX2C_Count];
    uint32_t game_state;      // the last DeviceState the module reported
    uint32_t served;          // amiibo the game read (GetModelInfo answered)
    // written by the overlay: fill the fields, then bump place_seq (or remove_seq)
    uint32_t place_seq;       // != the module's taken_seq: a new amiibo to place
    uint32_t remove_seq;      // != the module's removed_seq: take it off the reader
    uint32_t keep;            // 1: stays on the reader after the game read it
    uint32_t taken_seq;       // (module) the place_seq it took
    uint32_t removed_seq;     // (module) the remove_seq it handled
    uint8_t model[0x40];      // nn::nfp::ModelInfo as the game gets it
    uint8_t uid[10];
    uint8_t uid_len;
    uint8_t _pad;
    uint16_t write_counter;
    uint16_t year;
    uint8_t month, day;
    uint8_t version_byte;
    uint8_t _pad2;
    char name[48];            // shown by the overlay only
    // diagnostics (module)
    uint32_t defs_found;      // bit per hook: the SDK defines it
    uint32_t imports_seen;    // bit per hook: some module imports it
    uint32_t os_found;        // bit 0..5: nn::os functions bound
    uint32_t fail_step;       // 0 ok, 1 nfp missing, 2 nn::os missing, 3 nothing patched, 4 the game reads no amiibo (global module)
    // owner (overlay): only for a figure with a Mii (registered); else "not registered"
    uint8_t has_mii;
    uint8_t font_region;
    uint16_t reg_year;
    uint8_t reg_month, reg_day;
    uint8_t _pad3[2];
    uint8_t mii[0x58];        // nn::mii::CharInfo
    char nickname[44];        // UTF-8, at most 40 bytes used
    // the game's save data on the figure (application area)
    uint32_t area_exists;     // overlay on place; module on create
    uint32_t area_access_id;
    uint32_t area_dirty_seq;  // (module) bumped when the game wrote it (Flush / Create / Recreate)
    uint32_t area_saved_seq;  // (overlay) the dirty_seq it saved to the SD card
    uint64_t area_program_id; // (overlay) the game that wrote it
    uint8_t area[0xD8];
    // module walk diagnostics: every read-execute region that could start a module
    uint64_t skip[3][2];      // heap, alias, stack: start, end (not walked)
    uint32_t cand_used;
    struct {
        uint64_t base;
        uint32_t size_kb;     // the range taken for it
        uint16_t nsym;
        uint8_t result;       // 0 parsed, 1 no MOD0, 2 dynamic unreadable, 3 no symtab/strtab, 4 strtab unreadable, 5 too many
        uint8_t tables;       // bit 0 rela, bit 1 jmprel
    } cand[12];
    // 1.1.0 (appended, older overlays/modules ignore it): newer figures. Format 3 = the larger
    // figures of Kirby Air Riders (model id ending in 03); they carry an extended save area.
    uint8_t format;           // (overlay) 2 or 3; 0 from an old overlay = 2
    uint8_t ext_exists;       // overlay on place (extended.bin found); module on SetExtended
    uint8_t _pad5[2];
    uint32_t ext_calls;       // (module) extended-area calls the game made
    uint8_t extended[0x60];   // the extended area (0x60 bytes on a format 3 figure)
} Nx2AmiiboBlock;
