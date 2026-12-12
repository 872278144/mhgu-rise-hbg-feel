"""Create deterministic Forge preview ZIPs after building both NROs."""
import argparse
from hashlib import sha256
from pathlib import Path
import struct
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
VERSION = "v0.1.0-preview.1"
SOURCE = (
    ".gitattributes", "README.md", "Android.md", "English.md", "PC.md", "Playtest.md",
    "PC-Controller.html", "api.h", "build.py", "controls.h", "module.ld", "package.py", "riseaim.c",
    "tests/check_releases.py", "tests/check_runtime.py", "tests/controls_test.c",
    "tests/profile_test.mjs", "tests/run_arm.py", "tests/runtime_test.c", "tests/check_packages.py",
)
PLUGIN = "RiseAim/romfs/nativeNX/plugins/riseaim.nro"
BUNDLES = {"Android": f"RiseAim-Android-{VERSION}.zip", "Emulator": f"RiseAim-PC-Emulators-{VERSION}.zip",
           "Source": f"RiseAim-Forge-Source-{VERSION}.zip"}
MANIFEST = "RiseAim-Forge-SHA256SUMS.txt"


def read(file):
    return file.read_text(encoding="utf-8").replace("\r\n","\n").encode("utf-8")


def files(build, target):
    license_text = read(ROOT / "LICENSE")
    if target == "Source":
        return {"LICENSE":license_text, **{"ports/forge/"+p:read(HERE/p) for p in SOURCE}}
    image = (build / (target + ".nro")).read_bytes()
    if (image[16:20]!=b"NRO0" or len(image)!=struct.unpack_from("<I",image,24)[0] or
            ("Rise Aim "+target+" 0.1.0").encode("ascii") not in image):
        raise ValueError("Build is missing or has the wrong target")
    # The Android importer treats one top-level folder as the mod name.
    prefix = "RiseAim/" if target=="Android" else ""
    guide = "Android.md" if target=="Android" else "PC.md"
    result = {
        PLUGIN:image,
        prefix+"安装说明.md":read(HERE / guide),
        prefix+"按键与实测.md":read(HERE / "Playtest.md"),
        prefix+"README_EN.md":read(HERE / "English.md"),
        prefix+"LICENSE.txt":license_text,
    }
    if target=="Emulator":
        result["PC-Controller.html"]=read(HERE / "PC-Controller.html")
    return result


def write_zip(path, entries):
    with ZipFile(path,"w") as archive:
        for name,data in sorted(entries.items()):
            entry=ZipInfo(name,(2026,12,12,0,0,0))
            entry.create_system=3
            entry.external_attr=0o100644 << 16
            archive.writestr(entry,data,compress_type=ZIP_DEFLATED,compresslevel=9)
    with ZipFile(path) as check:
        if check.testzip() or check.namelist()!=sorted(entries) or any(check.read(k)!=v for k,v in entries.items()):
            raise ValueError("Archive verification failed")
    return sha256(path.read_bytes()).hexdigest()


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build",type=Path,default=ROOT/"build/forge")
    parser.add_argument("--out",type=Path,default=ROOT/"build/forge/dist")
    args=parser.parse_args()
    args.out.mkdir(parents=True,exist_ok=True)
    entries={target:files(args.build,target) for target in BUNDLES}
    manifest=[]
    for target,name in BUNDLES.items():
        value=write_zip(args.out/name,entries[target])
        manifest.append(f"{value}  {name}\n")
    text="".join(manifest)
    (args.out/MANIFEST).write_text(text,encoding="ascii",newline="\n")
    print(text,end="")


if __name__=="__main__":
    main()
