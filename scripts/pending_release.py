"""Prints the version that should be released now, or nothing.

A version is pending when docs/releases/<version>.md exists, no v<version> tag exists yet and it is newer
than every tag: writing the notes of a new version is what asks for its release (auto-release.yml).

  python scripts/pending_release.py            reads the tags of origin (git ls-remote)
  python scripts/pending_release.py --self-test
"""

import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
NOTES = ROOT / "docs" / "releases"
VERSION = re.compile(r"^(\d+)\.(\d+)\.(\d+)$")


def parse(text):
    found = VERSION.match(text)

    if not found:
        return None

    return tuple(int(part) for part in found.groups())


def pending(note_names, tag_names):
    """The newest version with notes and no tag, if it is newer than every tag."""
    tagged = {parse(name.removeprefix("v")) for name in tag_names}
    tagged.discard(None)
    noted = {parse(name) for name in note_names}
    noted.discard(None)
    candidates = sorted(noted - tagged)

    if not candidates:
        return ""

    newest = candidates[-1]

    if tagged and newest < max(tagged):
        return ""

    return ".".join(str(part) for part in newest)


def remote_tags():
    listed = subprocess.run(["git", "ls-remote", "--tags", "origin"], cwd=ROOT, capture_output=True, text=True,
                            check=True).stdout
    names = []

    for line in listed.splitlines():
        reference = line.split("\t")[-1]

        if reference.endswith("^{}"):
            continue

        names.append(reference.removeprefix("refs/tags/"))

    return names


def self_test():
    cases = [
        (["0.3.4", "0.3.5"], ["v0.3.4", "v0.3.5"], ""),
        (["0.3.4", "0.3.5", "0.3.6"], ["v0.3.4", "v0.3.5"], "0.3.6"),
        # Notes of an old version that never got a tag do not release it now.
        (["0.3.1", "0.3.5"], ["v0.3.5"], ""),
        (["0.3.10", "0.3.9"], ["v0.3.9"], "0.3.10"),
        (["0.1.0"], [], "0.1.0"),
        (["notes", "0.4.0"], ["v0.3.5", "other-tag"], "0.4.0"),
    ]
    failures = 0

    for notes, tags, expected in cases:
        got = pending(notes, tags)

        if got != expected:
            failures += 1
            print(f"[FAIL] notes {notes}, tags {tags}: got {got!r}, expected {expected!r}")

    print(f"{len(cases) - failures}/{len(cases)} checks ok")

    return failures


def main():
    if "--self-test" in sys.argv[1:]:
        return int(self_test() > 0)

    notes = [path.stem for path in NOTES.glob("*.md")]
    print(pending(notes, remote_tags()))

    return 0


if __name__ == "__main__":
    sys.exit(main())
