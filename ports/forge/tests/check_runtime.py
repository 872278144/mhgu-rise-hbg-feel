"""Exercise Rise Aim with MHGURecomp's mod directory scan, loader and interpreter.
Supply the root of an official 0.22.1 or 0.22.2 source checkout, not a game directory.
This test runs only our own NRO, with synthetic data and stub Forge services.
"""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile
from zipfile import ZipFile

HERE = Path(__file__).resolve().parent
BUILD = HERE.parents[2] / "build/forge"
PLUGIN = "RiseAim/romfs/nativeNX/plugins/riseaim.nro"


def test(source, cc, build, package):
    rt = source.resolve() / "runtime"
    sources = [rt / (unit+".c") for unit in ("modorder","loader","interp","neon","simd_int")]
    if not all(path.is_file() for path in sources):
        raise SystemExit(f"Expected original MHGURecomp source code in {rt}")
    build = build.resolve()
    nro = (build/"Android.nro").read_bytes()
    with tempfile.TemporaryDirectory(dir=build) as tmp:
        tmp = Path(tmp)
        mods = tmp / "mods"
        if package:
            with ZipFile(package) as archive:
                paths = archive.namelist()
                assert archive.testzip() is None and len(paths)==len(set(paths))
                assert all(p.startswith("RiseAim/") and ".." not in p and "\\" not in p and
                           ":" not in p for p in paths)
                assert [p for p in paths if p.endswith(".nro")] == [PLUGIN]
                assert archive.read(PLUGIN) == nro
                archive.extractall(mods)
        else:
            (mods/PLUGIN).parent.mkdir(parents=True)
            (mods/PLUGIN).write_bytes(nro)
        runner = tmp / ("runtime_test.exe" if os.name=="nt" else "runtime_test")
        subprocess.run([cc, "-DMHGU_NO_JIT", "-O2", "-ffp-contract=off", "-I", rt,
                        HERE/"runtime_test.c", *sources, "-lm", "-pthread", "-o", runner],
                       check=True, timeout=120)
        env = {**os.environ, "MHGU_MODS_DIR":"mods"}
        subprocess.run([runner], cwd=tmp, env=env, check=True, timeout=45)


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("Run tests without Python optimization (-O)")
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source",type=Path)
    parser.add_argument("--cc",default="clang")
    parser.add_argument("--build",type=Path,default=BUILD)
    parser.add_argument("--package",type=Path,help="Also check the packaged Android ZIP and its folder structure")
    args=parser.parse_args()
    test(args.source,args.cc,args.build,args.package)
