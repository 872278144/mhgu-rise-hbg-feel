/* Load the actual release DLL in a throwaway process. This executable provides
 * only simulated engine exports and synthetic guest data. No game required. */
#include <assert.h>
#include "engine_module_api.h"
#include "version.h"
#include "sym_resolve.c" /* fixture definitions, not linked into the tested DLL */

#define API __declspec(dllexport)
#define WRITE32(a) (*(volatile uint32_t *)G_PTR(a))
typedef void (*Callback)(void *);
static const char *scenario;
static bool is(const char *name) { return !strcmp(scenario, name); }
static volatile LONG registered, installed, rolled_back, rejected, strict, table, inactive;
static volatile LONG active, move_active, ammo_active, scanned, status_calls;
static SRWLOCK slots_lock = SRWLOCK_INIT;
static struct { uint32_t pc; LONG kind; } slots[128];
static LONG kinds[128];

API volatile uint64_t g_present_count = 1;
API int input_view_weapon(void) { return 4; }
API const char *input_view_context(void) { return "TOWN"; }
API void *dispatch_lookup(uint32_t pc) { return pc ? (void *)G_PTR(pc) : NULL; }
API void fnhook_call_next(void *c, uint32_t pc) { (void)c; (void)pc; }
API void guest_call(void *c, uint32_t pc) { (void)c; (void)pc; }
API void input_get(uint64_t *buttons, int32_t *axes) {
    if (buttons) *buttons = 0;
    if (axes) memset(axes, 0, 4 * sizeof *axes);
}
API void mousecam_status(void) { InterlockedIncrement(&status_calls); }
API uint32_t hle_register(const char *name, Callback cb) {
    LONG id = InterlockedIncrement(&registered);
    assert(id < 128 && cb && name);
    kinds[id] = strstr(name, "strafe_") || strstr(name, "roll_dir") ? 1 :
                strstr(name, "ammo_bar") || strstr(name, "ammo_sync") ||
                strstr(name, "ammo_add") || strstr(name, "player_init") ? 2 : 3;
    return (uint32_t)id;
}
API bool fnhook_set_outer(uint32_t pc, uint32_t id) {
    assert(pc && id < 128);
    if (id && is("rollback") && pc == g_riseaim_syms.root_motion) return false;
    AcquireSRWLockExclusive(&slots_lock);
    int slot = -1;
    for (int i = 0; i < 128; ++i) {
        if (slots[i].pc == pc) { assert(!id); slot = i; break; }
        if (id && !slots[i].pc && slot < 0) slot = i;
    }
    assert(slot >= 0);
    LONG kind = id ? kinds[id] : slots[slot].kind;
    LONG delta = id ? 1 : -1;
    slots[slot].pc = id ? pc : 0;
    slots[slot].kind = kind;
    InterlockedExchangeAdd(&active, delta);
    if (kind == 1) InterlockedExchangeAdd(&move_active, delta);
    if (kind == 2) InterlockedExchangeAdd(&ammo_active, delta);
    ReleaseSRWLockExclusive(&slots_lock);
    return true;
}

API const char *act_name(int id) {
    static const char *const names[] = {
        "Dodge", "Dash", "AttackX", "AttackA", "ItemUse", "ChordXA",
        "MenuConfirm", "MenuCancel", "MenuUp", "MenuDown", "MenuLeft", "MenuRight",
        "MenuTabL", "MenuTabR", "MenuX", "MenuY", "MenuPageL", "MenuPageR",
        "Interact", "FieldL", "FieldZL", "FieldZR", "CrossUp", "CrossDown",
        "CrossLeft", "CrossRight", "FieldL3", "FieldR3", "Pause", "Map",
        "WeaponR", "Crouch", "ItemBarRight", "ItemBarLeft",
        "MenuPlus", "MenuMinus", "MenuL3", "MenuR3",
        "TownInteract", "TownCancel", "TownX", "TownY", "TownL", "TownRun",
        "TownZL", "TownZR", "TownUp", "TownDown", "TownLeft", "TownRight",
        "TownL3", "TownR3", "TownPlus", "TownMinus", "HunterArt1", "HunterArt2",
        "HunterArt3", "OpenTalk", "Sheathe", "ChordRXA",
        "CameraLeft", "CameraRight", "CameraUp", "CameraDown"
    };
    if (is("reordered") && id == 30) return "SomethingElse";
    if (is("overflow") && id == 64) return "Extra";
    return id >= 0 && id < 64 ? names[id] : "";
}
API const char *act_weapon_name(int id) {
    if (id == 4) return is("wrong-class") ? "LBG" : "HBG";
    if (id == 14) return "Prowler";
    return id >= 0 && id < 15 ? "Other" : "";
}

static void host_log(const char *fmt, ...) {
    char line[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof line, fmt, args);
    va_end(args);
    if (getenv("MOCK_VERBOSE")) fprintf(stderr, "%s\n", line);
    if (strstr(line, "[riseaim/strafe] installed aim_strafe=1")) InterlockedIncrement(&installed);
    if (strstr(line, "rolling back")) InterlockedIncrement(&rolled_back);
    if (strstr(line, "hooks inactive")) InterlockedIncrement(&inactive);
    if (strstr(line, "signature-resolved ok=")) InterlockedIncrement(&scanned);
    if (strstr(line, "signature-resolved ok=0")) InterlockedIncrement(&rejected);
    if (strstr(line, "signature-resolved ok=1 (sig=24/24)")) InterlockedIncrement(&strict);
    if (strstr(line, "signature-resolved ok=1 sig=23/24 table=1/24")) InterlockedIncrement(&table);
}
static void fill_image(void) {
    WRITE32(GUEST_TEXT_BASE + 4) = 1;
    WRITE32(GUEST_TEXT_BASE + 8) = 0x30444f4d;
    WRITE32(GUEST_TEXT_BASE + 0x53a6f8) = 1;
    WRITE32(0x01a38bb4) = g_riseaim_syms.game_ctx;
    WRITE32(0x01a38d80) = g_riseaim_syms.players;
    for (int i = 0; i < SYM_G_COUNT; ++i) {
        const GuestSigSpec *s = &k_guest_sigs[i];
        uint32_t addr = s->table_addr_0211;
        if (s->kind == GSIG_FUNC_DIRECT) {
            if (i == SYM_G_ROOT_MOTION && (is("fallback") || is("missing") || is("override"))) continue;
            memcpy((void *)G_PTR(addr), s->words, s->nwords * 4u);
            if (i == SYM_G_ROOT_MOTION && is("duplicate"))
                memcpy((void *)G_PTR(GUEST_TEXT_BASE + 0x4000), s->words, s->nwords * 4u);
        } else {
            uint32_t site = GUEST_TEXT_BASE + 0x1000u + i * 256u;
            uint32_t slot = s->kind == GSIG_PCREL_SLOT ? addr : GUEST_DATA_BASE + 0x2000u + i * 4u;
            if (is("bad-slot") && s->kind == GSIG_PCREL_SLOT) slot = 4;
            memcpy((void *)G_PTR(site), s->words, s->nwords * 4u);
            WRITE32(site) |= 0x38u;
            WRITE32(site + 64) = slot - (site + s->pc_off + 8);
            if (s->kind != GSIG_PCREL_SLOT) WRITE32(slot) = addr;
        }
    }
    /* Publish relocation last, so the worker cannot scan a half-built image. */
    InterlockedExchange((volatile LONG *)G_PTR(0x01a38d88), (LONG)g_riseaim_syms.options);
}

int main(int argc, char **argv) {
    if (argc != 4) return 2; /* DLL, port version, test case */
    scenario = argv[3];
    SetEnvironmentVariableA("MHGU_RISEAIM_PORT_OVERRIDE", is("override") ? "0.22.2" : NULL);
    SetEnvironmentVariableA("MHGU_RISEAIM_PROBE_ONLY", is("probe") ? "1" : NULL);
    char dir[MAX_PATH];
    DWORD len = GetCurrentDirectoryA(sizeof dir, dir);
    assert(len && len < sizeof dir);
    HMODULE dll = LoadLibraryA(argv[1]);
    if (!dll) { fprintf(stderr, "LoadLibrary error %lu\n", GetLastError()); return 1; }
    const uint32_t *api = (void *)GetProcAddress(dll, MHGU_ENGINE_MODULE_API_NAME);
    MhguEngineModuleEntry entry = (void *)GetProcAddress(dll, MHGU_ENGINE_MODULE_ENTRY_NAME);
    assert(api && *api == MHGU_ENGINE_MODULE_API && entry);
    MhguHost host = {.api = 0, .module_dir = dir, .log = host_log, .port_version = argv[2]};
    MhguEngineModule mod = {0};
    assert(!entry(&host, &mod));
    host.api = *api;
    assert(!entry(NULL, &mod) && !entry(&host, NULL));
    if (is("reordered") || is("overflow") || is("wrong-class")) {
        assert(!entry(&host, &mod) && !registered && !mod.shutdown);
    } else {
        void *area = VirtualAlloc((void *)GUEST_BASE_U64, 0x01b00000u,
                                  MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        assert(area == (void *)GUEST_BASE_U64);
        if (!is("delayed")) fill_image();
        assert(entry(&host, &mod) && mod.shutdown && mod.name && strstr(mod.name, RISEAIM_VERSION));
        if (is("delayed")) {
            Sleep(80);
            assert(!registered && !scanned);
            fill_image();
        }
        if (is("probe")) {
            Sleep(120);
            assert(!registered && !scanned && status_calls >= 1);
        } else {
            for (unsigned i = 0; i < 500 && !inactive &&
                 !(ammo_active == 4 && (installed || is("strafe-off"))); ++i) Sleep(10);
            assert(scanned == 1);
            if (is("missing") || is("override") || is("duplicate") || is("bad-slot")) {
                assert(rejected == 1 && inactive && !installed && !registered);
            } else {
                assert(!rejected && ammo_active == 4);
                if (is("rollback")) assert(rolled_back && inactive && !move_active && !installed);
                else if (is("strafe-off")) assert(!move_active && !installed);
                else assert(installed == 1 && move_active >= 6 && active >= 15);
                if (is("fallback")) assert(table == 1);
                if (is("future")) assert(strict == 1);
            }
            assert(!status_calls);
        }
        mod.shutdown();
        assert(!active && !move_active && !ammo_active);
        assert(VirtualFree(area, 0, MEM_RELEASE));
    }
    assert(FreeLibrary(dll));
    printf("PASS %-16s %-12s install=%ld rollback=%ld reject=%ld remaining=%ld\n",
           argv[2], scenario, installed, rolled_back, rejected, active);
    return 0;
}
