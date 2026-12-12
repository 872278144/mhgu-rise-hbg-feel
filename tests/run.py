"""Exercise movement and the actual DLL with an isolated simulated engine."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"
SCENARIOS = {
    "0.20.3": ["fallback"],
    "0.21.1": ["fallback"],
    "0.22.1": ["fallback", "delayed", "rollback"],
    "0.22.2": ["normal", "probe", "strafe-off"],
    "0.22.2-7-g123": ["missing"],
    "unknown": ["override"],
    "0.23.0": ["future", "duplicate", "bad-slot", "reordered", "wrong-class", "overflow"],
}


def main():
    subprocess.run([BUILD / "aim_test.exe"], timeout=20, check=True)
    ini = (ROOT / "package/engine_modules/riseaim/rise_aim.ini").read_bytes()
    assert b"aim_strafe=1" in ini
    for version, cases in SCENARIOS.items():
        for case in cases:
            with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
                target = Path(tmp) / "engine_modules/riseaim"
                target.mkdir(parents=True)
                settings = ini.replace(b"aim_strafe=1", b"aim_strafe=0") if case == "strafe-off" else ini
                (target / "rise_aim.ini").write_bytes(settings)
                subprocess.run([BUILD / "mock_host.exe", BUILD / "riseaim.dll", version, case],
                               cwd=target, timeout=15, check=True)


if __name__ == "__main__":
    main()
