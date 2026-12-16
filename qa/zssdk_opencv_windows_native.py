"""Public native Windows smoke helpers; no private SDK source or binary."""
from pathlib import Path
import os
import re
import shutil
import subprocess
import sys

DLLS = {"libopencv_core4140.dll", "libopencv_imgproc4140.dll"}
IMPLIBS = {"libopencv_core4140.dll.a", "libopencv_imgproc4140.dll.a"}
CASES = {"version", "otsu-constant", "otsu-bimodal", "adaptive-equality", "strided-bgr", "repeat-200"}
SYSTEM = {"kernel32.dll","kernelbase.dll","ntdll.dll","msvcrt.dll","ucrtbase.dll",
          "advapi32.dll","user32.dll","ole32.dll","oleaut32.dll","shell32.dll",
          "gdi32.dll","ws2_32.dll","bcrypt.dll","crypt32.dll","version.dll",
          "secur32.dll","psapi.dll","shlwapi.dll","comdlg32.dll","winmm.dll"}

def stage(src, dst):
    for name in sorted(DLLS | IMPLIBS):
        files = list(src.rglob(name))
        if len(files) != 1:
            raise RuntimeError(f"expected exactly one {name}, got {len(files)}")
        shutil.copy2(files[0], dst / name)
    if {p.name.lower() for p in dst.glob("*.dll")} != DLLS:
        raise RuntimeError("unexpected staged DLL inventory")

def audit(objdump, directory):
    for name in sorted(DLLS | {"smoke.exe"}):
        p = directory / name
        arch = subprocess.check_output([objdump, "-f", str(p)], text=True)
        if "coff-x86-64" not in arch.lower():
            raise RuntimeError(f"wrong PE machine: {name}")
        out = subprocess.check_output([objdump, "-p", str(p)], text=True)
        deps = {d.lower() for d in re.findall(r"DLL Name:\s*(\S+)", out)}
        if not deps:
            raise RuntimeError(f"missing PE import data: {name}")
        invalid = {d for d in deps if d not in DLLS | SYSTEM and
                   not d.startswith(("api-ms-win-crt-", "api-ms-win-core-"))}
        if invalid:
            raise RuntimeError(f"unexpected DLL imports: {name}: {sorted(invalid)}")
        print(name, sorted(deps))
    print("PASS PE import closure")

def run(directory):
    directory = directory.resolve()
    env = dict(os.environ)
    win = Path(env["SystemRoot"])
    env["PATH"] = os.pathsep.join([str(win / "System32"), str(win)])
    result = subprocess.run([str(directory / "smoke.exe")], cwd=directory,
                            env=env, text=True, capture_output=True, timeout=45)
    print(result.stdout)
    print(result.stderr, file=sys.stderr)
    seen = set(re.findall(r"^PASS (\S+)$", result.stdout, re.M))
    if result.returncode or seen != CASES:
        raise RuntimeError(f"native execution failed: exit={result.returncode}; cases={seen}")
    print("PASS native Windows OpenCV; toolchain absent from process PATH")

if __name__ == "__main__":
    mode, *args = sys.argv[1:]
    if mode == "stage": stage(Path(args[0]), Path(args[1]))
    elif mode == "audit": audit(args[0], Path(args[1]))
    elif mode == "run": run(Path(args[0]))
    else: raise ValueError(mode)
