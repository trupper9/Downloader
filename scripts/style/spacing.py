"""Makes C++ code breathe: one blank line separates the blocks.

- after a closing block (}  };  });) when another statement follows;
- before if/for/while/switch/try/return/throw when the previous line ends a statement
  (comments attached to a statement count as part of it);
- exception: a short early exit ({ x; return; }) stays glued.

Usage:  python spacing.py <file or folder> [...]            fixes the files
        python spacing.py --check <file or folder> [...]    only reports (exit code 1 if something would change)
"""
import pathlib
import re
import sys

EXTENSIONS = {".h", ".hpp", ".hh", ".hxx", ".inl", ".ipp", ".cc", ".cpp", ".cxx", ".ixx", ".cppm"}
SKIPPED_FOLDERS = {".git", "build", "out", "third_party", "external", "vendor", "_deps"}

CLOSE = re.compile(r"^\}\)*;?\s*(//.*)?$")
STARTS = re.compile(r"^(if \(|if constexpr \(|for \(|while \(|switch \(|try \{|return\b|co_return\b|co_await\b|throw\b)")
STAYS_GLUED_AFTER_CLOSE = re.compile(r"^(\}|\)|case\b|default:|catch\b|while\b|#|public:|private:|protected:|\.)")
EARLY_EXIT = re.compile(r"^((co_)?return\b.*|break|continue);$")


def is_comment(text):
    return text.startswith("//") or text.startswith("*") or text.startswith("/*")


def needs_blank_line(text, previous):
    if not previous:
        return False

    starts_statement = bool(STARTS.match(text)) and not is_comment(text)
    ends_statement = previous.endswith(";") or bool(CLOSE.match(previous))

    if starts_statement and ends_statement:
        return True

    return bool(CLOSE.match(previous)) and not STAYS_GLUED_AFTER_CLOSE.match(text)


def spaced(lines):
    out = []

    for line in lines:
        text = line.strip()

        if not text or not out:
            out.append(line)
            continue

        above = len(out) - 1

        while above >= 0 and is_comment(out[above].strip()):
            above -= 1

        previous = ""

        if above >= 0:
            previous = out[above].strip()

        if needs_blank_line(text, previous) and previous != "":
            out.insert(above + 1, "")

        out.append(line)

    return out


def tightened(lines):
    out = []

    for index, line in enumerate(lines):
        is_removable = line.strip() == "" and len(out) > 1 and index + 2 < len(lines)

        if is_removable:
            opens_block = out[-2].strip().endswith("{")
            exits = EARLY_EXIT.match(lines[index + 1].strip())
            closes = lines[index + 2].strip().startswith("}")

            if opens_block and exits and closes and not out[-1].strip().startswith("//"):
                continue

        out.append(line)

    return out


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


def process(path, check):
    raw = path.read_bytes().decode("utf-8")
    new_line = "\n"

    if "\r\n" in raw:
        new_line = "\r\n"

    lines = raw.replace("\r\n", "\n").split("\n")
    result = tightened(spaced(lines))

    if result == lines:
        return False

    if not check:
        path.write_bytes(new_line.join(result).encode("utf-8"))

    return True


def main():
    check = "--check" in sys.argv
    targets = [argument for argument in sys.argv[1:] if argument != "--check"]

    if not targets:
        print(__doc__)
        sys.exit(2)

    label = "spaced: "

    if check:
        label = "needs spacing: "

    pending = [path for path in source_files(targets) if process(path, check)]

    for path in pending:
        print(label + path.as_posix())

    if check and pending:
        print("Run: python spacing.py " + " ".join(targets))
        sys.exit(1)


if __name__ == "__main__":
    main()
