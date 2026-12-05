"""Runs clang-tidy (rules in .clang-tidy) on the C++ files of the given folders.

The projects build with MSBuild, so there is no compile_commands.json: every file gets the same
flags the projects use (C++20, Windows headers, src/Core on the include path). Files run in
parallel. Exits with code 1 when clang-tidy reports anything.

usage: python scripts/style/tidy.py src/Core [src/NativeHost ...]
"""

import concurrent.futures
import json
import os
import pathlib
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
SOURCE_ROOT = ROOT / "src"
FLAGS = ["--driver-mode=cl", "/std:c++20", "/EHsc", "/DWIN32_LEAN_AND_MEAN", "/DNOMINMAX", "/DUNICODE", "/D_UNICODE",
         '/DDOWNLOADER_VERSION="dev"', "/I" + str(ROOT / "src" / "Core")]
APP_FOLDER = "src/App"
APP_ASSETS = ROOT / "src" / "App" / "obj" / "project.assets.json"
APP_GENERATED = ROOT / "obj" / "x64" / "Release" / "App" / "Generated Files"
# DirectXMath (pulled in by the WinRT headers) wants cpuid.h for its intrinsics; clang-tidy does not need them.
APP_DEFINES = ["/D_XM_NO_INTRINSICS_", "/I" + str(ROOT / "src" / "App")]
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


# The App needs the C++/WinRT projection made by the build and the NuGet package headers. They are
# passed as system headers (-imsvc): clang-tidy then skips them, which takes a file from minutes to
# seconds and keeps the findings to our own code.
def app_flags():
    if not APP_GENERATED.exists() or not APP_ASSETS.exists():
        sys.exit("build the App first (Release): clang-tidy needs its generated C++/WinRT headers")

    assets = json.loads(APP_ASSETS.read_text(encoding="utf-8"))
    packages = pathlib.Path(next(iter(assets["packageFolders"])))
    folders = [APP_GENERATED, ROOT / "third_party" / "velopack" / "include"]

    for library in assets["libraries"]:
        name, version = library.split("/")
        include = packages / name.lower() / version / "include"

        if include.exists():
            folders.append(include)

    return APP_DEFINES + ["-imsvc" + str(folder) for folder in folders]


def flags_for(folder):
    if pathlib.PurePosixPath(folder) == pathlib.PurePosixPath(APP_FOLDER):
        return FLAGS + app_flags()

    return FLAGS


def source_files(folders):
    for folder in folders:
        flags = flags_for(folder)

        for path in sorted((ROOT / folder).glob("*.cpp")):
            yield path, flags


# Only findings in our own code count, as HeaderFilterRegex in .clang-tidy intends. The path-based
# analyzer checks ignore that filter and report inside the generated C++/WinRT headers (it cannot
# see that projected objects never hold a null ABI pointer); those lines are not about our code.
def is_our_finding(line):
    if ": error: " not in line and ": warning: " not in line:
        return False

    location = pathlib.Path(line.split(":", 2)[0] + ":" + line.split(":", 2)[1]).resolve()

    return SOURCE_ROOT in location.parents


def run(tool, path, flags):
    result = subprocess.run([tool, str(path), "--quiet", "--", *flags], capture_output=True, text=True,
                            encoding="utf-8", errors="replace", cwd=ROOT)
    findings = [line for line in result.stdout.splitlines() if is_our_finding(line)]

    return path, findings


def main():
    folders = sys.argv[1:]

    if not folders:
        print(__doc__)
        sys.exit(2)

    tool = clang_tidy()
    findings = set()

    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count()) as pool:
        for path, found in pool.map(lambda item: run(tool, *item), source_files(folders)):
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
