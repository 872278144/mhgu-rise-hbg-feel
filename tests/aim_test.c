/* Simulated local player + real movement handlers. Does not use game files. */
#include <windows.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>

static int queries, samples, messages;
static SIZE_T WINAPI counted_query(LPCVOID p, PMEMORY_BASIC_INFORMATION info, SIZE_T size) {
    queries++;
    return VirtualQuery(p, info, size);
}
#define VirtualQuery counted_query
#define AIM_STRAFE_TEST
#include "aim_strafe.c"
#undef VirtualQuery

enum { PLAYER = 0x09000000, CAMERA = 0x0a000000 };
static uint64_t frame = 1;
static int32_t move[4];
static unsigned observed_basis;
static int cls = 4;
volatile LONG riseaim_jump_enabled, riseaim_session_enabled;
void riseaim_jump_sample(uint32_t p, uint32_t cam) { abort(); }
void riseaim_session_sample(uint32_t p, uint32_t cam) { abort(); }
void riseaim_session_add_mouse_dx(uint64_t f, float dx) { abort(); }
void riseaim_session_note_snap(uint64_t f, uint8_t state) { abort(); }
int keymap_is_down(KeymapAction act) { return 0; }
static int get_weapon(void) { return cls; }
static const char *context(void) { return "FIELD"; }
static void fake_log(const char *fmt, ...) { messages++; }
static void sample(uint64_t *btn, int32_t *axes) {
    *btn = 0;
    memcpy(axes, move, sizeof move);
    samples++;
}
static void next(Cpu *c, uint32_t addr) {
    if (addr == ROOT_MOTION) observed_basis = U32(PLAYER + BODY_YAW);
    if (addr == ANIM_MOTION) {
        F32(PLAYER + 0xee0) = 0;
        F32(PLAYER + 0xee8) = 1;
        F32(PLAYER + 0x48) += 1;
    }
    if (addr == STICK_HEADING) U32(PLAYER + AIM_YAW) = 123;
}
static void allocate(uint32_t addr) {
    void *p = VirtualAlloc((void *)GUEST(addr), 65536, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    assert(p == (void *)GUEST(addr));
}
static void step(unsigned mode, int x, int y) {
    Cpu pl = {.r = {PLAYER, mode}}, cam = {.r = {CAMERA}};
    move[0] = x; move[1] = y;
    ++frame;
    aim_turn(&pl);
    root_motion(&pl);
    aim_camera(&cam);
}
int main(void) {
    allocate(PLAYER); allocate(CAMERA);
    static const MhguHost mhgu = {.api = 1, .log = fake_log};
    host = &mhgu;
    weapon = get_weapon; view_context = context; input_get = sample;
    next_hook = next; present = &frame; ready = 1;
    U8(PLAYER + 0x13cc) = 1;
    U8(PLAYER + 0x114c) = 1;
    U32(PLAYER + 0x13f4) = 0x8000;
    U16(PLAYER + 0x2506) = 2;
    U16(PLAYER + 0x250a) = 16;
    U32(CAMERA + 0x85c) = PLAYER;
    U32(CAMERA + 0x9dc) = 0x8000;
    U32(PLAYER + AIM_YAW) = 0;
    U32(PLAYER + BODY_YAW) = 0;
    assert(!observations);
    step(1, 0, 32767);
    assert((observations & (SEEN_AIM | SEEN_WALK | SEEN_ROOT)) == (SEEN_AIM | SEEN_WALK | SEEN_ROOT));
    assert(!(observations & SEEN_LATERAL));
    step(0, 32767, 0);
    assert(observed_basis == 0xc000 && (observations & SEEN_LATERAL));
    assert(U32(PLAYER + BODY_YAW) == 0 && U32(PLAYER + AIM_YAW) == 0);
    step(1, -32767, 0);
    unsigned lateral = observed_basis;
    queries = samples = messages = 0;
    enum { STEPS = 10000 };
    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
    for (int i = 0; i < STEPS; ++i) step(0, 32767, 0);
    QueryPerformanceCounter(&t1);
    printf("mode=1 left basis=%04x; %d mock frames: VirtualQuery=%d, input_get=%d, logs=%d, %.2f ms\n",
           lateral, STEPS, queries, samples, messages,
           (double)(t1.QuadPart - t0.QuadPart) * 1000 / freq.QuadPart);
    fflush(stdout);
    assert(lateral == 0x4000);
    assert(queries <= 3*STEPS);
    assert(samples <= 2*STEPS);
    assert(messages == 0);
    for (unsigned mode = 0; mode <= 6; ++mode) {
        step(mode, -32767, 0); assert(observed_basis == 0x4000);
        step(mode, 32767, 0); assert(observed_basis == 0xc000);
        step(mode, 32767, 32767); assert(observed_basis == 0xe000);
        step(mode, 0, -32767); assert(observed_basis == 0x8000);
        step(mode, 0, 0); assert(observed_basis == 0);
    }
    Cpu pl = {.r = {PLAYER, 0}};
    step(1, -32767, 0);
    anim_motion(&pl);
    assert(observations & SEEN_ROTATION);
    assert(fabsf(F32(PLAYER + 0x40) - 1) < 1e-5f && fabsf(F32(PLAYER + 0x48)) < 1e-5f);
    stick_heading(&pl); assert(U32(PLAYER + AIM_YAW) == 0);
    U32(PLAYER + 0x4bc) = 0x2020;
    step(1, -32767, 0); assert(observed_basis == 0);
    U32(PLAYER + 0x4bc) = 0;
    cls = 3; step(0, -32767, 0); assert(observed_basis == 0); cls = 4;
    U8(PLAYER + 0x114c) = 0; step(0, -32767, 0); assert(observed_basis == 0);
    U8(PLAYER + 0x114c) = 1;
    U32(PLAYER + 0x13f4) = 0; step(0, -32767, 0); assert(observed_basis == 0);
    U32(PLAYER + 0x13f4) = 0x8000;
    U16(PLAYER + 0x2506) = 1;
    U16(PLAYER + 0x250a) = 6;
    step(0, -32767, 0); assert(observed_basis == 0);
    U16(PLAYER + 0x2506) = 2;
    U16(PLAYER + 0x250a) = 16;
    U32(PLAYER + AIM_YAW) = 0xfffe;
    U32(PLAYER + BODY_YAW) = 0x1234;
    step(4, -32767, 0);
    assert(observed_basis == 0x3ffe && U32(PLAYER + BODY_YAW) == 0x1234);
    assert(!holding_aim(0x09000001u));
    assert(!holding_aim(0x09020000u));
    assert(!guest_readable(0xfffffffeu, 4));
    DWORD old = 0;
    assert(VirtualProtect((void *)GUEST(PLAYER), 65536, PAGE_NOACCESS, &old));
    ++frame;
    assert(!holding_aim(PLAYER));
    assert(VirtualProtect((void *)GUEST(PLAYER), 65536, old, &old));
    assert(holding_aim(PLAYER));

    /* Multi-actor cache test: 4 extra actors in separate regions must not evict PLAYER/CAMERA. */
    uint32_t actors[4] = {0x0b000000u, 0x0c000000u, 0x0d000000u, 0x0e000000u};
    for (int i = 0; i < 4; ++i) allocate(actors[i]);
    queries = 0;
    ++frame;
    Cpu c_pl = {.r = {PLAYER, 0}}, c_cam = {.r = {CAMERA}};
    aim_turn(&c_pl);
    aim_camera(&c_cam);
    for (int pass = 0; pass < 3; ++pass) {
        for (int i = 0; i < 4; ++i) {
            Cpu mob = {.r = {actors[i], 0}};
            anim_motion(&mob);
            root_motion(&mob);
        }
        root_motion(&c_pl);
        aim_camera(&c_cam);
    }
    assert(queries <= 6); /* 1 player + 1 camera + 4 mobs = 6 regions, zero thrashing across passes */

    /* TTL cache mode (production default = 500 ms): 10000 frames must reuse committed regions. */
    memset(&checked, 0, sizeof checked);
    guest_cache_ttl_ms = 500ull;
    queries = 0;
    for (int i = 0; i < 1000; ++i) step(0, 32767, 0);
    assert(queries <= 4);
    guest_cache_ttl_ms = 0;

    puts("PASS aimed movement, heading, diagnostics, state exclusions, region expiry, multi-actor & TTL cache");
    return 0;
}
