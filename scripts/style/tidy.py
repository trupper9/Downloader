"""Runs clang-tidy (rules in .clang-tidy) on the C++ files of the given folders.

The projects build with MSBuild, so there is no compile_commands.json: every file gets the same
flags the projects use (C++20, Windows headers, src/Core on the include path). Files run in
parallel. Exits with code 1 when clang-tidy reports anything.

usage: python scripts/style/tidy.py src/Core [src/NativeHost ...]
"""

import concurrent.futures
import os
import pathlib
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
FLAGS = ["--driver-mode=cl", "/std:c++20", "/EHsc", "/DWIN32_LEAN_AND_MEAN", "/DNOMINMAX", "/DUNICODE", "/D_UNICODE",
         '/DDOWNLOADER_VERSION="dev"', "/I" + str(ROOT / "src" / "Core")]
VSWHERE = pathlib.Path(os.environ.get("ProgramFiles(x86)", "")) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe"


# The clang-tidy that comes with Visual Studio first: its version matches the checks in .clang-tidy
# better than whatever LLVM happens to be on PATH.
def visual_studio_clang_tidy():
    if not VSWHERE.exists():
        return None

    install = subprocess.run([str(VSWHERE), "-latest", "-property", "installationPath"], capture_output=True,
                             text=True, check=True).stdout.strip()
    candidate = pathlib.Path(install) / "VC" / "Tools" / "Llvm" / "x64" / "bin" / "clang-tidy.exe"

    if not candidate.exists():
        return None

    return str(candidate)


def clang_tidy():
    found = visual_studio_clang_tidy() or shutil.which("clang-tidy")

    if not found:
        sys.exit("clang-tidy not found: install the C++ Clang tools for Visual Studio")

    return found


def source_files(folders):
    for folder in folders:
        yield from sorted((ROOT / folder).glob("*.cpp"))


def run(tool, path):
    result = subprocess.run([tool, str(path), "--quiet", "--", *FLAGS], capture_output=True, text=True,
                            encoding="utf-8", errors="replace", cwd=ROOT)
    findings = [line for line in result.stdout.splitlines() if ": error: " in line or ": warning: " in line]

    return path, findings


def main():
    folders = sys.argv[1:]

    if not folders:
        print(__doc__)
        sys.exit(2)

    tool = clang_tidy()
    findings = set()

    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count()) as pool:
        for path, found in pool.map(lambda path: run(tool, path), source_files(folders)):
            findings.update(found)
            print(f"{len(found):3} {path.relative_to(ROOT).as_posix()}")

    for line in sorted(findings):
        print(line)

    if findings:
        print(f"\n{len(findings)} clang-tidy finding(s).")
        sys.exit(1)

    print("\nclang-tidy found nothing.")


if __name__ == "__main__":
    main()
