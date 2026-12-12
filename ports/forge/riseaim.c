/* Rise Aim — controller plugin for Monster Hunter Generations Ultimate 1.4.0.
 * This is a Forge plugin, with no host-side injection, loader or game assets.
 * Uses the supported in-game extension API on Recomp and on emulators.
 * Layout references: this repository's src/aim_strafe.c and src/reload_wheel.c,
 * MHGURecomp 0.22.2 runtime/hle/input_view.c and runtime/actions.c.
 */
#include "api.h"
#include "controls.h"

#ifndef RISE_RECOMP
#error Select either the Recomp or the emulator build
#endif
#define VERSION "0.1.0"
#if RISE_RECOMP
#define HOST "Android"
#else
#define HOST "Emulator"
#endif
#define TITLE "Rise Aim " HOST " " VERSION
#define U8(p,k)  (*(volatile uint8_t *)((uintptr_t)(p)+(k)))
#define U16(p,k) (*(volatile uint16_t *)((uintptr_t)(p)+(k)))
#define U32(p,k) (*(volatile uint32_t *)((uintptr_t)(p)+(k)))
#define F32(p,k) (*(volatile float *)((uintptr_t)(p)+(k)))

/* Guest event identities are given in the reference layout used by Recomp.
 * Always use Forge's current module base, including when the emulator moves it. */
enum {
    GAME_BASE=0x200000u, RODATA=0x15f2000u, DATA=0x192f000u, END=0x2347000u,
    OPTIONS=0x1a97f78u, SHOT=0x138b238u,
    GAMEPLAY=0x5de4b0u, LOCAL_HBG=0x137eb58u, TOWN=0x48d1f0u, FIELD=0x86eeecu,
    HEADING=0x47f678u, ROOT=0x73a5bcu, ANIM=0xb54a68u, ACTION=0x4831e0u,
    TRANSITION=0x4ab670u, RETICLE=0x138bb1cu,
    BODY_YAW=0xfecu, AIM_YAW=0x14a0u, LOCAL_FLAG=0x13ccu,
    DRAWN=0x114cu, HELD=0x13f4u, ACTION_TYPE=0x2506u, ACTION_ID=0x250au,
    PLAYER_FLAGS=0x4bcu, BLOCKED=0x2020u, BAR_FLAGS=0x2770u,
    AMMO_NOW=0x2b82u, AMMO_MAX=0x2b84u, AIM_PITCH=0x14b8u, AIM_PITCH_COPY=0x14bcu
};
typedef uint32_t Word;
typedef Word (*Event)(Word,Word,Word,Word);
#define ARGS Word p, Word b, Word c, Word d
#define NEXT(cb) cb(p,b,c,d)

static Event gamepad_next, hbg_next, town_next, field_next, direction_next, root_next;
static Event anim_next, action_next, transition_next, reticle_next, shot_next;
static Options options=DEFAULT_OPTIONS;
static Word base;
static bool ready, attempted;
static unsigned installed;
static struct {
    Word player, last_seen, field_seen, tick;
    Hunter h;
    PadState buttons;
    uint16_t stick_offset;
    bool sampled, moving, lateral;
    bool field, menu, stopped, observed, saw_aim, saw_move, saw_lateral;
    bool saw_walk, saw_root, saw_anim, saw_reload, saw_shot;
} state;

static inline bool pointer_ok(Word p) {
    return p >= 0x10000u && p < 0xfffe0000u && !(p & 3u);
}
static inline Word game(Word addr) { return base + (addr-GAME_BASE); }
static bool supported(void) {
    base=forge_mem_getMainTextAddr();
    if (!pointer_ok(base) || base > 0xfc000000u || (base & 4095u)) return false;
    if (forge_mem_getMainDataAddr()!=game(DATA) ||
        forge_mem_getMainRodataAddr()!=game(RODATA)) return false;
    /* Like the Windows module, check for relocated, writable data. Check the
     * range, not the identity of unconfirmed singleton references. Never
     * follow pointers from these three slots. */
    Word a=U32(game(0x1a38bb4u),0), b=U32(game(0x1a38d80u),0), c=U32(game(0x1a38d88u),0);
    return !((a|b|c) & 3u) && a!=b && b!=c && a!=c &&
           a>=game(DATA) && b>=game(DATA) && c>=game(DATA) &&
           a<game(END) && b<game(END) && c<game(END);
}
static void forget_player(void) {
    state.player=0;
    state.stopped=false;
    state.sampled=false;
    state.buttons=(PadState){0};
}
static inline bool active(void) {
    return ready && options.enabled && !state.menu && state.player &&
           state.tick-state.last_seen<=1u && state.field && state.tick-state.field_seen<=1u;
}
static inline bool mine(Word p) {
    return active() && p==state.player && (U8(p,LOCAL_FLAG)&1u);
}
static inline bool aiming(Word p) {
    if (!options.strafe || !mine(p) || !U8(p,DRAWN) || state.h.bar ||
        state.h.selecting || (U32(p,PLAYER_FLAGS)&BLOCKED)) return false;
    Word mask=state.h.dash_zr ? MB_ZR : MB_R;
#if RISE_RECOMP
    mask|=MB_WEAPON_R;
#endif
    bool held=(U32(p,HELD)&mask)!=0 || (options.controls && state.buttons.aim);
    if (held) state.saw_aim=true;
    return held;
}
static inline bool walking(Word p) {
    bool walk=aiming(p) && U16(p,ACTION_TYPE)==2 && U16(p,ACTION_ID)==16;
    if (walk) state.saw_walk=true;
    return walk;
}
static inline bool blending(Word p) {
    if (!state.stopped || p!=state.player) return false;
    if (aiming(p) && U16(p,ACTION_TYPE)==1 && U16(p,ACTION_ID)==0x2e) return true;
    state.stopped=false;
    return false;
}
static bool movement(Word p, uint16_t *yaw) {
    if (!state.sampled) {
        float x=0,y=0;
        forge_input_getStickL(&x,&y);
        state.moving=direction(x,y,&state.stick_offset);
        state.lateral=abs_f(x)>.12f;
        state.sampled=true;
    }
    if (!state.moving) return false;
    *yaw=(uint16_t)(U16(p,AIM_YAW)+state.stick_offset);
    state.saw_move=true;
    if (state.lateral) state.saw_lateral=true;
    return true;
}

/* Sample state only inside the HBG class mapper. Other players and town
 * avatars never replace the local hunter. Never dereference a retained player
 * pointer in an unrelated event; only the snapshot crosses callbacks. */
static Word on_hbg(ARGS) {
    if (ready && pointer_ok(p) && (U8(p,LOCAL_FLAG)&1u)) {
        if (p!=state.player || state.tick-state.last_seen>1u) forget_player();
        state.player=p;
        state.last_seen=state.tick;
        state.observed=true;
        Word flags=U32(p,BAR_FLAGS);
        uint16_t st=U16(p,ACTION_TYPE), id=U16(p,ACTION_ID);
        Word config=U32(game(OPTIONS),0);
        state.h=(Hunter){
            .drawn=U8(p,DRAWN)!=0,
            .empty=U8(p,AMMO_NOW)==0 && U8(p,AMMO_MAX)>0,
            .siege=siege_action(st,id),
            .selecting=(flags&0x100000u)!=0 || selecting_action(st,id),
            .bar=(flags&1u)!=0,
            .restricted=(U32(p,PLAYER_FLAGS)&BLOCKED)!=0,
            .dash_zr=pointer_ok(config) && U8(config,0x446eu)!=0
        };
    }
    return NEXT(hbg_next);
}
static Word on_field(ARGS) {
    state.field=true;
    state.field_seen=state.tick;
    return NEXT(field_next);
}
static Word on_town(ARGS) {
    state.field=false;
    forget_player();
    return NEXT(town_next);
}
static Word on_pad(ARGS) {
    if (!ready) return NEXT(gamepad_next);
    state.menu=forge_graphics_isMenuVisible();
    if (!active() || !options.controls) {
        if (state.player) pause_pad(b,options,&state.buttons);
        return NEXT(gamepad_next);
    }
    Word before=b;
    b=remap(b,state.h,options,&state.buttons);
    if (state.h.drawn && state.h.empty && (b&EW_X) && !(before&EW_X) &&
        state.buttons.draw_or_reload && options.reload && !state.h.siege) state.saw_reload=true;
    Word result=NEXT(gamepad_next);
#if RISE_RECOMP
    /* Recomp's optional split WeaponR reads this additional gameplay bit.
       Switch emulators always use the actual R role selected in the game. */
    if (state.buttons.aim) result|=MB_WEAPON_R;
#endif
    return result;
}
static Word on_heading(ARGS) {
    if (!aiming(p)) return NEXT(direction_next);
    uint16_t st=U16(p,ACTION_TYPE),no=U16(p,ACTION_ID);
    if ((st==1 && no==6) || siege_action(st,no)) return NEXT(direction_next);
    Word yaw=U32(p,AIM_YAW);
    Word result=NEXT(direction_next);
    if (mine(p)) U32(p,AIM_YAW)=yaw;
    return result;
}
static Word on_root(ARGS) {
    if (blending(p)) {
        Word x=U32(p,0x40), z=U32(p,0x48);
        Word result=NEXT(root_next);
        U32(p,0x40)=x;
        U32(p,0x48)=z;
        return result;
    }
    uint16_t yaw;
    if (!walking(p) || !movement(p,&yaw)) return NEXT(root_next);
    state.saw_root=true;
    Word saved=U32(p,BODY_YAW);
    U32(p,BODY_YAW)=yaw;
    Word result=NEXT(root_next);
    U32(p,BODY_YAW)=saved;
    return result;
}
static Word on_anim(ARGS) {
    bool stop=blending(p);
    uint16_t yaw=0;
    if (!stop && (!walking(p) || !movement(p,&yaw))) return NEXT(anim_next);
    uint16_t angle=(uint16_t)(yaw-U16(p,BODY_YAW));
    float x=F32(p,0x40), z=F32(p,0x48);
    Word result=NEXT(anim_next);
    if ((!stop && !angle) || !mine(p) || (U32(p,PLAYER_FLAGS)&BLOCKED)) return result;
    float dx=F32(p,0xee0), dz=F32(p,0xee8);
    if ((dx==0 && dz==0) || x+dx!=F32(p,0x40) || z+dz!=F32(p,0x48)) return result;
    float mx=0,mz=0;
    if (!stop) {
        turn_delta(dx,dz,angle,&mx,&mz);
        state.saw_anim=true;
    }
    F32(p,0xee0)=mx;
    F32(p,0xee8)=mz;
    F32(p,0x40)=x+mx;
    F32(p,0x48)=z+mz;
    return result;
}
static Word on_action(ARGS) {
    if (p==state.player) state.stopped=false;
    if (b!=1 || c!=0x30 || d!=1 || !walking(p)) return NEXT(action_next);
    Word a=U32(p,AIM_PITCH), copy=U32(p,AIM_PITCH_COPY), blend=U32(p,0x638);
    state.stopped=true;
    Word result=action_next(p,1,0x2e,0);
    U32(p,AIM_PITCH)=a;
    U32(p,AIM_PITCH_COPY)=copy;
    U32(p,0x638)=blend;
    return result;
}
static Word on_transition(ARGS) {
    uint16_t yaw=0;
    bool rolling=options.roll && b==1 && c==6 && aiming(p) && movement(p,&yaw);
    bool preserve=!rolling && aimed_shot(b,c) && walking(p);
    Word pitch=0, copy=0, blend=0;
    if (preserve) {
        pitch=U32(p,AIM_PITCH);
        copy=U32(p,AIM_PITCH_COPY);
        blend=U32(p,0x638);
    }
    Word result=NEXT(transition_next);
    if (rolling && mine(p) && U16(p,ACTION_TYPE)==1 && U16(p,ACTION_ID)==6) {
        U32(p,BODY_YAW)=yaw;
        U32(p,AIM_YAW)=yaw;
    } else if (preserve && aiming(p)) {
        U32(p,AIM_PITCH)=pitch;
        U32(p,AIM_PITCH_COPY)=copy;
        U32(p,0x638)=blend;
    }
    return result;
}
/* Keep the sight stable through the first frame of a moving shot. */
static Word on_shot(ARGS) {
    if (!aiming(p) || U16(p,ACTION_TYPE)!=1 || U16(p,ACTION_ID)!=0x2f)
        return NEXT(shot_next);
    Word yaw=U32(p,AIM_YAW), pitch=U32(p,AIM_PITCH), copy=U32(p,AIM_PITCH_COPY);
    Word result=NEXT(shot_next);
    if (aiming(p) && U16(p,ACTION_TYPE)==1 && U16(p,ACTION_ID)==0x2f) {
        U32(p,AIM_YAW)=yaw;
        U32(p,AIM_PITCH)=pitch;
        U32(p,AIM_PITCH_COPY)=copy;
        state.saw_shot=true;
    }
    return result;
}
static Word on_reticle(ARGS) {
    Word result=NEXT(reticle_next);
    return walking(p) ? 1u : result;
}

static bool listen(Word event, Event callback, Event *chain) {
    void *previous=0;
    ForgeHook registration=forge_hook_create((void *)game(event), (void *)callback, &previous);
    *chain=(Event)(previous ? previous : registration.original);
    if (!previous || registration.original!=previous) return false;
    ++installed;
    return true;
}

PUBLIC void init(void) {}
PUBLIC void fini(void) {}
PUBLIC void forge_onLoad(PluginInfo *info) {
    static const char title[]=TITLE;
    if (!info) return;
    info->major=2; info->minor=0; info->patch=0;
    for (unsigned i=0;i<sizeof title;i++) info->name[i]=title[i];
}
PUBLIC void forge_onInit(void) {
    if (attempted) return;
    attempted=true;
    if (!supported()) {
        forge_log(3, "[RiseAim] Unknown game layout. Expected MHGU 1.4.0. Disabled.");
        return;
    }
    /* Forge 2 has no unregister operation. Partial installation remains
       transparent: every modifying handler requires the final ready flag. */
    ready=listen(LOCAL_HBG,on_hbg,&hbg_next) &&
          listen(FIELD,on_field,&field_next) &&
          listen(TOWN,on_town,&town_next) &&
          listen(GAMEPLAY,on_pad,&gamepad_next) &&
          listen(HEADING,on_heading,&direction_next) &&
          listen(ROOT,on_root,&root_next) &&
          listen(ANIM,on_anim,&anim_next) &&
          listen(ACTION,on_action,&action_next) &&
          listen(TRANSITION,on_transition,&transition_next) &&
          listen(RETICLE,on_reticle,&reticle_next) &&
          listen(SHOT,on_shot,&shot_next);
    forge_log(ready ? 1 : 3,"[RiseAim] " TITLE " ready=%u events=%u/11",(unsigned)ready,installed);
}
PUBLIC void forge_onUpdate(float dt) {
    (void)dt;
    if (!ready) return;
    state.tick++;
    state.sampled=false;
    if (state.tick-state.last_seen>1u) forget_player();
    if (state.tick-state.field_seen>1u) state.field=false;
}

PUBLIC void forge_onImGuiRender(void) {
    if (!igCollapsingHeader_TreeNodeFlags(TITLE "###riseaim",0)) return;
    if (!ready) {
        igTextUnformatted(!installed ? "Inactive: check MHGU 1.4.0 and Forge 2." :
                          "Inactive: incomplete setup. Check other input plugins.",0);
        return;
    }
    igTextUnformatted("Ready - MHGU 1.4.0 | Session settings",0);
    igCheckbox("Enabled##riseaim",&options.enabled);
    igCheckbox("Aim strafe##riseaim",&options.strafe);
    igCheckbox("Directional roll##riseaim",&options.roll);
    igCheckbox("Rise controls##riseaim",&options.controls);
    igCheckbox("Draw with fire##riseaim",&options.draw);
    igCheckbox("Reload when empty##riseaim",&options.reload);
    igCheckbox("Siege toggle on A (east)##riseaim",&options.crouch);
    igCheckbox("Swap ZL and ZR##riseaim",&options.swap_triggers);
    igCheckbox("Swap X and Y##riseaim",&options.swap_face);
    igSeparator();
    igTextUnformatted("Observed since launch:",0);
    igTextUnformatted(state.observed ? "HBG detected" : "Waiting for local HBG",0);
    igTextUnformatted(state.saw_aim ? "Aim: yes" : "Aim: waiting",0);
    igTextUnformatted(state.saw_walk ? "Aim walk: yes" : "Aim walk: waiting",0);
    igTextUnformatted(state.saw_move ? "Movement: yes" : "Movement: waiting",0);
    igTextUnformatted(state.saw_lateral ? "Lateral input: yes" : "Lateral input: waiting",0);
    igTextUnformatted(state.saw_root ? "Root motion: yes" : "Root motion: waiting",0);
    igTextUnformatted(state.saw_anim ? "Animation: yes" : "Animation: waiting",0);
    igTextUnformatted(state.saw_reload ? "Reload input: yes" : "Reload input: waiting",0);
    igTextUnformatted(state.saw_shot ? "Aimed shot: yes" : "Aimed shot: waiting",0);
}
