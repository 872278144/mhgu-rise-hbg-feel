/* MHGURecomp 0.20.3. Normally linked into riseaim. Build this file alone
 * with -DRISEAIM_TRACE_MODULE to observe an archived DLL without rebuilding
 * it. -DRISEAIM_RELEASE_INPUT builds the independent verification fixture.
 * Forge interprets the functions containing the four interior probes. */
#include "engine_module_api.h"
#include "sym_resolve.h"
#include <windows.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint32_t r[16], pc, nf, zf;
} Cpu;
#ifndef RISEAIM_RELEASE_INPUT
#define G(a) ((void *)(uintptr_t)(0x10000000000ull + (uint32_t)(a)))
#define WORD(a) (*(volatile uint32_t *)G(a))
#define HALF(a) (*(volatile uint16_t *)G(a))
static bool heap(uint32_t a) { return a >= 0x08000000u && a <= 0xf0000000u - 0x2510u && !(a & 3); }
static bool readable(uint32_t a, size_t n) {
    MEMORY_BASIC_INFORMATION m;
    return VirtualQuery(G(a), &m, sizeof m) && m.State == MEM_COMMIT &&
           !(m.Protect & (PAGE_GUARD | PAGE_NOACCESS)) &&
           (uintptr_t)G(a) + n <= (uintptr_t)m.BaseAddress + m.RegionSize;
}

/* The local slot used by camtrace, verified with the same local-player
 * predicate as input_view's player_update (guest 47bcd0). */
static uint32_t local_player(void) {
    uint32_t gc_addr = g_riseaim_syms.game_ctx;
    uint32_t pl_addr = g_riseaim_syms.players;
    if (!gc_addr || !pl_addr || !readable(gc_addr, 4) || !readable(pl_addr, 4))
        return 0;
    uint32_t gc = WORD(gc_addr), players = WORD(pl_addr);
    if (!heap(gc) || !heap(players) || !readable(gc + 0x30, 4) || !readable(players + 0x1c, 16))
        return 0;
    uint32_t slot = WORD(gc + 0x30);
    uint32_t p = slot < 4 ? WORD(players + 0x1c + 4 * slot) : 0;
    return heap(p) && readable(p, 0x2718) && (WORD(p + 0x13cc) & 1) ? p : 0;
}

#ifdef RISEAIM_TRACE_MODULE
typedef void (*Hook)(Cpu *);
enum { STICK, TURN, CONDITIONAL, CAMERA, READ_BODY, WRITE_BODY, SITES };
static const uint32_t pcs[SITES] = {0x47f718, 0x4a1738, 0x4a1794, 0x226e84, 0x48086c, 0x480898};
static const uint32_t words[SITES][2] = {{0xe7840001, 0xe8bd8010}, {0xe92d4830, 0xe1a04000},
                                         {0x07842000, 0xe1a00004}, {0xe92d48f0, 0xed2d8b10},
                                         {0xe59014b4, 0xe041e00c}, {0xe5801000, 0xe8bd4800}};
static const MhguHost *host;
static void *(*lookup)(uint32_t);
static Hook (*hle_impl)(const char *);
static uint32_t (*reg_hook)(const char *, Hook), (*allocate_guest)(uint32_t);
static void (*add_range)(uint32_t, uint32_t), (*dispatch)(Cpu *);
static uint32_t (*step)(Cpu *, uint32_t, uint32_t, int *);
static bool (*outer)(uint32_t, uint32_t);
static void (*next)(Cpu *, uint32_t);
static volatile uint64_t *present;
static HANDLE worker, stop, csv;
static unsigned narrow, active;
static bool frame_trace;
static uint32_t local_camera;
static bool strafe_enabled, wrapped_turn, wrapped_camera;
static LONG installed;
static uint32_t original_turn;

typedef struct {
    uint32_t r[4], p, cam, aim, speed, mode, body, group, action, camera[4], pitch_bits, lean;
    uint32_t dirs, held;
} Values;
typedef struct {
    uint64_t frame;
    unsigned seq, site, post;
    Values v;
} Row;
typedef struct {
    Row rows[32];
    unsigned count, hits[SITES], omitted, first_stick, first_camera, yaw_changes[SITES], stores;
    uint64_t frame;
} Frame;
static Frame current, ring[256];
static Values previous[SITES][2];
static unsigned known, seqno;
static SRWLOCK lock = SRWLOCK_INIT;
static unsigned head, tail, overflow;

static void publish(void) {
    if (!current.count && !current.omitted)
        return;
    AcquireSRWLockExclusive(&lock);
    if (head - tail < 256)
        ring[head++ % 256] = current;
    else
        ++overflow;
    ReleaseSRWLockExclusive(&lock);
}
static Row sample(Cpu *c, unsigned site, unsigned post, uint32_t p, uint32_t cam) {
    Row row = {.frame = *present, .seq = seqno++, .site = site, .post = post};
    Values *v = &row.v;
    memcpy(v->r, c->r, sizeof v->r);
    v->p = p;
    v->aim = WORD(p + 0x14a0);
    v->speed = WORD(p + 0x14a4);
    v->mode = WORD(p + 0x14a8);
    v->body = WORD(p + 0xfec);
    v->group = HALF(p + 0x2506);
    v->action = HALF(p + 0x250a);
    v->pitch_bits = WORD(p + 0x14b8);
    v->lean = HALF(p + 0x2714);
    if (frame_trace) {
        v->dirs = HALF(p + 0x13fe) & 15;
        v->held = (WORD(p + 0x13f4) & 0x8000) != 0;
    }
    if (heap(cam) && readable(cam + 0x85c, 4) && WORD(cam + 0x85c) == p && readable(cam + 0x9d8, 24)) {
        v->cam = cam;
        v->camera[0] = WORD(cam + 0x9e4);
        v->camera[1] = WORD(cam + 0x9ec);
        v->camera[2] = WORD(cam + 0x9dc);
        v->camera[3] = WORD(cam + 0x9d8);
    }
    return row;
}
static uint32_t camera_for(Cpu *c, unsigned site, uint32_t p) {
    if (frame_trace) {
        if (site == CAMERA && heap(c->r[0]) && readable(c->r[0] + 0x85c, 4) &&
            WORD(c->r[0] + 0x85c) == p)
            local_camera = c->r[0];
        return local_camera;
    }
    if (site == CAMERA)
        return c->r[0];
    uint32_t owner = site == TURN ? c->r[0] : p;
    if (site == READ_BODY || site == WRITE_BODY)
        owner = c->r[0] - 0xfec;
    return owner == p ? WORD(p + 0x85c) : 0;
}
static void pair(Row a, Row b) {
    unsigned s = a.site;
    if (s == STICK && !current.hits[s])
        current.first_stick = a.seq + 1;
    if (s == CAMERA && !current.hits[s])
        current.first_camera = a.seq + 1;
    current.yaw_changes[s] += a.v.aim != b.v.aim;
    current.hits[s]++;
    if (a.frame != b.frame || a.frame != current.frame) {
        ++current.omitted;
        return;
    }
    if (!frame_trace && (known & (1u << s)) && !memcmp(&a.v, &previous[s][0], sizeof a.v) &&
        !memcmp(&b.v, &previous[s][1], sizeof b.v))
        return;
    if (current.count == (frame_trace ? 32u : 8u)) {
        ++current.omitted;
        return;
    }
    previous[s][0] = a.v;
    previous[s][1] = b.v;
    known |= 1u << s;
    current.rows[current.count++] = a;
    current.rows[current.count++] = b;
}
static void begin_frame(void) {
    if (current.frame == *present)
        return;
    publish();
    memset(&current, 0, sizeof current);
    current.frame = *present;
    seqno = 0;
}
static void instruction(Cpu *c, unsigned site) {
    uint32_t p = local_player();
    int link = 0;
    if (!p) {
        step(c, pcs[site], words[site][0], &link);
        return;
    }
    begin_frame();
    uint32_t cam = camera_for(c, site, p);
    Row a = sample(c, site, 0, p, cam);
    if (site == CONDITIONAL && c->zf)
        ++current.stores;
    step(c, pcs[site], words[site][0], &link);
    pair(a, sample(c, site, 1, p, cam));
}
static void stick(Cpu *c) { instruction(c, STICK); }
static void conditional(Cpu *c) { instruction(c, CONDITIONAL); }
static void read_body(Cpu *c) { instruction(c, READ_BODY); }
static void write_body(Cpu *c) { instruction(c, WRITE_BODY); }
static Hook const inside[SITES] = {stick, NULL, conditional, NULL, read_body, write_body};

/* Forge's inside-hook replaces two words. The first is stepped at its
 * original PC. The verified second words are all position-independent.
 * Neither the saved registers nor SP are operands of the first words. */
static bool install_inside(Cpu *c, unsigned site) {
    static const char *const names[SITES] = {"riseaim:trace_47f718", NULL,
                                             "riseaim:trace_4a1794", NULL,
                                             "riseaim:trace_48086c", "riseaim:trace_480898"};
    uint32_t pc = pcs[site], stub = allocate_guest(40);
    uint32_t guest_code[] = {
        0xe92d5000,     0xe59fc010, 0xe12fff3c, 0xe8bd5000, /* save ip/lr, call observer, restore */
        words[site][1], 0xe51ff004, pc + 8,     reg_hook(names[site], inside[site])};
    memcpy(G(stub), guest_code, sizeof guest_code);
    add_range(stub, stub + sizeof guest_code);
    /* forge_hook_create returns its 24-byte Hook by value in guest memory. */
    uint32_t out = c->r[13] - 32, saved[6];
    if (!readable(out, sizeof saved))
        return false;
    memcpy(saved, G(out), sizeof saved);
    Cpu args = {.r = {out, pc, stub, 0}};
    hle_impl("forge_hook_create")(&args);
    memcpy(G(out), saved, sizeof saved);
    return WORD(pc) == 0xe51ff004 && WORD(pc + 4) == stub;
}
static void run_entry(Cpu *c, unsigned site) {
    if (site == CAMERA || !original_turn)
        next(c, pcs[site]);
    else {
        c->pc = original_turn;
        dispatch(c);
    }
}
static void observe_entry(Cpu *c, unsigned site) {
    uint32_t p = local_player();
    if (!p || !active) {
        run_entry(c, site);
        return;
    }
    begin_frame();
    uint32_t cam = camera_for(c, site, p);
    Row a = sample(c, site, 0, p, cam);
    run_entry(c, site);
    pair(a, sample(c, site, 1, p, cam));
}
static void turn(Cpu *c) { observe_entry(c, TURN); }
static void baseline_without_turn(Cpu *c) { next(c, pcs[TURN]); }
static void camera(Cpu *c) {
    if (InterlockedCompareExchange(&installed, 1, 0) == 0) {
        bool ok = true;
        for (unsigned s = 0; s < SITES; s++)
            if (WORD(pcs[s]) != words[s][0] || WORD(pcs[s] + 4) != words[s][1])
                ok = false;
        for (unsigned s = 0; ok && s < SITES; s++)
            if (inside[s] && (!narrow || s == STICK || s == WRITE_BODY))
                ok = install_inside(c, s);
        if (ok && !narrow && !frame_trace) {
            /* The baseline owns this outer handler. hle_register reuses the
             * existing named slot. Installation waits for baseline readiness. */
            if (strafe_enabled)
                original_turn = reg_hook("riseaim:strafe_mode", baseline_without_turn);
            wrapped_turn = outer(pcs[TURN], reg_hook("riseaim:trace_turn", turn));
            ok = wrapped_turn;
        }
        active = ok;
        host->log("[reticle trace] installation=%s points=%u\n", ok ? "ok" : "failed",
                  narrow ? 2 : (frame_trace ? 5 : 6));
        if (narrow) {
            outer(pcs[CAMERA], 0);
            wrapped_camera = false;
        }
    }
    if (narrow)
        next(c, pcs[CAMERA]);
    else
        observe_entry(c, CAMERA);
}
static void drain(void) {
    for (;;) {
        Frame f;
        AcquireSRWLockExclusive(&lock);
        bool have = tail != head;
        if (have)
            f = ring[tail++ % 256];
        ReleaseSRWLockExclusive(&lock);
        if (!have)
            return;
        for (unsigned i = 0; i < f.count; i++) {
            unsigned best = i;
            for (unsigned j = i + 1; j < f.count; j++)
                if (f.rows[j].seq < f.rows[best].seq)
                    best = j;
            Row r = f.rows[best];
            f.rows[best] = f.rows[i];
            Values v = r.v;
            char angles[80] = ",,,", camera_pointer[16] = "";
            if (v.cam) {
                snprintf(camera_pointer, sizeof camera_pointer, "%u", v.cam);
                snprintf(angles, sizeof angles, "%u,%u,%u,%u", v.camera[0], v.camera[1], v.camera[2],
                         v.camera[3]);
            }
            float pitch;
            memcpy(&pitch, &v.pitch_bits, 4);
            char line[512];
            int n = snprintf(line, sizeof line,
                             "%" PRIu64 ",%u,%06x,%s,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%s,%.9g,%u,%u,%s,%u,%u,%u,"
                                        "%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\r\n",
                             r.frame, r.seq, pcs[r.site], r.post ? "after" : "before", v.r[0], v.r[1], v.r[2],
                             v.r[3], v.aim, v.speed, v.mode, v.body, v.group, v.action, angles, pitch, v.lean,
                             v.p, camera_pointer, f.hits[0], f.hits[1], f.hits[2], f.hits[3], f.hits[4], f.hits[5],
                             f.omitted, f.first_stick, f.first_camera, f.yaw_changes[STICK],
                             f.yaw_changes[TURN], f.yaw_changes[CONDITIONAL], f.stores);
            DWORD written;
            if (frame_trace && n >= 2 && n < (int)sizeof line)
                n = n - 2 + snprintf(line + n - 2, sizeof line - n + 2,
                                     ",%u,%u\r\n", v.dirs, v.held);
            if (n <= 0 || n >= (int)sizeof line || !WriteFile(csv, line, n, &written, NULL) ||
                written != (DWORD)n)
                host->log("[reticle trace] CSV write failed\n");
        }
    }
}
static DWORD WINAPI writer(void *unused) {
    (void)unused;
    /* g_fnhook bit at TURN is insufficient (mousecam sets it too). Wait for
     * the final entry installed by strafe, and both recompiled entries. */
    uint8_t *bits = (void *)GetProcAddress(GetModuleHandleW(NULL), "g_fnhook");
    while (WaitForSingleObject(stop, 20) == WAIT_TIMEOUT) {
        if ((strafe_enabled && (!bits || !(bits[0xb54a68 >> 5] & (1u << ((0xb54a68 >> 2) & 7))))) ||
            !lookup(pcs[CAMERA]) || !lookup(pcs[TURN]))
            continue;
        wrapped_camera = outer(pcs[CAMERA], reg_hook("riseaim:trace_camera", camera));
        break;
    }
    while (WaitForSingleObject(stop, 20) == WAIT_TIMEOUT)
        drain();
    drain();
    return 0;
}
void riseaim_trace_stop(void) {
    if (!worker)
        return;
    if (wrapped_turn)
        outer(pcs[TURN], original_turn);
    if (wrapped_camera)
        outer(pcs[CAMERA], 0);
    publish();
    SetEvent(stop);
    WaitForSingleObject(worker, INFINITE);
    host->log("[reticle trace] ring_overflow=%u\n", overflow);
    CloseHandle(worker);
    CloseHandle(stop);
    CloseHandle(csv);
}
bool riseaim_trace_start(const MhguHost *h) {
    char flag[8];
#ifdef RISEAIM_TRACE_MODULE
    frame_trace = GetEnvironmentVariableA("MHGU_TRACE_FRAMES", flag, sizeof flag) == 1 && !strcmp(flag, "1");
#endif
    if (!frame_trace && (GetEnvironmentVariableA("MHGU_TRACE", flag, sizeof flag) != 1 || strcmp(flag, "1")))
        return true;
    if (!sym_port_accepted())
        return false;
    char ini[MAX_PATH];
    if (!h->module_dir ||
        snprintf(ini, sizeof ini, "%s\\..\\riseaim\\rise_aim.ini", h->module_dir) >= (int)sizeof ini)
        return false;
    strafe_enabled = GetPrivateProfileIntA("RiseAim", "aim_strafe", 1, ini) != 0;
    narrow = GetEnvironmentVariableA("MHGU_TRACE_TWO", flag, sizeof flag) == 1 && !strcmp(flag, "1");
    if (frame_trace) narrow = 0;
    HMODULE exe = GetModuleHandleW(NULL);
#define RESOLVE(var, name)                                                                                   \
    if (!(var = (void *)GetProcAddress(exe, name)))                                                          \
    return false
    RESOLVE(lookup, "dispatch_lookup");
    RESOLVE(hle_impl, "hle_lookup_impl");
    RESOLVE(reg_hook, "hle_register");
    RESOLVE(allocate_guest, "hle_alloc");
    RESOLVE(add_range, "interp_add_range");
    RESOLVE(step, "interp_exec");
    RESOLVE(dispatch, "rt_dispatch");
    RESOLVE(outer, "fnhook_set_outer");
    RESOLVE(next, "fnhook_call_next");
    RESOLVE(present, "g_present_count");
    if (!hle_impl("forge_hook_create"))
        return false;
    char base[MAX_PATH], path[MAX_PATH];
    DWORD len = GetEnvironmentVariableA("LOCALAPPDATA", base, sizeof base);
    if (!len || len >= sizeof base ||
        snprintf(path, sizeof path, "%s\\MHGU\\riseaim_trace.csv", base) >= (int)sizeof path)
        return false;
    host = h;
    csv = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (csv == INVALID_HANDLE_VALUE)
        return false;
    static const char header[] =
        "present,seq,pc,phase,r0,r1,r2,r3,14A0,14A4,14A8,FEC,2506,250A,9E4,9EC,9DC,9D8,14B8,2714,player,"
        "camera,h47f718,h4a1738,h4a1794,h226e84,h48086c,h480898,omitted_pairs,stick_seq1,camera_seq1,stick_"
        "changes,turn_changes,conditional_changes,conditional_stores\r\n";
    DWORD n;
    WriteFile(csv, header, sizeof header - (frame_trace ? 3 : 1), &n, NULL);
    if (frame_trace) {
        static const char input_header[] = ",dirs,held\r\n";
        WriteFile(csv, input_header, sizeof input_header - 1, &n, NULL);
    }
    stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    worker = stop ? CreateThread(NULL, 0, writer, NULL, 0, NULL) : NULL;
    if (!worker) {
        if (stop)
            CloseHandle(stop);
        CloseHandle(csv);
        return false;
    }
    return true;
}
MHGU_ENGINE_MODULE_EXPORT const uint32_t mhgu_engine_module_api = MHGU_ENGINE_MODULE_API;
MHGU_ENGINE_MODULE_EXPORT bool mhgu_engine_module_entry(const MhguHost *h, MhguEngineModule *out) {
    out->name = "Rise Aim reticle trace";
    out->shutdown = riseaim_trace_stop;
    return riseaim_trace_start(h);
}
#else
#include "keymap.h"
/* Pre-allocated, cache-line-sized ring buffer for automatic jump capture
 * (Ticket 33). Read-only observation: never writes guest memory or installs hooks. */
extern void aim_strafe_bind_mouse_readonly(void);
extern bool aim_strafe_pending_counts(float *out);
extern uint32_t aim_strafe_cached_cam(void);
extern int aim_strafe_is_active(void);

#define JUMP_RING_CAP    64u
#define JUMP_RING_MASK   (JUMP_RING_CAP - 1u)
#define JUMP_PRE_FRAMES  10u
#define JUMP_POST_FRAMES 10u
#define JUMP_TOTAL_ROWS  (JUMP_PRE_FRAMES + 1u + JUMP_POST_FRAMES)
#define JUMP_THRESHOLD   1500

#define JS_DRAWN         (1u << 0)
#define JS_HOLDING_AIM   (1u << 1)
#define JS_CAM_VALID     (1u << 2)
#define JS_PENDING_VALID (1u << 3)
#define JS_CTX_FIELD     (1u << 4)
#define JS_WEAPON_HBG    (1u << 5)

typedef struct {
    uint64_t frame;
    float    pending_counts;
    float    fps;
    uint16_t act_st;
    uint16_t act_no;
    uint16_t aim_yaw;
    uint16_t body_facing;
    uint16_t cam_now;
    uint16_t cam_target;
    uint16_t cam_extra;
    uint8_t  flags;
    uint8_t  reserved;
} JumpSample;
_Static_assert(sizeof(JumpSample) == 32, "JumpSample must fit in one cache line");

typedef struct {
    JumpSample ring[JUMP_RING_CAP];
    JumpSample cap[JUMP_TOTAL_ROWS];
    JumpSample staging;
    JumpSample prev_committed;
    uint64_t ring_count;
    uint64_t prev_qpc;
    uint64_t staging_qpc;
    uint64_t trigger_frame;
    int32_t  trigger_d_aim;
    int32_t  trigger_d_cam;
    int32_t  trigger_d_rel;
    int32_t  prev_d_aim;
    int32_t  prev_d_cam;
    const char *trigger_source;
    uint32_t cached_cam;
    volatile LONG cap_state;   /* 0=idle, 1=collecting, 2=finalizing */
    volatile LONG cap_total;
    volatile LONG cap_ready;
    volatile LONG cap_flushed;
    uint8_t  has_staging;
    uint8_t  has_prev;
    uint8_t  prev_d_valid;
    uint8_t  prev_cam_d_valid;
} JumpArena;

volatile LONG riseaim_jump_enabled = 0;

static JumpArena *g_jump;
static const MhguHost *g_jhost;
static const char *(*g_jctx)(void);
static int (*g_jweapon)(void);
static volatile uint64_t *g_jpresent;
static int64_t g_jqpc_freq;
static HANDLE g_jthread, g_jevent;
static volatile LONG g_jstop;
static char g_jdir[MAX_PATH];
static bool g_jexpect_strafe;

static inline int32_t jwrap16(uint32_t d) {
    return (int32_t)(int16_t)(uint16_t)d;
}

static inline int32_t jiabs(int32_t v) {
    return v < 0 ? -v : v;
}

static void jump_commit_sample(JumpSample s, uint64_t qpc, bool allow_io) {
    JumpArena *a = g_jump;
    if (a->has_prev && a->prev_qpc && qpc > a->prev_qpc &&
        s.frame > a->prev_committed.frame && g_jqpc_freq > 0) {
        double dt = (double)(qpc - a->prev_qpc) / (double)g_jqpc_freq;
        if (dt > 1e-5 && dt < 2.0)
            s.fps = (float)((double)(s.frame - a->prev_committed.frame) / dt);
    }
    uint64_t idx = a->ring_count++;
    a->ring[idx & JUMP_RING_MASK] = s;

    JumpSample prev = a->prev_committed;
    bool frame_ok = a->has_prev && s.frame > prev.frame && (s.frame - prev.frame) <= 2;
    uint8_t base_mask = JS_CTX_FIELD | JS_WEAPON_HBG | JS_DRAWN;
    bool base_ok = frame_ok && ((prev.flags & base_mask) == base_mask) &&
                   ((s.flags & base_mask) == base_mask);

    if (allow_io) {
        LONG st = InterlockedCompareExchange(&a->cap_state, 0, 0);
        if (st == 1) {
            LONG pos = a->cap_ready;
            if (pos < a->cap_total) {
                a->cap[pos] = s;
                MemoryBarrier();
                InterlockedExchange(&a->cap_ready, pos + 1);
            }
            if (pos + 1 >= a->cap_total)
                InterlockedExchange(&a->cap_state, 2);
            if (g_jevent) SetEvent(g_jevent);
        } else if (st == 0 && base_ok) {
            int32_t d_aim = jwrap16((uint32_t)s.aim_yaw - (uint32_t)prev.aim_yaw);
            int32_t d_cam = 0, d_rel = 0;
            bool both_cam = (prev.flags & JS_CAM_VALID) && (s.flags & JS_CAM_VALID);
            if (both_cam) {
                d_cam = jwrap16((uint32_t)s.cam_now - (uint32_t)prev.cam_now);
                int32_t rel_prev = jwrap16((uint32_t)prev.cam_now - (uint32_t)prev.aim_yaw);
                int32_t rel_curr = jwrap16((uint32_t)s.cam_now - (uint32_t)s.aim_yaw);
                d_rel = jwrap16((uint32_t)(rel_curr - rel_prev));
            }
            bool trig_aim = a->prev_d_valid &&
                            jiabs(a->prev_d_aim) > JUMP_THRESHOLD &&
                            jiabs(d_aim) > JUMP_THRESHOLD &&
                            ((a->prev_d_aim > 0 && d_aim > 0) || (a->prev_d_aim < 0 && d_aim < 0));
            bool trig_cam = both_cam && a->prev_cam_d_valid &&
                            jiabs(a->prev_d_cam) > JUMP_THRESHOLD &&
                            jiabs(d_cam) > JUMP_THRESHOLD &&
                            ((a->prev_d_cam > 0 && d_cam > 0) || (a->prev_d_cam < 0 && d_cam < 0));
            bool both_aim = (prev.flags & JS_HOLDING_AIM) && (s.flags & JS_HOLDING_AIM);
            bool trig_rel = both_cam && both_aim && jiabs(d_rel) > JUMP_THRESHOLD;
            if (trig_aim || trig_cam || trig_rel) {
                uint64_t avail = idx < JUMP_PRE_FRAMES ? idx : JUMP_PRE_FRAMES;
                uint64_t start_idx = idx - avail;
                LONG pre = (LONG)(avail + 1u);
                for (LONG i = 0; i < pre; i++)
                    a->cap[i] = a->ring[(start_idx + (uint64_t)i) & JUMP_RING_MASK];
                a->trigger_frame = s.frame;
                a->trigger_source = trig_aim ? "aim" : (trig_cam ? "cam_now" : "cam_minus_aim");
                a->trigger_d_aim = d_aim;
                a->trigger_d_cam = d_cam;
                a->trigger_d_rel = d_rel;
                a->cap_flushed = 0;
                a->cap_total = pre + (LONG)JUMP_POST_FRAMES;
                a->cap_ready = pre;
                MemoryBarrier();
                InterlockedExchange(&a->cap_state, 1);
                if (g_jevent) SetEvent(g_jevent);
            }
        }
    }

    if (base_ok) {
        int32_t d_aim = jwrap16((uint32_t)s.aim_yaw - (uint32_t)prev.aim_yaw);
        bool both_cam = (prev.flags & JS_CAM_VALID) && (s.flags & JS_CAM_VALID);
        a->prev_d_aim = d_aim;
        a->prev_d_valid = 1;
        a->prev_d_cam = both_cam ? jwrap16((uint32_t)s.cam_now - (uint32_t)prev.cam_now) : 0;
        a->prev_cam_d_valid = both_cam ? 1 : 0;
    } else {
        a->prev_d_aim = 0;
        a->prev_d_cam = 0;
        a->prev_d_valid = 0;
        a->prev_cam_d_valid = 0;
    }

    a->prev_committed = s;
    a->prev_qpc = qpc;
    a->has_prev = 1;
}

static bool valid_cam_for(uint32_t cam, uint32_t p) {
    return cam >= 0x08000000u && cam <= 0xf0000000u - 0x1000u && !(cam & 3) &&
           readable(cam + 0x85cu, 4) && WORD(cam + 0x85cu) == p && readable(cam + 0x9d8u, 24);
}

bool riseaim_probe_snapshot(uint64_t *out_frame, uint16_t *out_aim, uint16_t *out_body,
                            uint16_t *out_cam_now, uint16_t *out_cam_target, bool *out_has_cam) {
    static volatile uint64_t *probe_present;
    if (!probe_present) {
        HMODULE exe = GetModuleHandleW(NULL);
        if (exe) probe_present = (void *)GetProcAddress(exe, "g_present_count");
    }
    if (!probe_present) return false;
    aim_strafe_bind_mouse_readonly();
    for (int attempt = 0; attempt < 3; attempt++) {
        uint64_t f0 = *probe_present;
        uint32_t p = local_player();
        if (!p) return false;
        uint16_t aim = HALF(p + 0x14a0u);
        uint16_t body = HALF(p + 0x0fecu);
        uint32_t cam = aim_strafe_cached_cam();
        bool has_cam = valid_cam_for(cam, p);
        uint16_t cnow = has_cam ? HALF(cam + 0x9e4u) : 0;
        uint16_t ctgt = has_cam ? HALF(cam + 0x9ecu) : 0;
        uint64_t f1 = *probe_present;
        if (f0 == f1) {
            if (out_frame) *out_frame = f0;
            if (out_aim) *out_aim = aim;
            if (out_body) *out_body = body;
            if (out_cam_now) *out_cam_now = cnow;
            if (out_cam_target) *out_cam_target = ctgt;
            if (out_has_cam) *out_has_cam = has_cam;
            return true;
        }
    }
    return false;
}

void riseaim_jump_sample(uint32_t p, uint32_t cam) {
    if (!InterlockedCompareExchange(&riseaim_jump_enabled, 0, 0) || !g_jump || !g_jpresent)
        return;
    if (!heap(p)) return;
    JumpArena *a = g_jump;

    if (valid_cam_for(cam, p)) {
        a->cached_cam = cam;
    } else {
        uint32_t cand = a->cached_cam;
        if (valid_cam_for(cand, p)) {
            cam = cand;
        } else {
            cand = aim_strafe_cached_cam();
            if (valid_cam_for(cand, p)) {
                cam = cand;
                a->cached_cam = cand;
            } else {
                cam = 0;
            }
        }
    }

    JumpSample cur;
    cur.frame = *g_jpresent;
    cur.pending_counts = 0.0f;
    cur.fps = 0.0f;
    cur.act_st = HALF(p + 0x2506u);
    cur.act_no = HALF(p + 0x250au);
    cur.aim_yaw = HALF(p + 0x14a0u);
    cur.body_facing = HALF(p + 0x0fecu);
    cur.cam_now = 0;
    cur.cam_target = 0;
    cur.cam_extra = 0;

    uint8_t flags = 0;
    const char *ctx = g_jctx ? g_jctx() : NULL;
    if (ctx && strcmp(ctx, "FIELD") == 0) flags |= JS_CTX_FIELD;
    if (g_jweapon && g_jweapon() == 4) flags |= JS_WEAPON_HBG;
    if (*(volatile uint8_t *)G(p + 0x114cu)) flags |= JS_DRAWN;
    if (WORD(p + 0x13f4u) & 0x8000u) flags |= JS_HOLDING_AIM;
    if (cam) {
        flags |= JS_CAM_VALID;
        cur.cam_now = HALF(cam + 0x9e4u);
        cur.cam_target = HALF(cam + 0x9ecu);
        cur.cam_extra = HALF(cam + 0x9dcu);
    }
    float pend = 0.0f;
    if (aim_strafe_pending_counts(&pend)) {
        cur.pending_counts = pend;
        flags |= JS_PENDING_VALID;
    }
    cur.flags = flags;
    cur.reserved = 0;

    if (a->has_staging) {
        if (cur.frame != a->staging.frame) {
            jump_commit_sample(a->staging, a->staging_qpc, true);
            LARGE_INTEGER q;
            QueryPerformanceCounter(&q);
            a->staging = cur;
            a->staging_qpc = (uint64_t)q.QuadPart;
        } else {
            a->staging = cur;
        }
    } else {
        LARGE_INTEGER q;
        QueryPerformanceCounter(&q);
        a->staging = cur;
        a->staging_qpc = (uint64_t)q.QuadPart;
        a->has_staging = 1;
    }
}

static void jump_ensure_dir(const char *path) {
    char tmp[MAX_PATH];
    size_t len = strlen(path);
    if (!len || len >= sizeof tmp) return;
    memcpy(tmp, path, len + 1);
    for (size_t i = 0; i < len; i++) {
        if (tmp[i] == '\\' || tmp[i] == '/') {
            if (i == 0 || (i == 2 && tmp[1] == ':')) continue;
            char saved = tmp[i];
            tmp[i] = '\0';
            CreateDirectoryA(tmp, NULL);
            tmp[i] = saved;
        }
    }
    CreateDirectoryA(tmp, NULL);
}

static HANDLE jump_open_csv(char *out_path, size_t out_sz) {
    jump_ensure_dir(g_jdir);
    SYSTEMTIME st;
    GetLocalTime(&st);
    for (int seq = 0; seq < 100; seq++) {
        int n;
        if (seq == 0) {
            n = snprintf(out_path, out_sz, "%s\\jump_%04u%02u%02u_%02u%02u%02u.csv",
                         g_jdir, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        } else {
            n = snprintf(out_path, out_sz, "%s\\jump_%04u%02u%02u_%02u%02u%02u_%d.csv",
                         g_jdir, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, seq);
        }
        if (n <= 0 || (size_t)n >= out_sz) return INVALID_HANDLE_VALUE;
        HANDLE h = CreateFileA(out_path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                               CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            static const char hdr[] =
                "frame,act,drawn,holding_aim,aim_yaw,body_facing,cam_now,cam_target,cam_extra,pending_counts,fps\r\n";
            DWORD written = 0;
            WriteFile(h, hdr, (DWORD)(sizeof hdr - 1), &written, NULL);
            return h;
        }
        if (GetLastError() != ERROR_FILE_EXISTS)
            return INVALID_HANDLE_VALUE;
    }
    return INVALID_HANDLE_VALUE;
}

static void jump_flush_rows(HANDLE f) {
    JumpArena *a = g_jump;
    LONG ready_cnt = InterlockedCompareExchange(&a->cap_ready, 0, 0);
    while (a->cap_flushed < ready_cnt) {
        JumpSample s = a->cap[a->cap_flushed++];
        if (f == INVALID_HANDLE_VALUE) continue;
        char c0[16] = "", c1[16] = "", c2[16] = "", pend[24] = "";
        if (s.flags & JS_CAM_VALID) {
            snprintf(c0, sizeof c0, "%u", s.cam_now);
            snprintf(c1, sizeof c1, "%u", s.cam_target);
            snprintf(c2, sizeof c2, "%u", s.cam_extra);
        }
        if (s.flags & JS_PENDING_VALID)
            snprintf(pend, sizeof pend, "%.3f", (double)s.pending_counts);
        char line[192];
        int n = snprintf(line, sizeof line,
                         "%" PRIu64 ",%u/%u,%u,%u,%u,%u,%s,%s,%s,%s,%.2f\r\n",
                         s.frame, s.act_st, s.act_no,
                         (unsigned)((s.flags & JS_DRAWN) != 0),
                         (unsigned)((s.flags & JS_HOLDING_AIM) != 0),
                         s.aim_yaw, s.body_facing, c0, c1, c2, pend, (double)s.fps);
        if (n > 0 && n < (int)sizeof line) {
            DWORD written = 0;
            WriteFile(f, line, (DWORD)n, &written, NULL);
        }
    }
}

static DWORD WINAPI jump_worker(void *unused) {
    (void)unused;
    int strafe_wait = 0;
    while (!InterlockedCompareExchange(&g_jstop, 0, 0)) {
        if (!g_jexpect_strafe || aim_strafe_is_active() || strafe_wait >= 100)
            break;
        strafe_wait++;
        Sleep(20);
    }
    if (InterlockedCompareExchange(&g_jstop, 0, 0)) return 0;

    InterlockedExchange(&riseaim_jump_enabled, 1);

    HANDLE f = INVALID_HANDLE_VALUE;
    char fpath[MAX_PATH] = "";
    uint64_t last_poll_frame = 0;
    for (;;) {
        bool strafe_on = aim_strafe_is_active() != 0;
        WaitForSingleObject(g_jevent, strafe_on ? 50 : 1);
        if (!strafe_on && !InterlockedCompareExchange(&g_jstop, 0, 0)) {
            uint64_t cur_frame = *g_jpresent;
            if (cur_frame != last_poll_frame) {
                last_poll_frame = cur_frame;
                uint32_t p = local_player();
                if (p) riseaim_jump_sample(p, aim_strafe_cached_cam());
            }
        }
        LONG st = InterlockedCompareExchange(&g_jump->cap_state, 0, 0);
        if (st != 0) {
            if (f == INVALID_HANDLE_VALUE) {
                f = jump_open_csv(fpath, sizeof fpath);
                if (f == INVALID_HANDLE_VALUE && g_jhost && g_jhost->log)
                    g_jhost->log("[riseaim/jump] failed to open CSV in %s\n", g_jdir);
            }
            jump_flush_rows(f);
            st = InterlockedCompareExchange(&g_jump->cap_state, 0, 0);
            if (st == 2 && g_jump->cap_flushed >= InterlockedCompareExchange(&g_jump->cap_ready, 0, 0)) {
                if (f != INVALID_HANDLE_VALUE) {
                    CloseHandle(f);
                    f = INVALID_HANDLE_VALUE;
                    if (g_jhost && g_jhost->log) {
                        g_jhost->log("[riseaim/jump] captured frame=%" PRIu64 " delta_source=%s d_aim=%d d_cam=%d d_rel=%d file=%s\n",
                                     g_jump->trigger_frame,
                                     g_jump->trigger_source ? g_jump->trigger_source : "unknown",
                                     (int)g_jump->trigger_d_aim,
                                     (int)g_jump->trigger_d_cam,
                                     (int)g_jump->trigger_d_rel, fpath);
                    }
                }
                InterlockedExchange(&g_jump->cap_state, 0);
            }
        }
        if (InterlockedCompareExchange(&g_jstop, 0, 0)) {
            if (f != INVALID_HANDLE_VALUE) {
                jump_flush_rows(f);
                CloseHandle(f);
                f = INVALID_HANDLE_VALUE;
                if (g_jhost && g_jhost->log) {
                    g_jhost->log("[riseaim/jump] captured frame=%" PRIu64 " delta_source=%s d_aim=%d d_cam=%d d_rel=%d file=%s\n",
                                 g_jump->trigger_frame,
                                 g_jump->trigger_source ? g_jump->trigger_source : "unknown",
                                 (int)g_jump->trigger_d_aim,
                                 (int)g_jump->trigger_d_cam,
                                 (int)g_jump->trigger_d_rel, fpath);
                }
            }
            break;
        }
    }
    return 0;
}

/* Full-session per-frame logger (Ticket 34). Read-only observation only. */
#define SESSION_RING_CAP      4096u
#define SESSION_RING_MASK     (SESSION_RING_CAP - 1u)
#define SESSION_FLUSH_FRAMES  64u
#define SESSION_WRITE_BUF_SZ  (256u * 1024u)

#define SS_DRAWN     (1u << 0)
#define SS_AIMING    (1u << 1)
#define SS_CAM_VALID (1u << 2)
#define SS_PLAYER_OK (1u << 3)
#define SS_IN_W      (1u << 4)
#define SS_IN_A      (1u << 5)
#define SS_IN_S      (1u << 6)
#define SS_IN_D      (1u << 7)

typedef struct {
    uint64_t frame;
    uint64_t t_ms;
    float    mouse_dx_sum;
    int16_t  weapon;
    uint16_t act_st;
    uint16_t act_no;
    uint16_t aim_yaw;
    uint16_t body_facing;
    uint16_t cam_now;
    uint16_t cam_target;
    uint16_t cam_extra;
    uint8_t  flags;
    uint8_t  snap_state;
    char     ctx[26];
} SessionSample;
_Static_assert(sizeof(SessionSample) == 64, "SessionSample must be 64 bytes");

typedef struct {
    SessionSample ring[SESSION_RING_CAP];
    char          write_buf[SESSION_WRITE_BUF_SZ];
    SessionSample staging;
    SRWLOCK       lock;
    uint64_t      write_idx;
    uint64_t      read_idx;
    uint64_t      dropped;
    uint64_t      last_signaled;
    uint64_t      last_game_frame;
    uint64_t      snap_frame;
    uint64_t      mouse_frame;
    uint64_t      start_qpc;
    uint64_t      cached_lp_frame;
    float         mouse_dx_acc;
    uint32_t      cached_lp;
    uint32_t      cached_cam;
    uint8_t       snap_state;
    uint8_t       has_staging;
    size_t        write_buf_len;
    uint32_t      pending_flush_rows;
    uint64_t      file_bytes;
    uint64_t      rows_written;
    uint32_t      file_part;
    char          session_ts[32];
    char          cur_path[MAX_PATH];
} SessionArena;

volatile LONG riseaim_session_enabled = 0;

static SessionArena *g_session;
static void (*g_jinput_get)(uint64_t *, int32_t *);
static uint64_t g_session_max_bytes = 80ull * 1024ull * 1024ull;

static uint8_t session_merge_snap(uint8_t cur, uint8_t incoming) {
    if (cur == 1 || incoming == 1) return 1;
    if (cur == 2 || incoming == 2) return 2;
    return 0;
}

void riseaim_session_note_snap(uint64_t frame, uint8_t state) {
    if (!InterlockedCompareExchange(&riseaim_session_enabled, 0, 0) || !g_session)
        return;
    SessionArena *a = g_session;
    AcquireSRWLockExclusive(&a->lock);
    if (a->snap_frame == frame) {
        a->snap_state = session_merge_snap(a->snap_state, state);
    } else if (frame > a->snap_frame || a->snap_frame == 0) {
        a->snap_frame = frame;
        a->snap_state = state;
    }
    if (a->has_staging && a->staging.frame == frame)
        a->staging.snap_state = session_merge_snap(a->staging.snap_state, state);
    ReleaseSRWLockExclusive(&a->lock);
}

void riseaim_session_add_mouse_dx(uint64_t frame, float dx) {
    if (dx == 0.0f || !InterlockedCompareExchange(&riseaim_session_enabled, 0, 0) || !g_session)
        return;
    SessionArena *a = g_session;
    AcquireSRWLockExclusive(&a->lock);
    if (a->mouse_frame != frame) {
        a->mouse_frame = frame;
        a->mouse_dx_acc = dx;
    } else {
        a->mouse_dx_acc += dx;
    }
    if (a->has_staging && a->staging.frame == frame)
        a->staging.mouse_dx_sum = a->mouse_dx_acc;
    ReleaseSRWLockExclusive(&a->lock);
}

static void session_push_ring_locked(SessionArena *a, const SessionSample *s) {
    if (a->write_idx - a->read_idx < SESSION_RING_CAP) {
        a->ring[a->write_idx & SESSION_RING_MASK] = *s;
        MemoryBarrier();
        a->write_idx++;
    } else {
        a->dropped++;
    }
    if ((a->write_idx - a->last_signaled) >= SESSION_FLUSH_FRAMES) {
        a->last_signaled = a->write_idx;
        if (g_jevent) SetEvent(g_jevent);
    }
}

void riseaim_session_sample_ex(uint32_t p, uint32_t cam, bool from_game_thread) {
    if (!InterlockedCompareExchange(&riseaim_session_enabled, 0, 0) || !g_session || !g_jpresent)
        return;
    SessionArena *a = g_session;
    uint64_t fnow = *g_jpresent;
    if (from_game_thread) {
        if (a->cached_lp_frame != fnow) {
            a->cached_lp = local_player();
            a->cached_lp_frame = fnow;
        }
        if (a->cached_lp && p != a->cached_lp)
            return;
    }
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    uint64_t qpc = (uint64_t)q.QuadPart;

    SessionSample cur;
    memset(&cur, 0, sizeof cur);
    cur.frame = fnow;
    cur.t_ms = (qpc >= a->start_qpc && g_jqpc_freq > 0)
        ? (uint64_t)((qpc - a->start_qpc) * 1000ull / (uint64_t)g_jqpc_freq)
        : 0;
    const char *ctx = g_jctx ? g_jctx() : NULL;
    snprintf(cur.ctx, sizeof cur.ctx, "%s", (ctx && ctx[0]) ? ctx : "UNKNOWN");
    cur.weapon = g_jweapon ? (int16_t)g_jweapon() : (int16_t)-1;

    int32_t sticks[4] = {0, 0, 0, 0};
    uint64_t buttons = 0;
    if (g_jinput_get) g_jinput_get(&buttons, sticks);

    uint8_t flags = 0;
    if ((GetAsyncKeyState('W') & 0x8000) != 0 || sticks[1] > 0) flags |= SS_IN_W;
    if ((GetAsyncKeyState('A') & 0x8000) != 0 || sticks[0] < 0) flags |= SS_IN_A;
    if ((GetAsyncKeyState('S') & 0x8000) != 0 || sticks[1] < 0) flags |= SS_IN_S;
    if ((GetAsyncKeyState('D') & 0x8000) != 0 || sticks[0] > 0) flags |= SS_IN_D;

    bool phys_aim = keymap_is_down(KM_WEAPON_R) != 0;
    bool player_ok = heap(p) && readable(p, 0x2510u);
    uint32_t resolved_cam = 0;

    if (player_ok) {
        flags |= SS_PLAYER_OK;
        if (*(const volatile uint8_t *)G(p + 0x114cu)) flags |= SS_DRAWN;
        if (phys_aim || (WORD(p + 0x13f4u) & 0x8000u)) flags |= SS_AIMING;
        cur.act_st = HALF(p + 0x2506u);
        cur.act_no = HALF(p + 0x250au);
        cur.aim_yaw = HALF(p + 0x14a0u);
        cur.body_facing = HALF(p + 0x0fecu);
        if (valid_cam_for(cam, p)) {
            resolved_cam = cam;
        } else {
            uint32_t cand = aim_strafe_cached_cam();
            if (valid_cam_for(cand, p)) resolved_cam = cand;
        }
    } else if (phys_aim) {
        flags |= SS_AIMING;
    }

    AcquireSRWLockExclusive(&a->lock);
    if (player_ok) {
        if (resolved_cam) {
            a->cached_cam = resolved_cam;
        } else if (valid_cam_for(a->cached_cam, p)) {
            resolved_cam = a->cached_cam;
        }
        if (resolved_cam) {
            flags |= SS_CAM_VALID;
            cur.cam_now = HALF(resolved_cam + 0x9e4u);
            cur.cam_target = HALF(resolved_cam + 0x9ecu);
            cur.cam_extra = HALF(resolved_cam + 0x9dcu);
        }
    }
    cur.flags = flags;

    if (from_game_thread)
        a->last_game_frame = cur.frame;
    cur.snap_state = (a->snap_frame == cur.frame) ? a->snap_state : 0;
    cur.mouse_dx_sum = (a->mouse_frame == cur.frame) ? a->mouse_dx_acc : 0.0f;

    if (a->has_staging) {
        if (cur.frame < a->staging.frame) {
            ReleaseSRWLockExclusive(&a->lock);
            return;
        }
        if (cur.frame > a->staging.frame) {
            session_push_ring_locked(a, &a->staging);
            a->staging = cur;
        } else {
            cur.snap_state = session_merge_snap(a->staging.snap_state, cur.snap_state);
            if (a->mouse_frame == cur.frame)
                cur.mouse_dx_sum = a->mouse_dx_acc;
            else
                cur.mouse_dx_sum = a->staging.mouse_dx_sum;
            if (!(cur.flags & SS_CAM_VALID) && (a->staging.flags & SS_CAM_VALID)) {
                cur.flags |= SS_CAM_VALID;
                cur.cam_now = a->staging.cam_now;
                cur.cam_target = a->staging.cam_target;
                cur.cam_extra = a->staging.cam_extra;
            }
            a->staging = cur;
        }
    } else {
        a->staging = cur;
        a->has_staging = 1;
    }
    ReleaseSRWLockExclusive(&a->lock);
}

void riseaim_session_sample(uint32_t p, uint32_t cam) {
    riseaim_session_sample_ex(p, cam, true);
}

static HANDLE session_open_csv(SessionArena *a) {
    jump_ensure_dir(g_jdir);
    static const char hdr[] =
        "frame,t_ms,ctx,weapon,drawn,aiming,act,aim,body,cam_now,cam_target,cam_extra,"
        "in_W,in_A,in_S,in_D,mouse_dx_sum,snap_state\r\n";
    for (int extra = 0; extra < 100; extra++) {
        int n;
        if (a->file_part == 0 && extra == 0) {
            n = snprintf(a->cur_path, sizeof a->cur_path, "%s\\session_%s.csv",
                         g_jdir, a->session_ts);
        } else if (a->file_part > 0 && extra == 0) {
            n = snprintf(a->cur_path, sizeof a->cur_path, "%s\\session_%s_%u.csv",
                         g_jdir, a->session_ts, a->file_part);
        } else {
            n = snprintf(a->cur_path, sizeof a->cur_path, "%s\\session_%s_%u_%d.csv",
                         g_jdir, a->session_ts, a->file_part, extra);
        }
        if (n <= 0 || (size_t)n >= sizeof a->cur_path) return INVALID_HANDLE_VALUE;
        HANDLE h = CreateFileA(a->cur_path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                               CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            DWORD written = 0;
            WriteFile(h, hdr, (DWORD)(sizeof hdr - 1), &written, NULL);
            a->file_bytes = (uint64_t)written;
            return h;
        }
        if (GetLastError() != ERROR_FILE_EXISTS)
            return INVALID_HANDLE_VALUE;
    }
    return INVALID_HANDLE_VALUE;
}

static void session_flush_buf(SessionArena *a, HANDLE f) {
    if (!a->write_buf_len) {
        a->pending_flush_rows = 0;
        return;
    }
    if (f != INVALID_HANDLE_VALUE) {
        size_t off = 0;
        while (off < a->write_buf_len) {
            DWORD chunk = (DWORD)(a->write_buf_len - off);
            DWORD written = 0;
            if (!WriteFile(f, a->write_buf + off, chunk, &written, NULL) || !written)
                break;
            off += written;
            a->file_bytes += written;
        }
    }
    a->write_buf_len = 0;
    a->pending_flush_rows = 0;
}

static void session_drain(SessionArena *a, HANDLE *pf) {
    for (;;) {
        SessionSample batch[64];
        size_t count = 0;
        AcquireSRWLockExclusive(&a->lock);
        while (count < 64 && a->read_idx < a->write_idx) {
            batch[count++] = a->ring[a->read_idx & SESSION_RING_MASK];
            a->read_idx++;
        }
        ReleaseSRWLockExclusive(&a->lock);
        if (!count) break;

        for (size_t i = 0; i < count; i++) {
            const SessionSample *s = &batch[i];
            char c0[16] = "", c1[16] = "", c2[16] = "";
            if (s->flags & SS_CAM_VALID) {
                snprintf(c0, sizeof c0, "%u", s->cam_now);
                snprintf(c1, sizeof c1, "%u", s->cam_target);
                snprintf(c2, sizeof c2, "%u", s->cam_extra);
            }
            char line[256];
            int n = snprintf(
                line, sizeof line,
                "%" PRIu64 ",%" PRIu64 ",%s,%d,%u,%u,%u:%u,%u,%u,%s,%s,%s,%u,%u,%u,%u,%.3f,%u\r\n",
                s->frame, s->t_ms, s->ctx, (int)s->weapon,
                (unsigned)((s->flags & SS_DRAWN) != 0),
                (unsigned)((s->flags & SS_AIMING) != 0),
                s->act_st, s->act_no, s->aim_yaw, s->body_facing,
                c0, c1, c2,
                (unsigned)((s->flags & SS_IN_W) != 0),
                (unsigned)((s->flags & SS_IN_A) != 0),
                (unsigned)((s->flags & SS_IN_S) != 0),
                (unsigned)((s->flags & SS_IN_D) != 0),
                (double)s->mouse_dx_sum,
                (unsigned)s->snap_state);
            if (n <= 0 || n >= (int)sizeof line) continue;

            if (*pf == INVALID_HANDLE_VALUE) {
                *pf = session_open_csv(a);
                if (*pf == INVALID_HANDLE_VALUE && g_jhost && g_jhost->log)
                    g_jhost->log("[riseaim/trace] failed to open session CSV in %s\n", g_jdir);
            }
            if (*pf != INVALID_HANDLE_VALUE &&
                a->file_bytes + a->write_buf_len + (uint64_t)n > g_session_max_bytes) {
                session_flush_buf(a, *pf);
                CloseHandle(*pf);
                a->file_part++;
                *pf = session_open_csv(a);
                if (g_jhost && g_jhost->log) {
                    g_jhost->log("[riseaim/trace] session_rotate file=%s part=%u\n",
                                 a->cur_path, a->file_part);
                }
            }
            if (a->write_buf_len + (size_t)n > SESSION_WRITE_BUF_SZ)
                session_flush_buf(a, *pf);
            memcpy(a->write_buf + a->write_buf_len, line, (size_t)n);
            a->write_buf_len += (size_t)n;
            a->pending_flush_rows++;
            a->rows_written++;
            if (a->pending_flush_rows >= SESSION_FLUSH_FRAMES)
                session_flush_buf(a, *pf);
        }
    }
}

static DWORD WINAPI session_worker(void *unused) {
    (void)unused;
    SessionArena *a = g_session;
    HANDLE f = session_open_csv(a);
    if (f == INVALID_HANDLE_VALUE && g_jhost && g_jhost->log)
        g_jhost->log("[riseaim/trace] failed to open session CSV in %s\n", g_jdir);
    else if (g_jhost && g_jhost->log)
        g_jhost->log("[riseaim/trace] session_open file=%s\n", a->cur_path);

    InterlockedExchange(&riseaim_session_enabled, 1);

    uint64_t last_poll_frame = UINT64_MAX;
    for (;;) {
        bool strafe_on = aim_strafe_is_active() != 0;
        uint64_t cur_frame = *g_jpresent;
        uint64_t last_game = 0;
        AcquireSRWLockExclusive(&a->lock);
        last_game = a->last_game_frame;
        ReleaseSRWLockExclusive(&a->lock);
        bool game_active = strafe_on && last_game > 0 && cur_frame <= last_game + 2;

        WaitForSingleObject(g_jevent, game_active ? 10 : 1);
        if (!InterlockedCompareExchange(&g_jstop, 0, 0)) {
            cur_frame = *g_jpresent;
            AcquireSRWLockExclusive(&a->lock);
            last_game = a->last_game_frame;
            ReleaseSRWLockExclusive(&a->lock);
            if ((!strafe_on || last_game == 0 || cur_frame > last_game + 2) &&
                cur_frame != last_poll_frame) {
                last_poll_frame = cur_frame;
                uint32_t p = local_player();
                uint32_t cam = p ? aim_strafe_cached_cam() : 0;
                riseaim_session_sample_ex(p, cam, false);
            }
        }
        session_drain(a, &f);
        if (InterlockedCompareExchange(&g_jstop, 0, 0)) {
            session_drain(a, &f);
            session_flush_buf(a, f);
            break;
        }
    }
    if (f != INVALID_HANDLE_VALUE) {
        CloseHandle(f);
        f = INVALID_HANDLE_VALUE;
    }
    if (g_jhost && g_jhost->log) {
        g_jhost->log("[riseaim/trace] session_stop rows=%" PRIu64 " dropped=%" PRIu64 " file=%s\n",
                     a->rows_written, a->dropped, a->cur_path);
    }
    return 0;
}

void riseaim_jump_trace_start(const MhguHost *h) {
    if (!h || !h->module_dir) return;
    char ini[MAX_PATH];
    if (snprintf(ini, sizeof ini, "%s\\rise_aim.ini", h->module_dir) >= (int)sizeof ini) return;
    int trace_always = (int)GetPrivateProfileIntA("RiseAim", "trace_always", 0, ini);
    int trace_on_jump = (int)GetPrivateProfileIntA("RiseAim", "trace_on_jump", 0, ini);
    if (trace_always <= 0 && trace_on_jump <= 0)
        return;
    if (!sym_port_accepted())
        return;

    HMODULE exe = GetModuleHandleW(NULL);
    g_jpresent = (void *)GetProcAddress(exe, "g_present_count");
    g_jctx = (void *)GetProcAddress(exe, "input_view_context");
    g_jweapon = (void *)GetProcAddress(exe, "input_view_weapon");
    g_jinput_get = (void *)GetProcAddress(exe, "input_get");
    if (!g_jpresent || !g_jctx || !g_jweapon)
        return;

    aim_strafe_bind_mouse_readonly();

    char raw_dir[MAX_PATH] = "";
    GetPrivateProfileStringA("RiseAim", "trace_dir", "", raw_dir, sizeof raw_dir, ini);
    if (raw_dir[0]) {
        DWORD n = ExpandEnvironmentStringsA(raw_dir, g_jdir, sizeof g_jdir);
        if (!n || n >= sizeof g_jdir) return;
    } else {
        char base[MAX_PATH];
        DWORD len = GetEnvironmentVariableA("LOCALAPPDATA", base, sizeof base);
        if (!len || len >= sizeof base) return;
        if (snprintf(g_jdir, sizeof g_jdir, "%s\\MHGU", base) >= (int)sizeof g_jdir) return;
    }
    size_t dlen = strlen(g_jdir);
    while (dlen > 3 && (g_jdir[dlen - 1] == '\\' || g_jdir[dlen - 1] == '/'))
        g_jdir[--dlen] = '\0';

    LARGE_INTEGER freq;
    QueryPerformanceFrequency(&freq);
    g_jqpc_freq = freq.QuadPart;

    if (trace_always > 0) {
        g_session = (SessionArena *)VirtualAlloc(NULL, sizeof(SessionArena),
                                                 MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!g_session) return;
        InitializeSRWLock(&g_session->lock);
        LARGE_INTEGER start_q;
        QueryPerformanceCounter(&start_q);
        g_session->start_qpc = (uint64_t)start_q.QuadPart;
        SYSTEMTIME st;
        GetLocalTime(&st);
        snprintf(g_session->session_ts, sizeof g_session->session_ts,
                 "%04u%02u%02u_%02u%02u%02u",
                 st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

        g_jhost = h;
        g_jstop = 0;
        g_jevent = CreateEventW(NULL, FALSE, FALSE, NULL);
        g_jthread = g_jevent ? CreateThread(NULL, 0, session_worker, NULL, 0, NULL) : NULL;
        if (!g_jthread) {
            if (g_jevent) { CloseHandle(g_jevent); g_jevent = NULL; }
            VirtualFree(g_session, 0, MEM_RELEASE);
            g_session = NULL;
            return;
        }
        if (h->log) {
            h->log("[riseaim/trace] mode=always dir=%s flush=%u max_mb=%u%s\n",
                   g_jdir, SESSION_FLUSH_FRAMES,
                   (unsigned)(g_session_max_bytes / (1024ull * 1024ull)),
                   trace_on_jump > 0 ? " (trace_on_jump suppressed)" : "");
        }
        return;
    }

    g_jump = (JumpArena *)VirtualAlloc(NULL, sizeof(JumpArena), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!g_jump) return;

    LARGE_INTEGER t0, t1;
    QueryPerformanceCounter(&t0);
    for (int i = 0; i < 1000; i++) {
        LARGE_INTEGER q;
        QueryPerformanceCounter(&q);
        JumpSample dummy = {
            .frame = (uint64_t)(i + 1),
            .pending_counts = 0.0f,
            .fps = 150.0f,
            .act_st = 2,
            .act_no = 16,
            .aim_yaw = (uint16_t)(i * 5),
            .body_facing = (uint16_t)(i * 5),
            .cam_now = 25000,
            .cam_target = 25000,
            .cam_extra = 25000,
            .flags = JS_CTX_FIELD | JS_WEAPON_HBG | JS_DRAWN | JS_HOLDING_AIM | JS_CAM_VALID | JS_PENDING_VALID,
        };
        jump_commit_sample(dummy, (uint64_t)q.QuadPart, false);
    }
    QueryPerformanceCounter(&t1);
    double overhead_us = g_jqpc_freq > 0
        ? (double)(t1.QuadPart - t0.QuadPart) * 1000000.0 / ((double)g_jqpc_freq * 1000.0)
        : 0.0;

    memset(g_jump, 0, sizeof(JumpArena));

    char env_probe[8];
    bool probe_only = GetPrivateProfileIntA("RiseAim", "ProbeOnly", 1, ini) != 0;
    if (GetEnvironmentVariableA("MHGU_RISEAIM_PROBE_ONLY", env_probe, sizeof env_probe) > 0)
        probe_only = atoi(env_probe) != 0;
    g_jexpect_strafe = !probe_only && (int)GetPrivateProfileIntA("RiseAim", "aim_strafe", 1, ini) >= 1;

    g_jhost = h;
    g_jstop = 0;
    g_jevent = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_jthread = g_jevent ? CreateThread(NULL, 0, jump_worker, NULL, 0, NULL) : NULL;
    if (!g_jthread) {
        if (g_jevent) { CloseHandle(g_jevent); g_jevent = NULL; }
        VirtualFree(g_jump, 0, MEM_RELEASE);
        g_jump = NULL;
        return;
    }

    if (h->log) {
        h->log("[riseaim/trace] overhead_us=%.2f ring=%u bytes=%u dir=%s\n",
               overhead_us, JUMP_RING_CAP, (unsigned)sizeof(g_jump->ring), g_jdir);
    }
}

void riseaim_jump_trace_stop(void) {
    if (g_session) {
        InterlockedExchange(&riseaim_session_enabled, 0);
        AcquireSRWLockExclusive(&g_session->lock);
        if (g_session->has_staging) {
            session_push_ring_locked(g_session, &g_session->staging);
            g_session->has_staging = 0;
        }
        ReleaseSRWLockExclusive(&g_session->lock);
        InterlockedExchange(&g_jstop, 1);
        if (g_jevent) SetEvent(g_jevent);
        if (g_jthread) {
            WaitForSingleObject(g_jthread, 3000);
            CloseHandle(g_jthread);
            g_jthread = NULL;
        }
        if (g_jevent) {
            CloseHandle(g_jevent);
            g_jevent = NULL;
        }
        VirtualFree(g_session, 0, MEM_RELEASE);
        g_session = NULL;
        return;
    }
    if (!g_jump) return;
    InterlockedExchange(&riseaim_jump_enabled, 0);
    InterlockedExchange(&g_jstop, 1);
    if (g_jevent) SetEvent(g_jevent);
    if (g_jthread) {
        WaitForSingleObject(g_jthread, 2000);
        CloseHandle(g_jthread);
        g_jthread = NULL;
    }
    if (g_jevent) {
        CloseHandle(g_jevent);
        g_jevent = NULL;
    }
    VirtualFree(g_jump, 0, MEM_RELEASE);
    g_jump = NULL;
}
#endif
#else
/* Separate test-only DLL. verify_aim_stop.py arms a fixed seven-frame
 * schedule before release. No file polling or Win32 pointer acceleration. */
typedef struct {
    volatile LONG ready;
    int32_t counts, jitter, fps_sign;
    uint64_t release;
    volatile LONG delivered;
    int32_t sent[7], target_fps[7];
    unsigned int pulse_action;
} ReleaseInput;
static ReleaseInput *schedule;
static HANDLE mapping;
static void (*add_mouse)(float, float), (*set_fps)(float), (*call_next)(Cpu *, uint32_t);
static bool (*set_outer)(uint32_t, uint32_t);
static volatile uint64_t *counter;
static uint64_t last_frame;
static bool fps_changed;
static const uint32_t local_test = 0x47bcd0;
#ifdef RISEAIM_SNAP_TEST
/* Independent test observer inside the production outer hook. Seed only
 * before the press, then record the native result with the game thread. */
static const uint32_t body_turn = 0x4807a0;
static const MhguHost *test_host;
static bool (*set_inner)(uint32_t, uint32_t);
static void (*original)(Cpu *, uint32_t);
static bool observing, saw_press;
static void snap_observe(Cpu *c) {
    uint32_t p = c->r[0];
    if (InterlockedCompareExchange(&schedule->ready, 0, 0) != 4 || p != schedule->pulse_action) {
        original(c, body_turn);
        return;
    }
    uint8_t *a = (uint8_t *)(uintptr_t)(0x10000000000ull + p);
    bool down = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
    if (down) saw_press = true;
    uint32_t *body = (void *)(a + 0xfec), *aim = (void *)(a + 0x14a0);
    unsigned before = (uint16_t)*body;
    original(c, body_turn);
    if (!saw_press) *body = (uint16_t)(*aim + 0x7900);
    test_host->log("[snap-test] %llu %u %u %u %u %u %u %u %.9g %.9g\n",
        (unsigned long long)*counter, (unsigned)down, before, (unsigned)(uint16_t)*body,
        (unsigned)(uint16_t)*aim, *(uint16_t *)(a + 0x13fe) & 15u,
        (unsigned)*(uint16_t *)(a + 0x2506), (unsigned)*(uint16_t *)(a + 0x250a),
        (double)*(float *)(a + 0x40), (double)*(float *)(a + 0x48));
}
#endif
static void feed(Cpu *c) {
    uint32_t player = c->r[0];
    call_next(c, local_test);
    if (c->r[0] != 1 || !schedule)
        return;
    LONG mode = InterlockedCompareExchange(&schedule->ready, 0, 0);
    if (mode == 4) return;
    if (!mode) {
        if (fps_changed) {
            set_fps(150);
            fps_changed = false;
        }
        return;
    }
    uint64_t frame = *counter, release = schedule->release;
    if (mode == 3) {
        if (frame != last_frame && frame >= release && frame - release < 60) {
            last_frame = frame;
            add_mouse((float)schedule->counts, 0);
            InterlockedIncrement(&schedule->delivered);
        }
        return;
    }
    if (frame == last_frame || frame + 3 < release)
        return;
    last_frame = frame;
    if (frame > release + 3) {
        if (fps_changed) {
            set_fps(150);
            fps_changed = false;
        }
        return;
    }
    int i = (int)(frame + 3 - release), offset = i - 3;
    int counts = (mode == 2 ? offset == 0 : offset >= 0) ? schedule->counts : 0;
    if (offset && abs(offset) <= schedule->jitter)
        counts += (i & 1) ? 1 : -1;
    int fps = 150 + ((i & 1) ? 3 : -3) * schedule->fps_sign;
    if (schedule->fps_sign) {
        set_fps((float)fps);
        fps_changed = true;
    }
    if (counts) {
        if (mode == 2) {
            const uint8_t *actor = (const uint8_t *)(uintptr_t)(0x10000000000ull + player);
            schedule->pulse_action = ((unsigned)*(const uint16_t *)(actor + 0x2506) << 16) |
                                     *(const uint16_t *)(actor + 0x250a);
        }
        add_mouse((float)counts, 0);
    }
    schedule->sent[i] = counts;
    schedule->target_fps[i] = fps;
    InterlockedOr(&schedule->delivered, 1 << i);
}
static void release_stop(void) {
#ifdef RISEAIM_SNAP_TEST
    if (observing) set_inner(body_turn, 0);
#endif
    set_outer(local_test, 0);
    if (fps_changed)
        set_fps(150);
    UnmapViewOfFile(schedule);
    CloseHandle(mapping);
}
/* Install on the same game build, after dispatch_init has loaded its table. */
static DWORD WINAPI release_install(void *unused) {
    (void)unused;
    HMODULE exe = GetModuleHandleW(NULL);
    void *(*find)(uint32_t) = (void *)GetProcAddress(exe, "dispatch_lookup");
    uint32_t (*reg)(const char *, void (*)(Cpu *)) = (void *)GetProcAddress(exe, "hle_register");
    for (int i = 0; i < 3000; i++) {
        if (find(local_test)) {
            set_outer(local_test, reg("riseaim:release_input", feed));
#ifdef RISEAIM_SNAP_TEST
            uint32_t (*inner)(uint32_t) = (void *)GetProcAddress(exe, "fnhook_get");
            if (inner && !inner(body_turn) && find(body_turn))
                observing = set_inner(body_turn, reg("riseaim:test_body_turn", snap_observe));
#endif
            break;
        }
        Sleep(10);
    }
    return 0;
}
MHGU_ENGINE_MODULE_EXPORT const uint32_t mhgu_engine_module_api = MHGU_ENGINE_MODULE_API;
MHGU_ENGINE_MODULE_EXPORT bool mhgu_engine_module_entry(const MhguHost *h, MhguEngineModule *out) {
    out->name = "Rise Aim release input fixture";
    out->shutdown = NULL;
    char name[80], flag[4];
    if (GetEnvironmentVariableA("MHGU_RELEASE_INPUT", flag, sizeof flag) != 1 || strcmp(flag, "1"))
        return true;
    if (!sym_port_accepted())
        return false;
    HMODULE exe = GetModuleHandleW(NULL);
    add_mouse = (void *)GetProcAddress(exe, "mousecam_add");
#ifdef RISEAIM_SNAP_TEST
    test_host = h;
    set_inner = (void *)GetProcAddress(exe, "fnhook_set");
    original = (void *)GetProcAddress(exe, "fnhook_call_original");
    if (!set_inner || !original) return false;
#endif
    set_fps = (void *)GetProcAddress(exe, "config_set_live_fps");
    counter = (void *)GetProcAddress(exe, "g_present_count");
    call_next = (void *)GetProcAddress(exe, "fnhook_call_next");
    set_outer = (void *)GetProcAddress(exe, "fnhook_set_outer");
    if (!add_mouse || !set_fps || !counter || !call_next || !set_outer ||
        !GetProcAddress(exe, "dispatch_lookup") || !GetProcAddress(exe, "hle_register"))
        return false;
    snprintf(name, sizeof name, "Local\\RiseAimRelease-%lu", (unsigned long)GetCurrentProcessId());
    mapping = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 4096, name);
    if (!mapping)
        return false;
    schedule = MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, 4096);
    if (!schedule) {
        CloseHandle(mapping);
        return false;
    }
    HANDLE thread = CreateThread(NULL, 0, release_install, NULL, 0, NULL);
    if (!thread) {
        UnmapViewOfFile(schedule);
        CloseHandle(mapping);
        return false;
    }
    CloseHandle(thread);
    out->shutdown = release_stop;
    return true;
}
#endif
