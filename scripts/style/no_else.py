"""Finds every `else`, `else if` and ternary `?:` in C++ code.

Comments, string literals and character literals are ignored.

Usage:  python no_else.py <file or folder> [...]
        Exits with code 1 when something is found, so it can run in CI or a pre-commit hook.
"""
import pathlib
import re
import sys

EXTENSIONS = {".h", ".hpp", ".hh", ".hxx", ".inl", ".ipp", ".c", ".cc", ".cpp", ".cxx", ".ixx", ".cppm"}
SKIPPED_FOLDERS = {".git", "build", "out", "third_party", "external", "vendor", "_deps"}

ELSE_WORD = re.compile(r"\belse\b")
RAW_STRING = re.compile(r'R"([^(\s]*)\(.*?\)\1"', re.DOTALL)
BLOCK_COMMENT = re.compile(r"/\*.*?\*/", re.DOTALL)
LINE_COMMENT = re.compile(r"//[^\n]*")
STRING = re.compile(r'"(\\.|[^"\\\n])*"')
CHARACTER = re.compile(r"'(\\.|[^'\\\n])*'")


def blank_out(match):
    return re.sub(r"[^\n]", " ", match.group(0))


def code_only(text):
    for pattern in (RAW_STRING, BLOCK_COMMENT, LINE_COMMENT, STRING, CHARACTER):
        text = pattern.sub(blank_out, text)

    return text


def problems_in(path):
    original = path.read_text(encoding="utf-8", errors="replace").splitlines()
    cleaned = code_only("\n".join(original)).splitlines()
    found = []

    for number, line in enumerate(cleaned, start=1):
        if ELSE_WORD.search(line):
            found.append((number, "else", original[number - 1].strip()))
            continue

        if "?" in line:
            found.append((number, "ternary ?:", original[number - 1].strip()))

    return found


def is_skipped(path):
    return any(part in SKIPPED_FOLDERS for part in path.parts)


def source_files(targets):
    for target in targets:
        path = pathlib.Path(target)

        if path.is_file():
            yield path
            continue

        for candidate in sorted(path.rglob("*")):
            if candidate.suffix.lower() in EXTENSIONS and not is_skipped(candidate):
                yield candidate


def main():
    targets = sys.argv[1:]

    if not targets:
        print(__doc__)
        sys.exit(2)

    total = 0

    for path in source_files(targets):
        for number, kind, text in problems_in(path):
            print(f"{path.as_posix()}:{number}: {kind}: {text}")
            total += 1

    if total:
        print(f"\n{total} forbidden construct(s). Use guard clauses, lookup tables or a switch that returns.")
        sys.exit(1)

    print("No else and no ternary found.")


if __name__ == "__main__":
    main()
