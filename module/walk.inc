typedef struct { u32 st_name; u8 st_info, st_other; u16 st_shndx; u64 st_value, st_size; } Sym;
typedef struct { u64 r_offset, r_info; s64 r_addend; } Rela;
typedef struct { s64 d_tag; u64 d_val; } Dyn;

#define DT_NULL 0
#define DT_PLTRELSZ 2
#define DT_HASH 4
#define DT_STRTAB 5
#define DT_SYMTAB 6
#define DT_RELA 7
#define DT_RELASZ 8
#define DT_STRSZ 10
#define DT_JMPREL 23
#define DT_GNU_HASH 0x6ffffef5
#define R_AARCH64_ABS64 257
#define R_AARCH64_GLOB_DAT 1025
#define R_AARCH64_JUMP_SLOT 1026

typedef struct {
    u64 base, end;          // the module's mapped range
    const Sym* sym;
    u32 nsym;
    const char* str;
    u64 strsz;
    const Rela* rela;
    u64 relasz;
    const Rela* jmprel;
    u64 jmprelsz;
} Module;

#define MAX_MODULES 16
static Module s_mods[MAX_MODULES];
static int s_nmods;

/// [addr, addr + size) lies in readable memory (one or more mappings in a row: a large
/// module's rodata can be mapped in several blocks)
static bool readable(u64 addr, u64 size) {
    const u64 end = addr + size;
    if (end < addr) return false;
    u64 at = addr;
    for (int guard = 0; guard < 64; guard++) {
        MemoryInfo mi;
        u32 pi;
        if (R_FAILED(svcQueryMemory(&mi, &pi, at))) return false;
        if (!(mi.perm & Perm_R) || mi.type == MemType_Unmapped) return false;
        const u64 next = mi.addr + mi.size;
        if (next >= end) return true;
        if (next <= at) return false;
        at = next;
    }
    return false;
}

static bool writable(u64 addr, u64 size) {
    MemoryInfo mi;
    u32 pi;
    if (R_FAILED(svcQueryMemory(&mi, &pi, addr))) return false;
    if ((mi.perm & Perm_Rw) != Perm_Rw) return false;
    return addr + size <= mi.addr + mi.size;
}

static u64 ptrOf(const Module* m, u64 v) {
    return v >= m->base ? v : m->base + v;   // offsets as linked, or already absolute
}

static u32 gnuHashCount(const Module* m, u64 gh) {
    if (!readable(gh, 16)) return 0;
    const u32* h = (const u32*)gh;
    const u32 nbuckets = h[0], symoffset = h[1], bloom = h[2];
    const u64* bl = (const u64*)(h + 4);
    const u32* buckets = (const u32*)(bl + bloom);
    const u32* chain = buckets + nbuckets;
    if (!readable((u64)buckets, (u64)nbuckets * 4)) return 0;
    u32 last = 0;
    for (u32 i = 0; i < nbuckets; i++)
        if (buckets[i] > last) last = buckets[i];
    if (last < symoffset) return symoffset;
    while (readable((u64)&chain[last - symoffset], 4) && !(chain[last - symoffset] & 1)) last++;
    (void)m;
    return last + 1;
}

static int s_parseFail;
/// MOD0 of a module whose text starts at base. Its text can be execute-only (OoT's main):
/// then MOD0 is looked for at the start of the module's first readable region after it.
static u64 findMod0(u64 base, u64 firstRo) {
    if (readable(base, 8)) {
        const u32 off = *(const u32*)(base + 4);
        const u64 mod0 = base + off;
        if (off && readable(mod0, 8) && memcmp((const void*)mod0, "MOD0", 4) == 0) return mod0;
    }
    if (firstRo && readable(firstRo, 0x400))
        for (u64 a = firstRo; a < firstRo + 0x400; a += 4)
            if (memcmp((const void*)a, "MOD0", 4) == 0) return a;
    return 0;
}

static bool parseModule(u64 base, u64 end, u64 firstRo, Module* m) {
    s_parseFail = 0;
    memset(m, 0, sizeof(*m));
    m->base = base;
    m->end = end;
    const u64 mod0 = findMod0(base, firstRo);
    if (!mod0) { s_parseFail = 1; return false; }
    const s32 dynOff = *(const s32*)(mod0 + 4);
    const Dyn* dyn = (const Dyn*)(mod0 + dynOff);
    u64 hash = 0, gnuhash = 0;
    for (int i = 0; i < 128; i++) {
        if (!readable((u64)&dyn[i], sizeof(Dyn))) { s_parseFail = 2; return false; }
        const Dyn d = dyn[i];
        if (d.d_tag == DT_NULL) break;
        switch (d.d_tag) {
            case DT_SYMTAB: m->sym = (const Sym*)ptrOf(m, d.d_val); break;
            case DT_STRTAB: m->str = (const char*)ptrOf(m, d.d_val); break;
            case DT_STRSZ: m->strsz = d.d_val; break;
            case DT_RELA: m->rela = (const Rela*)ptrOf(m, d.d_val); break;
            case DT_RELASZ: m->relasz = d.d_val; break;
            case DT_JMPREL: m->jmprel = (const Rela*)ptrOf(m, d.d_val); break;
            case DT_PLTRELSZ: m->jmprelsz = d.d_val; break;
            case DT_HASH: hash = ptrOf(m, d.d_val); break;
            case DT_GNU_HASH: gnuhash = ptrOf(m, d.d_val); break;
            default: break;
        }
    }
    if (!m->sym || !m->str || !m->strsz) { s_parseFail = 3; return false; }
    if (!readable((u64)m->str, m->strsz)) { s_parseFail = 4; return false; }
    if (hash && readable(hash, 8)) m->nsym = ((const u32*)hash)[1];
    else if (gnuhash) m->nsym = gnuHashCount(m, gnuhash);
    if (m->nsym && !readable((u64)m->sym, (u64)m->nsym * sizeof(Sym))) m->nsym = 0;
    if (m->rela && !readable((u64)m->rela, m->relasz)) m->rela = NULL;
    if (m->jmprel && !readable((u64)m->jmprel, m->jmprelsz)) m->jmprel = NULL;
    return true;
}

static const char* symName(const Module* m, u32 idx) {
    if (idx >= m->nsym) return NULL;
    const u32 off = m->sym[idx].st_name;
    return off < m->strsz ? m->str + off : NULL;
}

/// The modules mapped in this process: each starts a CodeStatic read-execute region.
static void findModules(void) {
    // the heap, alias and stack regions hold no module: each is passed in one step
    u64 skip[3][2] = {{0, 0}, {0, 0}, {0, 0}};
    static const u32 kinds[3][2] = {{InfoType_HeapRegionAddress, InfoType_HeapRegionSize},
                                    {InfoType_AliasRegionAddress, InfoType_AliasRegionSize},
                                    {InfoType_StackRegionAddress, InfoType_StackRegionSize}};
    for (int i = 0; i < 3; i++) {
        u64 a = 0, sz = 0;
        if (R_SUCCEEDED(svcGetInfo(&a, kinds[i][0], CUR_PROCESS_HANDLE, 0)) &&
            R_SUCCEEDED(svcGetInfo(&sz, kinds[i][1], CUR_PROCESS_HANDLE, 0))) {
            skip[i][0] = a;
            skip[i][1] = a + sz;
            g_block.skip[i][0] = a;
            g_block.skip[i][1] = a + sz;
        }
    }
    u64 addr = 0;
    s_nmods = 0;
    for (int guard = 0; guard < 4096 && s_nmods < MAX_MODULES; guard++) {
        for (int i = 0; i < 3; i++)
            if (skip[i][1] > skip[i][0] && addr >= skip[i][0] && addr < skip[i][1]) addr = skip[i][1];
        if (addr == 0 && guard) break;
        MemoryInfo mi;
        u32 pi;
        if (R_FAILED(svcQueryMemory(&mi, &pi, addr))) break;
        // A module's text: read-execute, whatever state the kernel calls it (the
        // Switch 2's may differ from Switch 1's CodeStatic). parseModule checks MOD0.
        if ((mi.perm & Perm_X) && mi.type != MemType_Unmapped) {
            // the module's whole range: its text (one or more executable blocks, readable or
            // execute-only), then rodata and data, up to the next gap or the next text
            u64 end = mi.addr + mi.size, firstRo = 0;
            for (int j = 0; j < 64; j++) {
                MemoryInfo n;
                if (R_FAILED(svcQueryMemory(&n, &pi, end))) break;
                if (n.type == MemType_Unmapped || (n.perm & 7) == Perm_None) break;
                if (n.perm & Perm_X) {
                    if (firstRo) break;   // the next module's text
                } else if (!firstRo) {
                    firstRo = n.addr;
                }
                if (n.size > 0x40000000) break;
                end = n.addr + n.size;
            }
            const bool ok = parseModule(mi.addr, end, firstRo, &s_mods[s_nmods]);
            const u32 c = g_block.cand_used;
            if (c < sizeof(g_block.cand) / sizeof(g_block.cand[0])) {
                g_block.cand[c].base = mi.addr;
                g_block.cand[c].size_kb = (u32)((end - mi.addr) >> 10);
                g_block.cand[c].result = ok ? 0 : (u8)s_parseFail;
                g_block.cand[c].nsym = ok ? (u16)(s_mods[s_nmods].nsym > 0xffff ? 0xffff : s_mods[s_nmods].nsym) : 0;
                g_block.cand[c].tables = ok ? (u8)((s_mods[s_nmods].rela ? 1 : 0) | (s_mods[s_nmods].jmprel ? 2 : 0)) : 0;
                g_block.cand_used = c + 1;
            }
            if (ok) s_nmods++;
            addr = end;
        } else {
            const u64 next = mi.addr + mi.size;
            if (next <= addr) break;
            addr = next;
        }
    }
    g_block.modules = (u32)s_nmods;
}

static int moduleOf(u64 addr) {
    for (int i = 0; i < s_nmods; i++)
        if (s_mods[i].base <= addr && addr < s_mods[i].end) return i;
    return -1;
}

/// The address a module (not @p self) defines @p name at, or 0; counts the definitions
static u64 findDefinition(const char* name, u64 self, u32* count, int* module) {
    u64 first = 0;
    if (count) *count = 0;
    for (int i = 0; i < s_nmods; i++) {
        const Module* m = &s_mods[i];
        if (m->base <= self && self < m->end) continue;
        for (u32 s = 1; s < m->nsym; s++) {
            const Sym* sym = &m->sym[s];
            if (sym->st_shndx == 0 || sym->st_value == 0) continue;
            const char* n = symName(m, s);
            if (n && strcmp(n, name) == 0) {
                if (count) (*count)++;
                if (!first) {
                    first = m->base + sym->st_value;
                    if (module) *module = i;
                }
                break;
            }
        }
    }
    return first;
}


#define SLOT_IS_DEF 1
#define SLOT_WRITABLE 2
#define SLOT_IN_DEF_MOD 4
#define SLOT_LAZY 8
#define SLOT_PATCHED 16
/// Looks at every import slot of @p name in modules other than this one and notes it.
/// With @p to, points the GLOB_DAT / JUMP_SLOT slots outside the defining module whose
/// value is @p real at @p to. Returns the slots changed.
static u32 patchImports(const char* name, u64 real, u64 to, u64 self, u8 kind) {
    const int defMod = moduleOf(real);
    u32 count = 0;
    for (int i = 0; i < s_nmods; i++) {
        const Module* m = &s_mods[i];
        if (m->base <= self && self < m->end) continue;
        const Rela* tables[2] = {m->rela, m->jmprel};
        const u64 sizes[2] = {m->relasz, m->jmprelsz};
        for (int t = 0; t < 2; t++) {
            if (!tables[t]) continue;
            const u64 n = sizes[t] / sizeof(Rela);
            for (u64 r = 0; r < n; r++) {
                const u32 type = (u32)tables[t][r].r_info;
                const u32 symIdx = (u32)(tables[t][r].r_info >> 32);
                if (type != R_AARCH64_GLOB_DAT && type != R_AARCH64_JUMP_SLOT && type != R_AARCH64_ABS64)
                    continue;
                if (symIdx == 0) continue;
                const char* n2 = symName(m, symIdx);
                if (!n2 || strcmp(n2, name) != 0) continue;
                const u64 slot = m->base + tables[t][r].r_offset;
                if (!readable(slot, 8)) continue;
                const u64 value = *(volatile u64*)slot;
                u8 flags = kind;
                if (value == real) flags |= SLOT_IS_DEF;
                if (writable(slot, 8)) flags |= SLOT_WRITABLE;
                if (i == defMod) flags |= SLOT_IN_DEF_MOD;
                if (moduleOf(value) == i) flags |= SLOT_LAZY;
                const bool ok = to && type != R_AARCH64_ABS64 && i != defMod &&
                                (flags & (SLOT_IS_DEF | SLOT_LAZY)) && (flags & SLOT_WRITABLE);
                if (ok) {
                    *(volatile u64*)slot = to;
                    flags |= SLOT_PATCHED;
                    count++;
                }
                (void)flags;
            }
        }
    }
    return count;
}

