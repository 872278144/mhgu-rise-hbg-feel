/* Inspect an official Windows EXE as data, without starting the port.
 * Input is independent ground truth from the release's COFF symbols.
 * No hooks installed, no calling code from the mapped image. */
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "sym_resolve.h"

static char actions[64][64], weapons[15][64];
static const char *action_name(int i) { return i >= 0 && i < 64 ? actions[i] : ""; }
static const char *weapon_name(int i) { return i >= 0 && i < 15 ? weapons[i] : ""; }
static int errs;
static void expect(const char *name, const void *actual, const void *expected) {
    if (!actual || actual != expected) {
        fprintf(stderr, "mismatch: %s\n", name);
        ++errs;
    }
}
static int read_rva(unsigned *result) { return scanf("%x", result) == 1; }

int wmain(int argc, wchar_t **argv) {
    if (argc != 2) return 2;
    HMODULE exe = LoadLibraryExW(argv[1], NULL, DONT_RESOLVE_DLL_REFERENCES);
    if (!exe) { fprintf(stderr, "cannot map host (%lu)\n", GetLastError()); return 2; }
    const unsigned char *base = (const unsigned char *)exe;
    const IMAGE_NT_HEADERS *nt = (const void *)(base + ((const IMAGE_DOS_HEADER *)base)->e_lfanew);
    const IMAGE_SECTION_HEADER *sections = IMAGE_FIRST_SECTION(nt);
    const unsigned char *text = NULL;
    size_t size = 0;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (!memcmp(sections[i].Name, ".text", 5)) {
            text = base + sections[i].VirtualAddress;
            size = sections[i].Misc.VirtualSize;
        }
    }
    if (!text || !size) return 2;
    static const char *const required[] = {
        "input_view_weapon", "input_view_context", "input_view_hunt_menu_open", "input_view_status",
        "dispatch_lookup", "hle_register", "fnhook_set_outer", "fnhook_call_next",
        "input_get", "g_present_count", "guest_call", "host_input_event",
        "itembar_scroll", "mousecam_active", "mousecam_status", "mousecam_init",
        "mousecam_add", "config_live_mouse_smoothing", "act_sample", "act_name",
        "act_weapon_name", "act_inject", "act_injected", "act_art_keys",
        "act_split", "forge_imgui_run", "forge_plugin_titles", "hle_lookup_impl",
    };
    for (unsigned i = 0; i < sizeof required / sizeof *required; ++i) {
        if (!GetProcAddress(exe, required[i])) {
            fprintf(stderr, "missing export: %s\n", required[i]);
            ++errs;
        }
    }
    static const char *const targets[] = {
        "act_sample", "host_input_event", "itembar_scroll", "forge_imgui_run", "forge_plugin_titles"
    };
    for (unsigned i = 0; i < sizeof targets / sizeof *targets; ++i) {
        unsigned char buf[96];
        size_t copied = 0, written = 0;
        const unsigned char *fn = (void *)GetProcAddress(exe, targets[i]);
        if (!fn || fn < text || fn + 64 > text + size ||
            !sym_build_x64_trampoline(fn, 14, buf, sizeof buf, &copied, &written) ||
            copied < 14 || copied > 32 || written > sizeof buf) {
            fprintf(stderr, "unsupported entry: %s\n", targets[i]);
            ++errs;
        }
    }

    if (!sym_bind_mousecam(exe, NULL)) { fprintf(stderr, "no mousecam binding\n"); return 1; }
    RiseAimMousecamBind b = g_riseaim_mousecam;
    const void *fields[] = {
        (const void *)b.raw_x, (const void *)b.raw_y, (const void *)b.cam_ptr,
        (const void *)b.stick_runs, (const void *)b.aimcam_runs, (const void *)b.trail_x,
        (const void *)b.take_turn, (const void *)b.aim_pitch_turn
    };
    char name[100];
    unsigned rva;
    for (unsigned i = 0; i < sizeof fields / sizeof *fields; ++i) {
        if (scanf("%99s", name) != 1 || !read_rva(&rva)) return 2;
        expect(name, fields[i], base + rva);
    }

    enum { N = 38 };
    const unsigned char *thunks[N];
    void *extracted[N] = {0};
    char names[N][100];
    unsigned expected[N];
    int end = -1, indirect = 0;
    for (int i = 0; i < N; ++i) {
        if (scanf("%99s", names[i]) != 1 || !read_rva(&rva) || !read_rva(&expected[i])) return 2;
        thunks[i] = rva ? base + rva : NULL;
        if (!strcmp(names[i], "igEnd")) end = i;
        if (!GetProcAddress(exe, names[i])) indirect++;
    }
    if (indirect) sym_extract_cimgui_from_thunks(text, size, thunks, N, end, extracted);
    for (int i = 0; i < N; ++i) {
        void *fn = (void *)GetProcAddress(exe, names[i]);
        expect(names[i], fn ? fn : extracted[i], base + expected[i]);
    }
    unsigned action_count;
    if (scanf("%u", &action_count) != 1 || action_count > 64) return 2;
    for (unsigned i = 0; i < action_count; ++i)
        if (scanf("%63s", actions[i]) != 1) return 2;
    for (unsigned i = 0; i < 15; ++i)
        if (scanf("%63s", weapons[i]) != 1) return 2;
    if (!sym_check_input_layout(action_name, weapon_name, NULL)) {
        fprintf(stderr, "input layout mismatch\n");
        ++errs;
    }
    FreeLibrary(exe);
    return errs ? 1 : 0;
}
