"""Testes ponta a ponta do motor (dl.exe) contra o range_server.py local.

uso: python tests/engine_tests.py [caminho do dl.exe]
"""

import hashlib
import json
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_DL = os.path.join(HERE, "..", "bin", "x64", "Release", "dl.exe")
THROTTLED_PORT = 8765
FAST_PORT = 8766
PER_CONNECTION_KBPS = 2048
MEGABYTE = 1024 * 1024
EXIT_COMPLETED = 0
EXIT_FAILED = 1
EXIT_PAUSED = 2
SERVER_START_SECONDS = 1.5


def make_file(path, megabytes, seed):
    generator = hashlib.sha256(str(seed).encode())
    block = b"".join(hashlib.sha256(generator.digest() + bytes([i])).digest() for i in range(256))
    with open(path, "wb") as target:
        for index in range(megabytes * MEGABYTE // len(block)):
            target.write(hashlib.sha256(block + index.to_bytes(4, "little")).digest() * (len(block) // 32))


def digest(path):
    hasher = hashlib.sha256()
    with open(path, "rb") as source:
        for block in iter(lambda: source.read(MEGABYTE), b""):
            hasher.update(block)
    return hasher.hexdigest()


def start_server(root, port, extra):
    command = [sys.executable, "-I", os.path.join(HERE, "range_server.py"), "--root", root, "--port", str(port)]
    return subprocess.Popen(command + extra, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def server_stats(port, reset=False):
    suffix = "/stats"
    if reset:
        suffix = "/stats/reset"
    with urllib.request.urlopen(f"http://127.0.0.1:{port}{suffix}") as response:
        return json.loads(response.read())


class Runner:
    def __init__(self, dl, workdir):
        self.dl = dl
        self.workdir = workdir
        self.results = []

    def run(self, url, output, *extra, timeout=120):
        command = [self.dl, url, "-o", output, "-q", *extra]
        started = time.monotonic()
        completed = subprocess.run(command, capture_output=True, text=True, encoding="utf-8", errors="replace",
                                   timeout=timeout)
        return completed.returncode, time.monotonic() - started, completed.stdout + completed.stderr

    def start(self, url, output, *extra):
        command = [self.dl, url, "-o", output, "-q", *extra]
        return subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                creationflags=subprocess.CREATE_NEW_PROCESS_GROUP)

    def check(self, name, condition, detail=""):
        self.results.append((name, bool(condition), detail))
        mark = "FALHOU"
        if condition:
            mark = "ok"
        print(f"[{mark:>6}] {name} {detail}", flush=True)


def fresh_dir(base, name):
    path = os.path.join(base, name)
    shutil.rmtree(path, ignore_errors=True)
    os.makedirs(path)
    return path


def test_speedup(runner, files, out):
    url = f"http://127.0.0.1:{THROTTLED_PORT}/plain/big.bin"
    code1, single, _ = runner.run(url, fresh_dir(out, "single"), "-c", "1")
    code8, multi, _ = runner.run(url, fresh_dir(out, "multi"), "-c", "8")
    runner.check("1 conexão completa", code1 == EXIT_COMPLETED, f"{single:.1f}s")
    runner.check("8 conexões completa", code8 == EXIT_COMPLETED, f"{multi:.1f}s")
    runner.check("8 conexões é bem mais rápido", multi * 3 < single, f"{single / max(multi, 0.01):.1f}x")
    runner.check("hash com 8 conexões", digest(os.path.join(out, "multi", "big.bin")) == files["big.bin"])


def test_graceful_resume(runner, files, out):
    url = f"http://127.0.0.1:{THROTTLED_PORT}/plain/big.bin"
    target = fresh_dir(out, "pause")
    process = runner.start(url, target, "-c", "2")
    time.sleep(3)
    os.kill(process.pid, signal.CTRL_BREAK_EVENT)
    process.wait(timeout=30)
    state = os.path.join(target, "big.bin.dlstate")
    runner.check("Ctrl+C pausa (código 2)", process.returncode == EXIT_PAUSED, f"código {process.returncode}")
    runner.check("estado gravado ao pausar", os.path.exists(state) and os.path.exists(state[:-8] + ".dlpart"))
    server_stats(THROTTLED_PORT, reset=True)
    code, seconds, output = runner.run(url, target, "-c", "4")
    runner.check("retoma após pausa", code == EXIT_COMPLETED, f"{seconds:.1f}s {output.strip()[-80:]}")
    runner.check("hash após retomar", digest(os.path.join(target, "big.bin")) == files["big.bin"])
    runner.check("estado apagado ao concluir", not os.path.exists(state))


def test_crash_resume(runner, files, out):
    url = f"http://127.0.0.1:{THROTTLED_PORT}/plain/big.bin"
    target = fresh_dir(out, "crash")
    process = runner.start(url, target, "-c", "2")
    time.sleep(4.5)
    process.kill()
    process.wait()
    state = os.path.join(target, "big.bin.dlstate")
    runner.check("estado existe após kill", os.path.exists(state))
    saved_segments = sum(1 for line in open(state, encoding="utf-8") if line.startswith("segment="))
    runner.check("estado tem segmentos pendentes", saved_segments > 0, f"{saved_segments} segmentos")
    started = time.monotonic()
    code, _, output = runner.run(url, target, "-c", "8")
    elapsed = time.monotonic() - started
    runner.check("retoma após kill", code == EXIT_COMPLETED, f"{elapsed:.1f}s {output.strip()[-80:]}")
    runner.check("hash após kill", digest(os.path.join(target, "big.bin")) == files["big.bin"])


def test_simple_modes(runner, files, out):
    cases = [
        ("sem Range (1 conexão)", FAST_PORT, "norange", "medium.bin", "peak", lambda value: value == 1),
        ("tamanho desconhecido (chunked)", FAST_PORT, "chunked", "medium.bin", "peak", lambda value: value == 1),
        ("conexões caindo (flaky)", FAST_PORT, "flaky", "big.bin", "dropped", lambda value: value >= 1),
        # No servidor lento as 8 conexões com certeza se sobrepõem e ele precisa recusar as extras.
        ("servidor limita conexões (503)", THROTTLED_PORT, "limited", "medium.bin", "rejected", lambda value: value >= 1),
    ]
    for name, port, mode, file_name, counter, expected in cases:
        target = fresh_dir(out, mode)
        server_stats(port, reset=True)
        code, seconds, output = runner.run(f"http://127.0.0.1:{port}/{mode}/{file_name}", target, "-c", "8")
        runner.check(name, code == EXIT_COMPLETED, f"{seconds:.1f}s {output.strip()[-100:]}")
        saved = os.path.join(target, file_name)
        runner.check(f"hash: {name}", os.path.exists(saved) and digest(saved) == files[file_name])
        observed = server_stats(port)[counter]
        runner.check(f"contador do servidor: {name}", expected(observed), f"{counter}={observed}")


def test_changed_file(runner, files, out, root):
    url = f"http://127.0.0.1:{THROTTLED_PORT}/plain/changing.bin"
    target = fresh_dir(out, "changed")
    process = runner.start(url, target, "-c", "1")
    time.sleep(3)
    os.kill(process.pid, signal.CTRL_BREAK_EVENT)
    process.wait(timeout=30)
    make_file(os.path.join(root, "changing.bin"), 16, seed=99)
    expected = digest(os.path.join(root, "changing.bin"))
    code, _, output = runner.run(url, target, "-c", "4")
    runner.check("arquivo mudou: pausou antes de terminar", process.returncode == EXIT_PAUSED)
    runner.check("arquivo mudou: recomeça do zero", code == EXIT_COMPLETED, output.strip()[-80:])
    runner.check("arquivo mudou: hash da versão nova", digest(os.path.join(target, "changing.bin")) == expected)


def test_errors_and_names(runner, files, out):
    target = fresh_dir(out, "names")
    code, seconds, _ = runner.run(f"http://127.0.0.1:{FAST_PORT}/plain/nao-existe.bin", target)
    runner.check("404 falha rápido", code == EXIT_FAILED and seconds < 10, f"{seconds:.1f}s")
    url = f"http://127.0.0.1:{FAST_PORT}/plain/medium.bin"
    runner.run(url, target)
    runner.run(url, target)
    runner.check("nome repetido vira 'medium (1).bin'", os.path.exists(os.path.join(target, "medium (1).bin")))


def test_redirect_security(runner, files, out):
    base = f"http://127.0.0.1:{FAST_PORT}"
    cookie = ["-H", "Cookie: sessao=segredo"]
    cases = [
        ("redirecionamento na mesma origem mantém o cookie", "same-origin", EXIT_COMPLETED),
        ("redirecionamento para outra origem descarta o cookie", "other-origin", EXIT_COMPLETED),
        ("redirecionamento para file:// é recusado", "to-file", EXIT_FAILED),
        ("redirecionamento em loop desiste", "loop", EXIT_FAILED),
    ]
    for name, mode, expected in cases:
        target = fresh_dir(out, "redirect-" + mode)
        code, seconds, output = runner.run(f"{base}/{mode}/medium.bin", target, "-c", "4", *cookie)
        runner.check(name, code == expected, f"{seconds:.1f}s {output.strip()[-100:]}")
    saved = os.path.join(out, "redirect-other-origin", "medium.bin")
    runner.check("hash depois de redirecionar", os.path.exists(saved) and digest(saved) == files["medium.bin"])


def test_mark_of_the_web(runner, files, out):
    target = fresh_dir(out, "motw")
    url = f"http://127.0.0.1:{FAST_PORT}/plain/medium.bin"
    runner.run(url, target, "-H", "Referer: http://127.0.0.1/pagina")
    zone = ""
    try:
        with open(os.path.join(target, "medium.bin:Zone.Identifier"), encoding="utf-8") as stream:
            zone = stream.read()
    except OSError:
        zone = ""
    runner.check("arquivo baixado recebe a marca da web (ZoneId=3)", "ZoneId=3" in zone, zone.replace("\r\n", " | "))
    runner.check("marca guarda a origem do arquivo", f"HostUrl={url}" in zone)


def test_header_injection(runner, files, out):
    target = fresh_dir(out, "injection")
    url = f"http://127.0.0.1:{FAST_PORT}/plain/medium.bin"
    server_stats(FAST_PORT, reset=True)
    code, _, _ = runner.run(url, target, "-H", "Referer: x\r\nCookie: injetado=1")
    cookie = server_stats(FAST_PORT).get("last_cookie", "")
    runner.check("quebra de linha não cria cabeçalho novo", code == EXIT_COMPLETED and cookie == "", f"Cookie={cookie!r}")


def main():
    dl = DEFAULT_DL
    if len(sys.argv) > 1:
        dl = sys.argv[1]
    dl = os.path.abspath(dl)
    base = tempfile.mkdtemp(prefix="dltest-")
    root = fresh_dir(base, "server")
    out = fresh_dir(base, "out")
    make_file(os.path.join(root, "big.bin"), 32, seed=1)
    make_file(os.path.join(root, "medium.bin"), 8, seed=2)
    make_file(os.path.join(root, "changing.bin"), 16, seed=3)
    files = {name: digest(os.path.join(root, name)) for name in os.listdir(root)}

    servers = [
        start_server(root, THROTTLED_PORT, ["--per-conn-kbps", str(PER_CONNECTION_KBPS)]),
        start_server(root, FAST_PORT, ["--max-conns", "3"]),
    ]
    time.sleep(SERVER_START_SECONDS)
    runner = Runner(dl, base)
    try:
        test_speedup(runner, files, out)
        test_graceful_resume(runner, files, out)
        test_crash_resume(runner, files, out)
        test_simple_modes(runner, files, out)
        test_changed_file(runner, files, out, root)
        test_errors_and_names(runner, files, out)
        test_redirect_security(runner, files, out)
        test_mark_of_the_web(runner, files, out)
        test_header_injection(runner, files, out)
    finally:
        for server in servers:
            server.kill()
    failed = [name for name, passed, _ in runner.results if not passed]
    print(f"\n{len(runner.results) - len(failed)}/{len(runner.results)} verificações ok")
    shutil.rmtree(base, ignore_errors=True)
    sys.exit(len(failed) > 0)


if __name__ == "__main__":
    main()
