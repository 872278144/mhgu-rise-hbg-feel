"""Verify the ZIPs, exercise both shipped plugins and rebuild from the shipped source."""
import argparse
from hashlib import sha256
from pathlib import Path, PurePosixPath
import subprocess
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile

import run_arm
PORT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(PORT))
import package


def verify(dist, cc, ld, scratch):
    lines=(dist/package.MANIFEST).read_text(encoding="ascii").splitlines()
    expected=[sha256((dist/n).read_bytes()).hexdigest()+"  "+n for n in package.BUNDLES.values()]
    assert lines==expected
    plugins={}
    for target,name in package.BUNDLES.items():
        with ZipFile(dist/name) as z:
            files=z.namelist()
            assert not z.testzip() and len(files)==len(set(s.casefold() for s in files))
            for s in files:
                p=PurePosixPath(s)
                assert not p.is_absolute() and ".." not in p.parts and "\\" not in s and ":" not in s
                assert not z.getinfo(s).is_dir() and z.getinfo(s).file_size>0
                assert not s.lower().endswith((".exe",".apk",".dll",".bin",".npdm",".elf",".ini",".o",".so"))
            if target=="Source":
                assert set(files)=={"LICENSE"} | {"ports/forge/"+p for p in package.SOURCE}
                for f in files:
                    assert z.read(f)==package.read(package.ROOT/f), f
                z.extractall(scratch)
            else:
                prefix="RiseAim/" if target=="Android" else ""
                names={package.PLUGIN} | {prefix+f for f in ("安装说明.md","按键与实测.md","README_EN.md","LICENSE.txt")}
                if target=="Emulator":
                    names.add("PC-Controller.html")
                    assert z.read("PC-Controller.html")==package.read(PORT/"PC-Controller.html")
                assert set(files)==names
                assert "0.1.0" in z.read(prefix+"安装说明.md").decode("utf-8")
                image=z.read(package.PLUGIN)
                run_arm.run(image,target)
                plugins[target]=image
    assert plugins["Android"]!=plugins["Emulator"]
    clean_port=scratch/"ports/forge"
    subprocess.run([sys.executable,clean_port/"build.py","--cc",cc,"--ld",ld],
                   cwd=scratch,check=True,timeout=90)
    for target,image in plugins.items():
        assert image==(scratch/"build/forge"/(target+".nro")).read_bytes(), target
    subprocess.run([sys.executable,clean_port/"package.py"],cwd=scratch,check=True,timeout=30)
    for filename in [*package.BUNDLES.values(),package.MANIFEST]:
        assert (dist/filename).read_bytes()==(scratch/"build/forge/dist"/filename).read_bytes(),filename
    print("PASS ZIP inventory, CRC, hashes, both packaged plugins, clean rebuild and byte-identical repack")


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("Run tests without Python optimization (-O)")
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dist",type=Path,default=run_arm.OUT/"dist")
    parser.add_argument("--cc",default="clang")
    parser.add_argument("--ld",default="ld.lld")
    args=parser.parse_args()
    with TemporaryDirectory(dir=run_arm.OUT,prefix="rebuild-") as tmp:
        verify(args.dist.resolve(),args.cc,args.ld,Path(tmp).resolve())
