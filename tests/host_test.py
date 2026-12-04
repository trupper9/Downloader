"""Fala com o DownloaderHost.exe do mesmo jeito que o Chrome/Edge (4 bytes de tamanho + JSON).

uso: python tests/host_test.py <DownloaderHost.exe> '<json>'
"""

import json
import struct
import subprocess
import sys
import time

TIMEOUT_SECONDS = 30
LENGTH_BYTES = 4


def talk(host, message):
    payload = json.dumps(message).encode("utf-8")
    started = time.monotonic()
    completed = subprocess.run([host], input=struct.pack("<I", len(payload)) + payload,
                               capture_output=True, timeout=TIMEOUT_SECONDS)
    output = completed.stdout
    if len(output) < LENGTH_BYTES:
        return None, time.monotonic() - started
    length = struct.unpack("<I", output[:LENGTH_BYTES])[0]
    return json.loads(output[LENGTH_BYTES:LENGTH_BYTES + length]), time.monotonic() - started


def main():
    reply, seconds = talk(sys.argv[1], json.loads(sys.argv[2]))
    print(f"resposta: {reply}  ({seconds:.1f}s)")
    sys.exit(not (reply and reply.get("ok")))


if __name__ == "__main__":
    main()
