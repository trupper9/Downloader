"""Tests DownloaderHost.exe by talking to it like Chrome/Edge (4 bytes of length + JSON).

It does not send "add": that would open the app. Covers origin, size limits, broken messages,
"ping" e "config".

usage: python tests/host_tests.py [path to DownloaderHost.exe]
"""

import json
import os
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_HOST = os.path.join(HERE, "..", "bin", "x64", "Release", "DownloaderHost.exe")
OUR_ORIGIN = "chrome-extension://mfeciionjbclfpmmcmofhgpgapegicoc/"
OTHER_ORIGIN = "chrome-extension://aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa/"
TIMEOUT_SECONDS = 30
LENGTH_BYTES = 4
TOO_BIG = 2 * 1024 * 1024


def framed(payload):
    return struct.pack("<I", len(payload)) + payload


def talk(host, arguments, raw_input):
    completed = subprocess.run([host, *arguments], input=raw_input, capture_output=True, timeout=TIMEOUT_SECONDS)
    output = completed.stdout
    if len(output) < LENGTH_BYTES:
        return None
    length = struct.unpack("<I", output[:LENGTH_BYTES])[0]
    body = output[LENGTH_BYTES:LENGTH_BYTES + length]
    if len(body) != length:
        return None
    return json.loads(body)


def message(action):
    return framed(json.dumps({"action": action}).encode("utf-8"))


def main():
    host = DEFAULT_HOST
    if len(sys.argv) > 1:
        host = sys.argv[1]
    host = os.path.abspath(host)
    results = []

    def check(name, passed, detail=""):
        results.append(passed)
        label = "    ok"
        if not passed:
            label = "FAILED"
        print(f"[{label}] {name} {detail}")

    reply = talk(host, [OUR_ORIGIN], message("ping"))
    check("ping from our extension answers ok", reply == {"ok": True}, str(reply))

    reply = talk(host, [], message("ping"))
    check("no origin is refused", reply is not None and reply.get("ok") is False, str(reply))

    reply = talk(host, [OTHER_ORIGIN], message("ping"))
    check("another extension is refused", reply is not None and reply.get("ok") is False, str(reply))

    reply = talk(host, [OUR_ORIGIN, "--parent-window=0"], message("ping"))
    check("extra browser arguments do not get in the way", reply == {"ok": True}, str(reply))

    reply = talk(host, [OUR_ORIGIN], message("config"))
    lists = ("captureTypes", "ignoredSites", "browserLinks")
    has_lists = reply is not None and all(isinstance(reply.get(name), list) for name in lists)
    check("config returns the capture lists", reply is not None and reply.get("ok") is True and has_lists)
    check("config returns the keys", reply is not None and isinstance(reply.get("preventKeys"), int))
    check("config returns menu \"Save as\" turned off", reply is not None and reply.get("captureMenu") is False)

    reply = talk(host, [OUR_ORIGIN], struct.pack("<I", 0))
    check("an empty message is refused", reply is not None and reply.get("ok") is False, str(reply))

    reply = talk(host, [OUR_ORIGIN], struct.pack("<I", TOO_BIG) + b"{}")
    check("a message above 1 MB is refused", reply is not None and reply.get("ok") is False, str(reply))

    reply = talk(host, [OUR_ORIGIN], struct.pack("<I", 100) + b'{"action":')
    check("a cut message is refused", reply is not None and reply.get("ok") is False, str(reply))

    reply = talk(host, [OUR_ORIGIN], b"")
    check("empty input is refused", reply is not None and reply.get("ok") is False, str(reply))

    passed = sum(results)
    print(f"\n{passed}/{len(results)} checks ok")
    sys.exit(passed != len(results))


if __name__ == "__main__":
    main()
