"""Testes do DownloaderHost.exe falando com ele como o Chrome/Edge (4 bytes de tamanho + JSON).

Não manda "add": isso abriria o app. Cobre origem, limites de tamanho, mensagens quebradas,
"ping" e "config".

uso: python tests/host_tests.py [caminho do DownloaderHost.exe]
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
            label = "FALHOU"
        print(f"[{label}] {name} {detail}")

    reply = talk(host, [OUR_ORIGIN], message("ping"))
    check("ping da nossa extensão responde ok", reply == {"ok": True}, str(reply))

    reply = talk(host, [], message("ping"))
    check("sem origem é recusado", reply is not None and reply.get("ok") is False, str(reply))

    reply = talk(host, [OTHER_ORIGIN], message("ping"))
    check("outra extensão é recusada", reply is not None and reply.get("ok") is False, str(reply))

    reply = talk(host, [OUR_ORIGIN, "--parent-window=0"], message("ping"))
    check("argumentos extras do navegador não atrapalham", reply == {"ok": True}, str(reply))

    reply = talk(host, [OUR_ORIGIN], message("config"))
    has_lists = reply is not None and isinstance(reply.get("captureTypes"), list) and isinstance(reply.get("ignoredSites"), list)
    check("config devolve as listas de captura", reply is not None and reply.get("ok") is True and has_lists)
    check("config devolve as teclas", reply is not None and isinstance(reply.get("preventKeys"), int))
    check("config devolve o \"Salvar como\" do menu desligado", reply is not None and reply.get("captureMenu") is False)

    reply = talk(host, [OUR_ORIGIN], struct.pack("<I", 0))
    check("mensagem vazia é recusada", reply is not None and reply.get("ok") is False, str(reply))

    reply = talk(host, [OUR_ORIGIN], struct.pack("<I", TOO_BIG) + b"{}")
    check("mensagem acima de 1 MB é recusada", reply is not None and reply.get("ok") is False, str(reply))

    reply = talk(host, [OUR_ORIGIN], struct.pack("<I", 100) + b'{"action":')
    check("mensagem cortada é recusada", reply is not None and reply.get("ok") is False, str(reply))

    reply = talk(host, [OUR_ORIGIN], b"")
    check("entrada vazia é recusada", reply is not None and reply.get("ok") is False, str(reply))

    passed = sum(results)
    print(f"\n{passed}/{len(results)} verificações ok")
    sys.exit(passed != len(results))


if __name__ == "__main__":
    main()
