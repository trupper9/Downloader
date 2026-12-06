"""Applies or checks .clang-format on every C++ file under src.

  python scripts/style/format.py          formats the files in place
  python scripts/style/format.py --check  only reports the files that would change (CI)

Uses the clang-format on PATH (CI installs the pinned version: pip install clang-format==22.1.3),
falling back to the one bundled with Visual Studio. Different versions format differently, so the
version is checked against PINNED_VERSION.

After formatting, run spacing.py: clang-format keeps the blank lines it finds, and spacing.py adds the
ones the rules require.
"""

import os
import pathlib
import re
import shutil
import subprocess
import sys

PINNED_VERSION = "22.1.3"
ROOT = pathlib.Path(__file__).resolve().parents[2]
VSWHERE = pathlib.Path(os.environ.get("ProgramFiles(x86)", "")) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe"


def find_clang_format():
    on_path = shutil.which("clang-format")

    if on_path:
        return on_path

    if not VSWHERE.exists():
        return None

    install = subprocess.run([str(VSWHERE), "-latest", "-property", "installationPath"],
                             capture_output=True, text=True).stdout.strip()
    candidate = pathlib.Path(install) / "VC" / "Tools" / "Llvm" / "x64" / "bin" / "clang-format.exe"

    if not candidate.exists():
        return None

    return str(candidate)


def version_of(tool):
    output = subprocess.run([tool, "--version"], capture_output=True, text=True).stdout
    found = re.search(r"version (\d+\.\d+\.\d+)", output)

    if not found:
        return ""

    return found.group(1)


def source_files():
    listed = subprocess.run(["git", "ls-files", "src/*.cpp", "src/*.h"], cwd=ROOT,
                            capture_output=True, text=True, check=True).stdout

    return [line for line in listed.splitlines() if line]


def main():
    check = "--check" in sys.argv[1:]
    tool = find_clang_format()

    if not tool:
        print("clang-format not found (pip install clang-format==" + PINNED_VERSION + ").")
        return 1

    version = version_of(tool)

    if version != PINNED_VERSION:
        print("clang-format " + version + " found, expected " + PINNED_VERSION + ".")
        return 1

    files = source_files()

    if check:
        result = subprocess.run([tool, "--dry-run", "--Werror", "--style=file", *files], cwd=ROOT)

        if result.returncode != 0:
            print("Run: python scripts/style/format.py && python scripts/style/spacing.py src")
            return 1

        print(str(len(files)) + " files already formatted.")
        return 0

    subprocess.run([tool, "-i", "--style=file", *files], cwd=ROOT, check=True)
    print(str(len(files)) + " files formatted.")

    return 0


if __name__ == "__main__":
    sys.exit(main())
