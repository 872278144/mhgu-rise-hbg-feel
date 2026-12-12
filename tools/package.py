"""Build a zip from an explicit list and test its installer in empty game folders."""
from hashlib import sha256
from pathlib import Path
import re
from datetime import date
import subprocess
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
PACKAGE = ROOT / "package"
MODULE = Path("engine_modules/riseaim")
DLL = MODULE / "riseaim.dll"
INI = MODULE / "rise_aim.ini"
LIST = Path("engine_modules/enabled.txt")
FILES = ["安装.bat", "说明.md", "卸载.md", "更新日志.md", "README_EN.md", INI.as_posix()]


def install(folder, success=True):
    proc = subprocess.run(["cmd.exe", "/d", "/c", "安装.bat"], input=b"\r\n",
                          cwd=folder, capture_output=True, timeout=30)
    if (proc.returncode == 0) != success:
        raise RuntimeError(f"installer returned {proc.returncode}: {proc.stdout!r} {proc.stderr!r}")


def test_install(archive, name):
    with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
        game = Path(tmp) / "游戏 & Mods!"
        game.mkdir()
        archive.extractall(game)
        mod = game / name
        install(mod, success=False)
        assert not (game / "engine_modules").exists()
        (game / "mhgurecomp.exe").touch()
        (game / "mhgurecomp.ini").write_bytes(b"[Test]\nPreserve=1\n")
        install(mod)
        assert (game / DLL).read_bytes() == (BUILD / "riseaim.dll").read_bytes()
        assert (game / INI).read_bytes() == (PACKAGE / INI).read_bytes()
        assert (game / LIST).read_text().splitlines() == ["riseaim"]
        previous = b"[Gamepad]\r\nini_version=5\r\npad_aim=LB\r\npad_aim_sens=1.35\r\n"
        (game / INI).write_bytes(previous)
        (game / DLL).write_bytes(b"old")
        other = b"\xef\xbb\xbf# keep\r\nanother_mod"
        (game / LIST).write_bytes(other)
        install(mod)
        assert (game / LIST).read_bytes() == other + b"\r\nriseaim\r\n"
        assert (game / DLL).read_bytes() == (BUILD / "riseaim.dll").read_bytes()
        install(mod)
        assert (game / LIST).read_bytes() == other + b"\r\nriseaim\r\n"
        spaced = b"\xef\xbb\xbf  riseaim\t\r\nanother_mod\n"
        (game / LIST).write_bytes(spaced)
        install(mod)
        assert (game / LIST).read_bytes() == spaced
        assert (game / INI).read_bytes() == previous
        assert (game / "mhgurecomp.ini").read_bytes() == b"[Test]\nPreserve=1\n"
        (mod / "mhgurecomp.exe").touch()
        install(mod)
        assert (mod / LIST).read_text().splitlines() == ["riseaim"]
        (mod / INI).rename(mod / "missing.ini")
        install(mod, success=False)
    print("PASS fresh install, upgrade, user INI, module list, direct layout and error handling")


def main():
    header = (ROOT / "src/version.h").read_text(encoding="utf-8")
    version, = re.findall(r'RISEAIM_VERSION "(v\d+\.\d+\.\d+)"', header)
    name = "MHGU-RiseHBGFeel-" + version
    output = BUILD / (name + ".zip")
    notes = (PACKAGE / "更新日志.md").read_text(encoding="utf-8")
    date_text, = re.findall(r"^## " + re.escape(version) + r"（([0-9-]+)）", notes, re.M)
    released = date.fromisoformat(date_text)
    stamp = (released.year, released.month, released.day, 0, 0, 0)
    files = {filename: (PACKAGE / filename).read_bytes() for filename in FILES}
    files["LICENSE"] = (ROOT / "LICENSE").read_bytes()
    for key in list(files):
        if key.endswith(".md") and key != "卸载.md" and version.encode() not in files[key]:
            raise ValueError(f"Check version text in {key}")
        files[key] = files[key].replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
    files[DLL.as_posix()] = (BUILD / "riseaim.dll").read_bytes()
    if version.encode() not in files[DLL.as_posix()]:
        raise ValueError("DLL version mismatch")
    with zipfile.ZipFile(output, "w") as archive:
        for filename, data in sorted(files.items()):
            info = zipfile.ZipInfo(name + "/" + filename, stamp)
            info.create_system = 0
            info.external_attr = 0x20
            archive.writestr(info, data, compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
    with zipfile.ZipFile(output) as archive:
        assert len(archive.infolist()) == len(files) and archive.testzip() is None
        test_install(archive, name)
    for artifact in [BUILD / "riseaim.dll", output]:
        print(sha256(artifact.read_bytes()).hexdigest(), artifact.name)


if __name__ == "__main__":
    main()
