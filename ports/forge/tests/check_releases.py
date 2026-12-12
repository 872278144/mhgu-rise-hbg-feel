"""Check the public, unmodified APKs and Forge distribution against our built NROs.
No game data is required. This is an offline, static check, not an installation.
"""
import argparse
from hashlib import sha256
import io
from pathlib import Path
import struct
from zipfile import ZipFile

from elftools.elf.elffile import ELFFile
import lz4.block
from run_arm import OUT, CALLS, parse

DIGESTS = {
    "Android-MHGURecomp.0.22.1.apk": "85eb7fd51c2d1ac1524b59c5e6915076d05ea0438c60a2323ec83528a3d6e252",
    "Android-MHGURecomp.0.22.2.apk": "57abcef2f205dffd7de9dbabf2c408db0af24d42ff9b9864bc01cc3d3c712df5",
    "forge-v2.0.0.zip": "8bbc1e4036af2404c4808ba988035680425d673f18c518c3568b217ba439706e",
}


def reference(folder, name):
    for prefix in ("", "verified-"):
        path = folder / (prefix+name)
        if path.is_file() and sha256(path.read_bytes()).hexdigest() == DIGESTS[name]:
            return path
    raise ValueError(f"{name} is missing or does not match the pinned SHA-256")


def exported_functions(nso):
    """Read defined, visible ARM functions in Forge's dynamic symbol table."""
    assert nso[:4] == b"NSO0"
    image = bytearray(0x200000)
    for i in range(3):
        start, addr, size = struct.unpack_from("<III", nso, 16+16*i)
        stored, = struct.unpack_from("<I", nso, 0x60+4*i)
        segment = nso[start:start+stored]
        if nso[12] & (1 << i):
            segment = lz4.block.decompress(segment, uncompressed_size=size)
        assert len(segment) == size and addr+size <= len(image)
        image[addr:addr+size] = segment
    module, = struct.unpack_from("<I", image, 4)
    assert image[module:module+4] == b"MOD0"
    dynamic = module + struct.unpack_from("<i", image, module+4)[0]
    table = {}
    for at in range(dynamic, len(image)-7, 8):
        tag, value = struct.unpack_from("<II", image, at)
        if not tag:
            break
        table[tag] = value
    assert table[11] == 16
    count, = struct.unpack_from("<I", image, table[4]+4)
    syms = image[table[6]:table[6]+16*count]
    names = image[table[5]:table[5]+table[10]]
    for off, _, _, info, other, index in struct.iter_unpack("<IIIBBH", syms):
        if index and info >> 4 and info & 15 == 2 and other & 3 in (0, 3):
            yield names[off:names.index(0, off)].decode("ascii")


def android(archive, imports, events):
    start = "lib/arm64-v8a/"
    main = ELFFile(io.BytesIO(archive.read(start+"libmain.so")))
    game = ELFFile(io.BytesIO(archive.read(start+"libmhgugame.so")))
    assert main.get_machine_arch() == game.get_machine_arch() == "AArch64"
    constants = main.get_section_by_name(".rodata").data()
    missing = {n for n in imports | events if n.encode("ascii")+b"\0" not in constants}
    assert not missing, f"Missing Forge API / event names: {missing}"
    symbols = game.get_section_by_name(".symtab")
    assert symbols["sh_entsize"] == 24 and game.little_endian
    names = game.get_section(symbols["sh_link"]).data()
    wanted = {f"f_{a:x}".encode("ascii") for a in CALLS}
    for off, info, _, index, _, size in struct.iter_unpack("<IBBHQQ", symbols.data()):
        if (info & 15) == 2 and index and size:
            wanted.discard(names[off:names.index(0,off)])
    assert not wanted, f"Missing recompiled functions: {wanted}"
    print(f"Android: {len(imports)} API names, {len(events)} lifecycle names, "
          f"{len(CALLS)} defined game functions")


def emulator(archive, imports, events):
    assert len(archive.read("forge/exefs/main.npdm")) > 0
    nso = archive.read("forge/exefs/subsdk9")
    missing = imports - set(exported_functions(nso))
    assert not missing, f"Missing exports in Forge 2: {missing}"
    print(f"Emulator: {len(imports)} imports found in Forge 2.0.0 as public functions")


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("Run tests without Python optimization (-O)")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("references", type=Path)
    parser.add_argument("--build", type=Path, default=OUT)
    args = parser.parse_args()
    for name in DIGESTS:
        is_android = name.endswith(".apk")
        target = "Android" if is_android else "Emulator"
        exports, bindings, *_ = parse((args.build/(target+".nro")).read_bytes())
        with ZipFile(reference(args.references, name)) as archive:
            print(f"PASS {name} SHA-256")
            (android if is_android else emulator)(archive, set(bindings.values()),
                                                  {n for n in exports if n.startswith("forge_")})
