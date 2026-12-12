"""Execute the two freshly built Rise Aim NROs against a simulated Forge 2 API.
No game code, system processes, game files or emulator installation are used.
Run after build.py with the Python package unicorn==2.1.4.
"""
from pathlib import Path
import argparse
import struct

from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_CODE, UC_PROT_READ, UC_PROT_EXEC
from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3,
                               UC_ARM_REG_PC, UC_ARM_REG_LR, UC_ARM_REG_SP, UC_ARM_REG_FPEXC,
                               UC_ARM_REG_C1_C0_2)

REGS = [UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3]
API, STOP, STACK, PLAYER, OTHER, OPTIONS = 0x46000000, 0x4600ff00, 0x50000000, 0x60000000, 0x60010000, 0x60100000
CALLS = {0x137eb58: "hunter", 0x86eeec: "field", 0x48d1f0: "town", 0x5de4b0: "controls",
         0x47f678: "heading", 0x73a5bc: "root", 0xb54a68: "anim", 0x4831e0: "action",
         0x4ab670: "roll", 0x138bb1c: "reticle", 0x138b238: "shot"}
IMPORTS = {"forge_hook_create", "forge_mem_getMainTextAddr", "forge_mem_getMainDataAddr",
           "forge_mem_getMainRodataAddr", "forge_log",
           "forge_graphics_isMenuVisible", "forge_input_getStickL", "igCheckbox", "igTextUnformatted",
           "igSeparator", "igCollapsingHeader_TreeNodeFlags"}
ENTRIES = {"init", "fini", "forge_onLoad", "forge_onInit", "forge_onUpdate", "forge_onImGuiRender"}
OUT = Path(__file__).resolve().parents[3] / "build/forge"


def parse(image):
    """Read only the narrow dynamic layout produced by our build script."""
    def words(offset, count=1):
        return struct.unpack_from(f"<{count}I", image, offset)
    assert image[16:20] == b"NRO0" and words(24)[0] == len(image)
    tx, ts, ro, rs, da, ds, bs = words(32, 7)
    assert tx == 0 and ts == ro and ro + rs == da and da + ds == len(image)
    assert all(v % 4096 == 0 and v > 0 for v in (ts, rs, ds, bs))
    mod = words(4)[0]
    assert image[mod:mod+4] == b"MOD0" and ro <= mod < da
    dynamic = mod + words(mod+4)[0]
    assert da <= dynamic < len(image)
    entries = {}
    for ptr in range(dynamic, len(image), 8):
        tag, value = words(ptr, 2)
        if not tag:
            break
        entries[tag] = value
    assert entries[11] == 16 and entries[20] == 17 and 17 not in entries
    syms, exports = {}, {}
    for i in range(1, words(entries[4]+4)[0]):
        index, addr, _, _, _, section = struct.unpack_from("<IIIBBH",image,entries[6]+16*i)
        start = entries[5] + index
        name = image[start:image.index(0,start)].decode("ascii")
        if section:
            assert 128 <= addr < ts
            exports[name] = addr
        else:
            syms[i] = name
    assert set(exports) == ENTRIES and set(syms.values()) == IMPORTS
    assert entries[12] == exports["init"] and entries[13] == exports["fini"]
    imports = {}
    for off in range(0, entries[2], 8):
        dest, info = words(entries[23]+off, 2)
        assert info & 255 == 22 and da <= dest <= len(image)-4
        imports[dest] = syms[info >> 8]
    assert set(imports.values()) == IMPORTS
    return exports, imports, ts, rs, ds, bs


def u32(n):
    return struct.pack("<I", n & 0xffffffff)


class ForgeFixture:
    def __init__(self, image, host_base=0x200000, plugin_base=0x32000000, refuse=None, invalid=False):
        self.vm = vm = Uc(UC_ARCH_ARM, UC_MODE_ARM)
        vm.reg_write(UC_ARM_REG_C1_C0_2, vm.reg_read(UC_ARM_REG_C1_C0_2) | (15 << 20))
        vm.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
        symbols, imports, ts, rs, ds, bs = parse(image)
        self.exports = {name: plugin_base+addr for name,addr in symbols.items()}
        vm.mem_map(plugin_base, len(image)+bs)
        vm.mem_write(plugin_base,image)
        vm.mem_protect(plugin_base,ts,UC_PROT_READ | UC_PROT_EXEC)
        vm.mem_protect(plugin_base+ts,rs,UC_PROT_READ)
        vm.mem_map(STACK, 0x10000)
        vm.mem_map(PLAYER, 0x20000)
        vm.mem_map(OPTIONS, 0x10000)
        vm.mem_map(API, 0x10000)
        self.host_base = host_base
        self.refuse = refuse
        self.events, self.services = {}, {}
        self.words, self.labels, self.log = [], [], []
        self.stick = (0.,0.)
        self.visible = self.toggle = False
        self.basis = self.args = None
        self.reads = 0
        for off,name in imports.items():
            stub = API + 16*len(self.services)
            self.services[stub] = name
            vm.mem_write(plugin_base+off, u32(stub))
        self.ids = {host_base + addr - 0x200000:name for addr,name in CALLS.items()}
        for i,name in enumerate(CALLS.values()):
            self.services[API+0x1000+16*i] = name
        vm.hook_add(UC_HOOK_CODE, self.mock, begin=API, end=STOP-1)
        self.location = lambda addr: host_base + addr - 0x200000
        vm.mem_map(self.location(0x192f000),0x180000)
        for addr,target in ((0x1a38bb4,0x1a8ca48), (0x1a38d80,0x1a85b58), (0x1a38d88,0x1a97f78)):
            vm.mem_write(self.location(addr),u32(self.location(target)))
        self.invalid = invalid
        if invalid in ("slot", "duplicate", "align", "bounds"):
            value = {"slot": 0, "duplicate": self.location(0x1a8ca48),
                     "align": self.location(0x1a85b59), "bounds": self.location(0x2347000)}
            vm.mem_write(self.location(0x1a38d80),u32(value[invalid]))
        vm.mem_write(self.location(0x1a97f78),u32(OPTIONS))
        vm.mem_write(PLAYER+0x13cc,b"\1")
        for item in (PLAYER,OTHER):
            vm.mem_write(item+0x114c,b"\1")
            vm.mem_write(item+0x2b82,b"\3\0\6")
            vm.mem_write(item+0x2506,struct.pack("<HHH",2,0,16))
            vm.mem_write(item+0x14a0,u32(0))
            vm.mem_write(item+0xfec,u32(0x1234))
        self.call("init")
        self.call("forge_onLoad", STACK+0x1000)
        self.metadata = vm.mem_read(STACK+0x1000,70)
        self.call("forge_onInit")

    def string(self, addr):
        return bytes(self.vm.mem_read(addr,128)).split(b"\0",1)[0].decode("ascii")

    def read(self, addr):
        return int.from_bytes(self.vm.mem_read(addr,4),"little")

    def mock(self,vm,addr,size,user):
        name = self.services[addr]
        a,b,c,d = (vm.reg_read(r) for r in REGS)
        result = 0
        if name == "forge_mem_getMainTextAddr":
            result=self.host_base
        elif name == "forge_mem_getMainDataAddr":
            result=self.location(0x192f000)+(4096 if self.invalid=="data" else 0)
        elif name == "forge_mem_getMainRodataAddr":
            result=self.location(0x15f2000)+(4096 if self.invalid=="ro" else 0)
        elif name == "forge_hook_create":
            # AAPCS32 struct return in r0. Emulate the public Forge 2 registration.
            key = self.ids[b]
            assert key not in self.events
            prev = next(k for k,v in self.services.items() if v == key)
            if self.refuse == key:
                prev = 0
            else:
                self.events[key] = c
            receipt = 0 if self.refuse=="mismatch-"+key else prev
            vm.mem_write(a,struct.pack("<6I",b,c,receipt,0,0,0))
            vm.mem_write(d,u32(prev))
            result = a
        elif name == "forge_log":
            self.log.append((a,self.string(b),c,d))
        elif name == "forge_graphics_isMenuVisible":
            result = int(self.visible)
        elif name == "forge_input_getStickL":
            self.reads+=1
            vm.mem_write(a,struct.pack("<f",self.stick[0]))
            vm.mem_write(b,struct.pack("<f",self.stick[1]))
        elif name == "igCollapsingHeader_TreeNodeFlags":
            result=1
        elif name == "igTextUnformatted":
            self.labels.append(self.string(a))
        elif name == "igCheckbox":
            if self.toggle == self.string(a).split("##")[0]:
                value=vm.mem_read(b,1)[0]
                vm.mem_write(b,bytes([1-value]))
                self.toggle=False
                result=1
        elif name == "igSeparator":
            pass
        elif name == "controls":
            self.words.append(b)
            # R maps to 0x40, ZR to 0x800. Other bits intentionally irrelevant.
            result=(0x40 if b&0x200 else 0) | (b&0x800)
        elif name == "root":
            self.basis=self.read(a+0xfec)
            vm.mem_write(a+0x40,struct.pack("<f",4.0))
        elif name == "anim":
            vm.mem_write(a+0xee0,struct.pack("<f",0.0))
            vm.mem_write(a+0xee8,struct.pack("<f",1.0))
            vm.mem_write(a+0x48,struct.pack("<f",1.0))
        elif name == "shot":
            vm.mem_write(a+0x14a0,u32(0x2710))
            vm.mem_write(a+0x14b8,bytes(8))
        elif name == "heading":
            vm.mem_write(a+0x14a0,u32(0x5abc))
        elif name in ("roll","action"):
            self.args=(b,c,d)
            vm.mem_write(a+0x2506,struct.pack("<HHH",b,0,c))
            vm.mem_write(a+0x14b8,bytes(8))
        elif name in ("field","hunter","town","reticle"):
            pass
        else:
            raise AssertionError(name)
        vm.reg_write(UC_ARM_REG_R0,result)
        vm.reg_write(UC_ARM_REG_PC,vm.reg_read(UC_ARM_REG_LR))

    def call(self,key,*args):
        addr=self.exports[key] if key in self.exports else self.events[key]
        for r,v in zip(REGS,(*args,0,0,0,0)):
            self.vm.reg_write(r,v)
        self.vm.reg_write(UC_ARM_REG_SP,STACK+0xff00)
        self.vm.reg_write(UC_ARM_REG_LR,STOP)
        self.vm.emu_start(addr,STOP,timeout=600000,count=20000)
        assert self.vm.reg_read(UC_ARM_REG_PC) == STOP, f"did not return: {key}"
        assert self.vm.reg_read(UC_ARM_REG_SP) == STACK+0xff00
        return self.vm.reg_read(UC_ARM_REG_R0)

    def field(self):
        self.call("field")
        self.call("hunter", PLAYER)

    def pad(self,word):
        result=self.call("controls",0,word)
        self.vm.mem_write(PLAYER+0x13f4,u32(result))
        return self.words[-1],result

    def switch(self,label):
        self.toggle=label
        self.call("forge_onImGuiRender")
        assert not self.toggle

def exercise(image,platform,main,module):
    fx=ForgeFixture(image, main, module)
    assert fx.metadata[:6] == struct.pack("<3H",2,0,0)
    assert platform.encode() in fx.metadata
    assert len(fx.events)==len(CALLS) and fx.log[-1][2:]==(1,len(CALLS))
    fx.call("forge_onInit")   # Must not try to install twice
    assert fx.pad(0x800)[0] == 0x800
    fx.call("field")
    fx.call("hunter",OTHER)
    assert fx.pad(0x800)[0] == 0x800
    fx.field()
    fx.call("forge_onUpdate",0)
    assert fx.pad(0x800)[0] == 0x2000
    assert fx.pad(0x400) == (0x200,0x8040 if platform=="Android" else 0x40)
    fx.call("heading",PLAYER)
    assert fx.read(PLAYER+0x14a0) == 0
    for x,y,want in [(-1,0,0x4000),(1,0,0xc000),(1,1,0xe000),
                     (0,-1,0x8000),(0,0,0x1234)]:
        fx.stick=(x,y)
        fx.field()
        fx.call("forge_onUpdate")
        before=fx.reads
        fx.call("root",PLAYER)
        assert fx.basis==want and fx.read(PLAYER+0xfec)==0x1234
        fx.call("root",PLAYER)
        assert fx.basis==want and fx.reads==before+1
    fx.stick=(-1,0)
    fx.field()
    fx.call("forge_onUpdate")
    fx.call("root",OTHER)
    assert fx.basis==0x1234
    fx.vm.mem_write(PLAYER+0xfec,u32(0))
    fx.vm.mem_write(PLAYER+0x40,bytes(12))
    fx.call("anim",PLAYER)
    x,_,z=struct.unpack("<fff",fx.vm.mem_read(PLAYER+0x40,12))
    assert abs(x-1)<.00001 and abs(z)<.00001
    assert fx.call("reticle",PLAYER)==1
    fx.vm.mem_write(PLAYER+0x14b8,struct.pack("<ff",3.0,4.0))
    fx.call("roll",PLAYER,1,0x2f,0)
    fx.call("shot",PLAYER)
    assert fx.read(PLAYER+0x14a0)==0
    assert struct.unpack("<ff",fx.vm.mem_read(PLAYER+0x14b8,8))==(3.,4.)
    fx.vm.mem_write(PLAYER+0x2506,struct.pack("<HHH",2,0,16))
    fx.call("action",PLAYER,1,0x30,1)
    assert fx.args==(1,0x2e,0)
    assert struct.unpack("<ff",fx.vm.mem_read(PLAYER+0x14b8,8))==(3.,4.)
    fx.vm.mem_write(PLAYER+0x40,u32(0))
    fx.call("root",PLAYER)
    assert fx.read(PLAYER+0x40)==0
    fx.call("roll",PLAYER,1,6,0)
    assert fx.read(PLAYER+0x14a0)==0x4000 and fx.read(PLAYER+0xfec)==0x4000
    fx.vm.mem_write(PLAYER+0x2b82,b"\0")
    fx.field()
    assert fx.pad(0xc00)[0]==0x1000
    fx.vm.mem_write(PLAYER+0x2b82,b"\3")
    fx.field()
    assert fx.pad(0x800)[0]==0
    assert fx.pad(0)[0]==0
    assert fx.pad(0x800)[0]==0x2000
    assert fx.pad(0x2000)[0]==0x3000
    fx.vm.mem_write(PLAYER+0x2770,u32(0x100000))
    fx.field()
    assert fx.pad(0x2000)[0]==0x2000
    fx.vm.mem_write(PLAYER+0x2770,u32(0))
    fx.vm.mem_write(PLAYER+0x2506,struct.pack("<HHH",16,0,0x25))
    fx.field()
    assert fx.pad(0x2000)[0]==0x2000
    fx.vm.mem_write(PLAYER+0x2506,struct.pack("<HHH",2,0,16))
    fx.vm.mem_write(OPTIONS+0x446e,b"\1")
    fx.field()
    assert fx.pad(0x400)[0]==0x800
    fx.visible=True
    assert fx.pad(0x400)[0]==0x400
    assert fx.pad(0x800)[0]==0x800
    fx.visible=False
    assert fx.pad(0x800)[0]==0
    assert fx.pad(0)[0]==0
    assert fx.pad(0x800)[0]==0x2000
    fx.switch("Rise controls")
    assert fx.pad(0x400)[0]==0x400
    fx.switch("Rise controls")
    fx.switch("Enabled")
    assert fx.pad(0x400)[0]==0x400
    fx.switch("Enabled")
    for signal in ("Aim", "Aim walk", "Lateral input", "Root motion", "Animation",
                   "Reload input", "Aimed shot"):
        assert signal+": yes" in fx.labels
    fx.call("town")
    assert fx.pad(0x800)[0]==0x800
    fx.field()
    fx.call("forge_onUpdate")
    fx.call("forge_onUpdate")
    assert fx.pad(0x800)[0]==0x800
    fx.vm.mem_write(PLAYER+0x114c,b"\0")
    fx.field()
    assert fx.pad(0x800)[0]==0x1000
    fx.call("fini")


def run(image,platform):
    for main,plugin in [(0x200000,0x32000000),(0x8200000,0x35001000)]:
        exercise(image,platform,main,plugin)
    for invalid in ("ro", "data", "slot", "bounds", "align", "duplicate"):
        wrong=ForgeFixture(image,invalid=invalid)
        assert not wrong.events and wrong.log[-1][0]==3
    for i,name in enumerate(CALLS):
        partial=ForgeFixture(image,refuse=CALLS[name])
        assert len(partial.events)==i and partial.log[-1][0]==3
        if "controls" in partial.events:
            partial.field()
            assert partial.pad(0x800)[0]==0x800
    mismatch=ForgeFixture(image,refuse="mismatch-controls")
    assert mismatch.log[-1][0]==3
    mismatch.field()
    assert mismatch.pad(0x400)[0]==0x400
    print(f"PASS {platform} NRO: ARM execution at two layouts, {len(CALLS)} callbacks, UI, "
          f"movement, input states, six invalid layouts and {len(CALLS)} partial starts")


if __name__=="__main__":
    if not __debug__:
        raise SystemExit("Run tests without Python optimization (-O)")
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build",type=Path,default=OUT)
    args=parser.parse_args()
    for platform in ("Android","Emulator"):
        run((args.build/(platform+".nro")).read_bytes(),platform)
