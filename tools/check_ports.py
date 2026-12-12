"""Compare the real C resolver against official Windows x64 releases.
Requires Python 3.11+ and a built build/port_check.exe.
Maps the host as data only. This is not a gameplay test.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import urllib.request
import zipfile


ROOT = Path(__file__).resolve().parents[1]
UPSTREAM = "https://api.github.com/repos/morerokk/MHGURecomp/releases/"
CAMERA = "g_dx g_dy g_cam g_stick_runs g_aimcam_runs g_trail_dx take_turn aim_pitch_turn".split()


def require(condition, message):
    if not condition:
        raise ValueError(message)


def symbols(data, wanted):
    """Use the public package's COFF directory as a separate reference."""
    pe = struct.unpack_from("<I", data, 60)[0]
    require(data[pe:pe+6] == b"PE\0\0\x64\x86", "expected a Windows x64 image")
    count, table, n, optional = struct.unpack_from("<H4xIIH", data, pe + 6)
    sections = [struct.unpack_from("<I", data, pe + 24 + optional + 40*i + 12)[0]
                for i in range(count)]
    strings = table + 18*n
    require(table and n and strings <= len(data), "no COFF reference; manual review required")
    result = {}
    i = 0
    while i < n:
        name, off, seg, _, _, aux = struct.unpack_from("<8sIhHBB", data, table + 18*i)
        i += 1 + aux
        if not 0 < seg <= count:
            continue
        if name.startswith(b"\0\0\0\0"):
            pos = strings + int.from_bytes(name[4:], "little")
            name = data[pos:data.index(b"\0", pos)]
        key = name.rstrip(b"\0").decode("ascii", errors="replace")
        if key in wanted:
            require(key not in result, f"ambiguous COFF symbol {key}")
            result[key] = sections[seg-1] + off
    return result


def asset_for(version):
    require(re.fullmatch(r"\d+\.\d+\.\d+|latest", version), "expected a release number or latest")
    path = "latest" if version == "latest" else "tags/" + version
    req = urllib.request.Request(UPSTREAM + path, headers={"User-Agent": "riseaim-compat-check"})
    with urllib.request.urlopen(req, timeout=40) as r:
        release = json.load(r)
    tag = release["tag_name"]
    require(re.fullmatch(r"\d+\.\d+\.\d+", tag), "unexpected release tag")
    name = f"Windows-MHGURecomp.{tag}.zip"
    asset, = [x for x in release["assets"] if x["name"] == name]
    return tag, asset


def download(cache, tag, asset):
    dest = cache / tag / asset["name"]
    dest.parent.mkdir(parents=True, exist_ok=True)
    if not dest.exists():
        tmp = dest.with_suffix(".part")
        with urllib.request.urlopen(asset["browser_download_url"], timeout=120) as src, tmp.open("wb") as out:
            shutil.copyfileobj(src, out)
        verify(tmp, asset)
        tmp.replace(dest)
    else:
        verify(dest, asset)
    return dest


def verify(path, asset):
    with path.open("rb") as src:
        digest = "sha256:" + hashlib.file_digest(src, "sha256").hexdigest()
    require(digest == asset["digest"], f"SHA-256 mismatch: {path}")


def input_layout(tag, checkout=None):
    """Check the documented types and action names at this precise upstream tag."""
    require(re.fullmatch(r"\d+\.\d+\.\d+", tag), "invalid source tag")

    def source(path):
        if checkout:
            return subprocess.check_output(
                ["git", "-C", checkout, "show", f"{tag}:runtime/{path}"],
                encoding="utf-8", timeout=30)
        url = f"https://raw.githubusercontent.com/morerokk/MHGURecomp/{tag}/runtime/{path}"
        with urllib.request.urlopen(url, timeout=40) as response:
            return response.read(2_000_000).decode("utf-8")

    header = re.sub(r"//[^\n]*", "", source("actions.h"))
    impl = source("actions.c")
    enum = re.search(r"\bACT_DODGE\b(.*?)\bACT_COUNT\b", header, re.S).group(1)
    ids = ["ACT_DODGE"] + [part.strip() for part in enum.split(",") if part.strip()]
    names = dict(re.findall(r'\[(ACT_\w+)\]\s*=\s*\{\s*"(\w+)"', impl))
    classes = re.search(r"weapon_names\[ACT_WEAPONS\]\s*=\s*\{([^}]+)\}", impl).group(1)
    weapons = re.findall(r'"(\w+)"', classes)
    require(58 <= len(ids) <= 64 and len(weapons) == 15, "unexpected input table sizes")

    def compact(text):
        return re.sub(r"\s+", "", text)

    local = (ROOT / "src/act_hook.h").read_text(encoding="utf-8")
    expected = local.split("typedef struct ActHookHost {")[1].split("} ActHookHost;")[0]
    host = re.search(r"typedef struct\s*\{([^}]+)\}\s*ActHost;", header).group(1)
    snap = re.search(r"typedef struct\s*\{([^}]+)\}\s*ActSnap;", header).group(1)
    require(compact(host) == compact(expected), "review ActHost")
    require(compact(snap).startswith("uint64_thold[ACT_VARS];uint64_tpulse[ACT_VARS];"),
            "review ActSnap")
    require("#defineACT_VARS(ACT_WEAPONS+1)" in compact(header), "review ACT_VARS")
    return [str(len(ids)), *(names[key] for key in ids), *weapons]


def check_archive(archive, checker, checkout=None):
    src = ROOT / "src"
    gui_src = (src / "pad_menu.c").read_text(encoding="utf-8")
    names = re.findall(r'"(\w+)"', gui_src.split("k_names[38] = {")[1].split("};")[0])
    require(len(names) == 38, "update menu checks")
    sym_src = (src / "sym_resolve.c").read_text(encoding="utf-8")
    targets = re.findall(r"GSIG_FUNC_DIRECT,\s+0x([a-fA-F\d]+)u", sym_src)
    wheel = (src / "reload_wheel.c").read_text(encoding="utf-8")
    targets += re.findall(r'\{\s*"FN_\w+",\s+0x([a-fA-F\d]+)u,\s*\{', wheel)
    guest = {f"f_{int(a, 16):x}" for a in targets}
    require(len(guest) == 26, "update guest checks")
    with zipfile.ZipFile(archive) as z:
        def member(name):
            entry, = [i for i in z.infolist() if Path(i.filename).name.lower() == name]
            require(entry.file_size < 300_000_000, "unexpected image size")
            return z.read(entry)
        exe = member("mhgurecomp.exe")
        game = symbols(member("mhgugame.dll"), guest)
    require(guest <= game.keys(), f"missing game functions {sorted(guest - game.keys())}")
    reference = symbols(exe, set(CAMERA + names + ["ig_" + name for name in names]))
    lines = [f"{name} {reference[name]:x}" for name in CAMERA]
    for name in names:
        thunk = reference.get("ig_" + name, 0)
        lines.append(f"{name} {thunk:x} {reference[name]:x}")
    lines += input_layout(archive.parent.name, checkout)
    with tempfile.TemporaryDirectory() as folder:
        host = Path(folder) / "mhgurecomp.exe"
        host.write_bytes(exe)
        subprocess.run([checker.resolve(), host], input="\n".join(lines)+"\n",
                       text=True, check=True, timeout=45)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("versions", nargs="*", default=["latest"], help="release tags or latest")
    p.add_argument("--cache", type=Path, default=ROOT / "build/ports")
    p.add_argument("--checker", type=Path, default=ROOT / "build/port_check.exe")
    p.add_argument("--source", type=Path, help="local MHGURecomp Git checkout with the release tags")
    args = p.parse_args()
    failed = 0
    for version in args.versions:
        try:
            tag, asset = asset_for(version)
            archive = download(args.cache, tag, asset)
            check_archive(archive, args.checker, args.source)
            print(f"{tag}: PASS SHA-256, exports, input layout, 26 guest targets, 5 entries, 8 camera and 38 menu symbols", flush=True)
        except Exception as exc:
            print(f"{version}: REVIEW {exc}", file=sys.stderr)
            failed += 1
    return int(failed != 0)


if __name__ == "__main__":
    sys.exit(main())
