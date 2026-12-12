/* Link against the unmodified MHGURecomp runtime. Only our own compiled
 * plugin runs. A small test double supplies the Forge API and synthetic
 * inputs. The original game, saves, keys and devices are never opened.
 * Build with MHGU_NO_JIT so the host test uses the portable interpreter. */
#include "rt.h"
#include "interp.h"
#include "mods.h"
#include "arcmerge.h"
#include <assert.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/mman.h>
#endif

#define COUNT(a) (sizeof(a)/sizeof((a)[0]))
#define PLAYER 0x08010000u
#define STACK  0x080f0000u
#define META   0x08020000u
#define CONFIG 0x08030000u
#define ARENA  0x08100000u
#define STUB   (HLE_BASE+0x20000u)

static const char *imports[]={
    "forge_mem_getMainTextAddr", "forge_mem_getMainRodataAddr", "forge_mem_getMainDataAddr",
    "forge_hook_create", "forge_log", "forge_graphics_isMenuVisible", "forge_input_getStickL",
    "igCollapsingHeader_TreeNodeFlags", "igTextUnformatted", "igSeparator", "igCheckbox"
};
enum {HUNTER, FIELD, TOWN, PAD, HEADING, ROOT, ANIM, ACTION, TRANSITION, RETICLE, SHOT, EVENTS};
static const uint32_t keys[EVENTS]={0x137eb58,0x86eeec,0x48d1f0,0x5de4b0,0x47f678,0x73a5bc,
                                  0xb54a68,0x4831e0,0x4ab670,0x138bb1c,0x138b238};
static uint32_t handlers[EVENTS], samples, bindings, installs, heading, labels;
static bool ready, visible;
static float lx,ly;
static void service(Cpu *c);
const char *g_game_dir="unused";
int arc_overlap(const char *orig,const char *a,const char *b,char *name,size_t n) { abort(); }

void rt_log(const char *fmt, ...) {
    va_list args;
    va_start(args,fmt);
    vfprintf(stderr,fmt,args);
    va_end(args);
}
void rt_fatal_trace(void) { abort(); }
void rt_blame(int code) { assert(code==0); }
void plat_commit(uint64_t addr,uint64_t n) {
    assert(addr>=GUEST_BASE && addr+n<=GUEST_BASE+ARENA);
}
uint64_t plat_now_ns(void) { return 0; }
uint64_t rt_ticks(void) { return 0; }
void rt_svc(Cpu *c,uint32_t imm,uint32_t pc) { abort(); }
void rt_bkpt(Cpu *c,uint32_t imm,uint32_t pc) { abort(); }
void rt_udf(Cpu *c,uint32_t pc) { abort(); }
void rt_thumb(Cpu *c,uint32_t pc) { abort(); }
uint8_t g_fnhook[HLE_BASE/32];
bool fnhook_diverts(uint32_t addr,uint32_t at) { return false; }
bool fnhook_entry_word(uint32_t pc,uint32_t *w) { return false; }
bool mods_code_word(uint32_t pc,uint32_t *w) { return false; }
uint32_t dispatch_function_at(uint32_t addr,uint32_t *next) { *next=0; return 0; }
void mods_patch_module(Module *m,const uint8_t id[32]) { abort(); }
const char *mods_exefs_file(const char *name,char *path,size_t n,
                           bool (*skip)(const char *, const char *)) { abort(); }
bool kernel_mapped(uint64_t addr,uint32_t size) { return addr>=65536 && addr+size<=ARENA; }
uint32_t kernel_heap_size(void) { return 0x100000; }
void forge_guest_fault(uint32_t pc,uint32_t addr,int size,int write,const char *why) {
    rt_log("unexpected guest access %x @ %x (%s)\n",addr,pc,why);
    abort();
}
HostFn hle_lookup_impl(const char *name) {
    for (unsigned i=0;i<COUNT(imports);i++) if (!strcmp(imports[i],name)) return service;
    return NULL;
}
uint32_t hle_register(const char *name, HostFn fn) {
    assert(fn==service);
    for (unsigned i=0;i<COUNT(imports);i++) if (!strcmp(imports[i],name)) {
        bindings |= 1u<<i;
        return HLE_BASE+16*i;
    }
    abort();
}

static void service(Cpu *c) {
    uint32_t *r=c->r, a=r[0], b=r[1], x=r[2], d=r[3];
    switch ((c->pc-HLE_BASE)/16) {
        case 0: r[0]=MAIN_BASE; break;
        case 1: r[0]=0x15f2000; break;
        case 2: r[0]=0x192f000; break;
        case 3: {
            unsigned i=0;
            while (i<EVENTS && keys[i]!=b) ++i;
            assert(i<EVENTS && handlers[i]==0 && interp_owns(x));
            handlers[i]=x;
            ++installs;
            memset(G2H(a),0,24);
            ST32(a,b);
            ST32(a+4,x);
            ST32(a+8,STUB+16*i);
            ST32(d,STUB+16*i);
            break;
        }
        case 4: ready=(a==1 && x==1 && d==EVENTS); break;
        case 5: r[0]=visible; break;
        case 6: ++samples; STF(a,lx); STF(b,ly); break;
        case 7: r[0]=1; break;
        case 8: assert(LD8(a)); ++labels; break;
        case 9: break;
        case 10: r[0]=0; break;
        default: abort();
    }
}
void rt_dispatch(Cpu *c) {
    assert((c->pc&15)==0);
    if (c->pc>=HLE_BASE && c->pc<HLE_BASE+16*COUNT(imports)) {
        service(c);
        return;
    }
    assert(c->pc>=STUB && c->pc<STUB+16*EVENTS);
    uint32_t *r=c->r, p=r[0], button=r[1];
    r[0]=0;
    switch ((c->pc-STUB)/16) {
        case PAD: r[0]=button; break;
        case HEADING: ST32(p+0x14a0,0x5555); break;
        case ROOT: heading=LD32(p+0xfec); break;
        case ANIM:
            STF(p+0xee0,0); STF(p+0xee8,1);
            STF(p+0x48,LDF(p+0x48)+1); break;
        case ACTION:
        case TRANSITION: ST16(p+0x2506,button); ST16(p+0x250a,r[2]); break;
        case SHOT: ST32(p+0x14a0,0x3456); break;
    }
}

static uint32_t call(uint32_t entry,uint32_t a,uint32_t b,uint32_t x,uint32_t d) {
    assert(interp_owns(entry));
    Cpu c={0};
    c.r[0]=a; c.r[1]=b; c.r[2]=x; c.r[3]=d;
    c.pc=entry; c.r[13]=STACK; c.r[14]=HLE_BASE+0xffff0;
    interp_run(&c);
    assert(c.r[13]==STACK);
    return c.r[0];
}
#define EVENT(key) call(handlers[key],PLAYER,0,0,0)
#define BUTTON(word) call(handlers[PAD],0,word,0,0)

int main(void) {
    ModEntry found[4]={0};
    assert(mods_installed(found,4)==1 && found[0].on);
    assert(!strcmp(found[0].name,"RiseAim"));
    char rom[1024], plugin[1200];
    assert(mods_romfs_of(found[0].name,rom,sizeof rom));
    snprintf(plugin,sizeof plugin,"%s/nativeNX/plugins/riseaim.nro",rom);
    void *window=(void *)(uintptr_t)GUEST_BASE;
#ifdef _WIN32
    void *base=VirtualAlloc(window,ARENA,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
#else
    void *base=mmap(window,ARENA,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
#endif
    assert(base==window);
    FILE *fp=fopen(plugin,"rb");
    assert(fp);
    static uint8_t data[65536];
    size_t len=fread(data,1,sizeof data,fp);
    assert(len>128 && feof(fp));
    fclose(fp);
    Module *m=loader_load_nro("RiseAim",data,len,PLUGIN_BASE);
    assert(m && bindings==(1u<<COUNT(imports))-1);
    interp_add_range(m->base+m->text_off,m->base+m->text_off+m->text_size);
    assert(m->init==loader_module_symbol(m,"init"));
    assert(m->fini==loader_module_symbol(m,"fini"));
    call(m->init,0,0,0,0);
    call(loader_module_symbol(m,"forge_onLoad"),META,0,0,0);
    assert(LD16(META)==2 && LD32(META+2)==0);
    assert(strstr((const char *)G2H(META+6),"Rise Aim Android"));
    ST32(0x1a38bb4,0x1a8ca48); ST32(0x1a38d80,0x1a85b58); ST32(0x1a38d88,0x1a97f78);
    ST32(0x1a97f78,CONFIG);
    call(loader_module_symbol(m,"forge_onInit"),0,0,0,0);
    assert(ready && installs==EVENTS);
    ST8(PLAYER+0x13cc,1);
    ST8(PLAYER+0x114c,1);
    ST8(PLAYER+0x2b82,2); ST8(PLAYER+0x2b84,6);
    ST16(PLAYER+0x2506,2); ST16(PLAYER+0x250a,16);
    ST32(PLAYER+0xfec,0);
    uint32_t update=loader_module_symbol(m,"forge_onUpdate");
    for (unsigned i=0;i<1000;i++) {
        EVENT(FIELD);
        EVENT(HUNTER);
        assert(BUTTON(0x400)==0x8200);
        EVENT(HEADING);
        assert(LD32(PLAYER+0x14a0)==0);
        lx=(i&1)?-1.f:1.f;
        ly=0;
        EVENT(ROOT);
        assert(heading==((i&1)?0x4000:0xc000));
        assert(LD32(PLAYER+0xfec)==0);
        STF(PLAYER+0x40,0); STF(PLAYER+0x48,0);
        EVENT(ANIM);
        assert(LDF(PLAYER+0x40)*lx<-.999f);
        assert(LDF(PLAYER+0x48)>-.0001f && LDF(PLAYER+0x48)<.0001f);
        assert(EVENT(RETICLE)==1);
        call(update,0,0,0,0);
    }
    assert(samples==1000);
    call(handlers[ACTION],PLAYER,1,0x30,1);
    assert(LD16(PLAYER+0x250a)==0x2e);
    call(handlers[TRANSITION],PLAYER,1,0x2f,0);
    EVENT(SHOT);
    assert(LD32(PLAYER+0x14a0)==0);
    ST8(PLAYER+0x2b82,0);
    EVENT(HUNTER);
    assert(BUTTON(0x800)==0x1000);
    ST8(PLAYER+0x2b82,2);
    EVENT(HUNTER);
    assert(BUTTON(0x800)==0);
    assert(BUTTON(0)==0);
    assert(BUTTON(0x800)==0x2000);
    visible=true;
    assert(BUTTON(0x800)==0x800);
    call(loader_module_symbol(m,"forge_onImGuiRender"),0,0,0,0);
    assert(labels>=10);
    visible=false;
    assert(BUTTON(0x800)==0);
    EVENT(TOWN);
    assert(BUTTON(0x800)==0x800);
    call(m->fini,0,0,0,0);
    printf("PASS MHGURecomp loader + interpreter: %u callbacks, %u stick samples in 1000 simulated frames\n",
           installs,samples);
    return 0;
}
