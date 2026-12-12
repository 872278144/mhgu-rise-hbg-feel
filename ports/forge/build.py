"""Build two freestanding AArch32 plugins. Requires Python 3.11+, Clang and LLD."""
import argparse
import hashlib
from pathlib import Path
import shutil
import struct
import subprocess

HERE = Path(__file__).resolve().parent
OUTPUT = HERE.parents[1] / "build" / "forge"
TARGETS = {"Android": 1, "Emulator": 0}


def require(test, reason):
    if not test:
        raise ValueError(reason)


def aligned(size):
    return (size + 4095) & -4096


def nro_from_elf(data):
    """Pack our three ELF LOAD segments using the public Forge 32-bit NRO layout."""
    require(data[:6] == b"\x7fELF\x01\x01" and struct.unpack_from("<HH", data, 16) == (3, 40),
            "expected an ARM32 little-endian shared library")
    off, = struct.unpack_from("<I", data, 28)
    stride, count = struct.unpack_from("<HH", data, 42)
    require(stride == 32 and off + stride*count <= len(data), "invalid program headers")
    loads = []
    for i in range(count):
        kind, start, addr, _, used, size, flags, _ = struct.unpack_from("<8I", data, off+i*stride)
        if kind == 1:
            require(used and used <= size and start+used <= len(data), "invalid load segment")
            loads.append((addr, data[start:start+used], size, flags))
    require([l[3] for l in loads] == [5, 4, 6], "expected code, constants and data")
    result = bytearray()
    segments = []
    for addr, body, size, flags in loads:
        require(addr == len(result), "non-contiguous module")
        length = aligned(len(body))
        require(flags == 6 or size <= length, "unexpected padding")
        segments += [addr, length]
        result.extend(body)
        result.extend(bytes(length-len(body)))
    require(len(result) >= 0x80 and result[8:0x80] == bytes(0x78), "missing NRO header space")
    mod0, = struct.unpack_from("<I", result, 4)
    require(result[mod0:mod0+4] == b"MOD0", "missing MOD0")
    bss = aligned(loads[2][2]) - segments[-1]
    require(bss >= 4096, "missing module runtime storage")
    dyn, begin, end, _, _, runtime = struct.unpack_from("<6I", result, mod0+4)
    require(mod0+begin == len(result) and end-begin == bss and runtime == begin and
            segments[4] <= mod0+dyn < len(result), "bad module descriptor")
    struct.pack_into("<4sIII7I", result, 0x10, b"NRO0", 0, len(result), 0, *segments, bss)
    result[0x40:0x60] = hashlib.sha256(data).digest()
    return result


def build(compiler, linker, out, target):
    out.mkdir(exist_ok=True, parents=True)
    obj = out / (target + ".o")
    elf = out / (target + ".elf")
    nro = out / (target + ".nro")
    flags = [
        "--target=armv7a-none-eabi", "-marm", "-mcpu=cortex-a9", "-mfpu=vfpv3-d16",
        "-mfloat-abi=softfp", "-fPIC", "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
        "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-ffp-contract=off",
        "-fvisibility=hidden", "-fno-strict-aliasing", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
    ]
    subprocess.run([compiler, *flags, f"-DRISE_RECOMP={TARGETS[target]}", "-c", "riseaim.c", "-o", obj],
                   check=True, cwd=HERE)
    subprocess.run([linker, "-m", "armelf", "-shared", "--hash-style=sysv", "-Bsymbolic",
                    "-z", "max-page-size=4096", "--init=init", "--fini=fini",
                    "-T", "module.ld", obj, "-o", elf], check=True, cwd=HERE)
    nro.write_bytes(nro_from_elf(elf.read_bytes()))
    print(f"{target}: {nro.stat().st_size} bytes, SHA-256 {hashlib.sha256(nro.read_bytes()).hexdigest()}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", default="clang")
    parser.add_argument("--ld", default="ld.lld")
    parser.add_argument("--out", type=Path, default=OUTPUT)
    parser.add_argument("--skip-native", action="store_true", help="only cross-compile")
    args = parser.parse_args()
    args.cc = shutil.which(args.cc) or args.cc
    args.ld = shutil.which(args.ld) or shutil.which(args.ld+".exe") or args.ld
    out = args.out.resolve()
    out.mkdir(exist_ok=True, parents=True)
    if not args.skip_native:
        import os
        tests = out / ("controls_test.exe" if os.name == "nt" else "controls_test")
        subprocess.run([args.cc, "-std=c11", "-O2", "-Werror", "-Wall", "-Wextra", "-ffp-contract=off",
                        "tests/controls_test.c", "-o", tests, "-lm"], check=True, cwd=HERE)
        subprocess.run([tests], check=True, timeout=30)
    for target in TARGETS:
        build(args.cc, args.ld, out, target)


if __name__ == "__main__":
    main()
