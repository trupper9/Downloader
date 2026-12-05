"""Servidor HTTP local para testar o motor de download.

Serve os arquivos de --root. O primeiro trecho do caminho escolhe o comportamento:
  /plain/<arquivo>    Range normal (206), ETag, keep-alive
  /norange/<arquivo>  ignora Range e sempre devolve 200 com o arquivo inteiro
  /chunked/<arquivo>  sem Content-Length (Transfer-Encoding: chunked) e sem Range
  /flaky/<arquivo>    derruba a conexão no meio de algumas respostas
  /limited/<arquivo>  responde 503 quando já há --max-conns conexões abertas
  /same-origin/<arq>  302 para /needcookie/ (mesma origem: o Cookie tem que continuar)
  /other-origin/<arq> 302 para localhost/nocookie/ (outra origem: o Cookie tem que sumir)
  /to-file/<arq>      302 para file:// (tem que ser recusado)
  /loop/<arq>         302 para ele mesmo (tem que desistir)
  /needcookie/<arq>   403 sem Cookie;  /nocookie/<arq>  403 com Cookie
  /stats              JSON com contadores (requisições, pico de conexões simultâneas)
--per-conn-kbps limita a velocidade de CADA conexão, imitando CDNs que fazem isso.
"""

import argparse
import hashlib
import json
import os
import random
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

CHUNK = 64 * 1024
# Uma em cada FLAKY_DROP_EVERY respostas do modo flaky cai no meio, começando pela primeira: sorteio
# deixava o teste instável (às vezes nenhuma caía).
FLAKY_DROP_EVERY = 3
SECONDS_PER_TICK = 0.05

# Redirecionamentos para os testes de segurança: modo -> Location (porta, nome do arquivo).
# "localhost" é outra origem que "127.0.0.1", mesmo sendo a mesma máquina.
REDIRECTS = {
    "same-origin": lambda port, name: f"/needcookie/{name}",
    "other-origin": lambda port, name: f"http://localhost:{port}/nocookie/{name}",
    "to-file": lambda port, name: "file:///C:/Windows/win.ini",
    "loop": lambda port, name: f"/loop/{name}",
}

stats_lock = threading.Lock()
stats = {"requests": 0, "ranged": 0, "active": 0, "peak": 0, "rejected": 0, "dropped": 0, "flaky": 0}


def bump(key, amount=1):
    with stats_lock:
        stats[key] += amount
        stats["peak"] = max(stats["peak"], stats["active"])


def etag_of(path):
    info = os.stat(path)
    return '"' + hashlib.sha1(f"{info.st_size}-{info.st_mtime_ns}".encode()).hexdigest()[:16] + '"'


def parse_range(header, size):
    """'bytes=a-b' -> (a, b) inclusivo; None quando não dá para atender."""
    if not header or not header.startswith("bytes=") or "," in header:
        return None
    first, _, last = header[len("bytes="):].partition("-")
    if not first:
        return None
    start = int(first)
    end = size - 1
    if last:
        end = min(int(last), size - 1)
    if start > end:
        return None
    return start, end


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server_version = "RangeTestServer/1.0"

    def log_message(self, *args):
        return

    def do_GET(self):
        if self.path.startswith("/stats"):
            self.answer_stats()
            return
        bump("requests")
        bump("active")
        with stats_lock:
            for header in ("Cookie", "Referer", "User-Agent"):
                stats["last_" + header.lower()] = self.headers.get(header, "")
        try:
            self.route()
        finally:
            bump("active", -1)

    def answer_stats(self):
        if self.path == "/stats/reset":
            with stats_lock:
                for key in list(stats):
                    stats[key] = 0
        self.send_json(stats)

    def route(self):
        mode, _, name = self.path.lstrip("/").partition("/")
        if mode in REDIRECTS:
            self.redirect(REDIRECTS[mode](self.server.server_address[1], name))
            return
        if mode == "nocookie" and self.headers.get("Cookie"):
            self.send_error(403, "cookie vazou para outra origem")
            return
        if mode == "needcookie" and not self.headers.get("Cookie"):
            self.send_error(403, "cookie sumiu na mesma origem")
            return
        path = os.path.join(self.server.root, os.path.basename(name))
        if not os.path.isfile(path):
            self.send_error(404)
            return
        if mode == "limited" and stats["active"] > self.server.max_conns:
            bump("rejected")
            self.send_error(503)
            return
        if mode == "chunked":
            self.send_chunked(path)
            return
        self.send_file(path, mode)

    def redirect(self, location):
        self.send_response(302)
        self.send_header("Location", location)
        self.send_header("Content-Length", "0")
        self.end_headers()

    def send_json(self, payload):
        body = json.dumps(payload).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def send_file(self, path, mode):
        size = os.path.getsize(path)
        tag = etag_of(path)
        wanted = parse_range(self.headers.get("Range"), size)
        if_range = self.headers.get("If-Range")
        if mode == "norange" or (if_range and if_range != tag):
            wanted = None
        start, end = 0, size - 1
        status = 200
        if wanted:
            bump("ranged")
            start, end = wanted
            status = 206
        self.send_response(status)
        if wanted:
            self.send_header("Content-Range", f"bytes {start}-{end}/{size}")
        if mode != "norange":
            self.send_header("Accept-Ranges", "bytes")
        self.send_header("ETag", tag)
        self.send_header("Content-Length", str(end - start + 1))
        self.send_header("Content-Type", "application/octet-stream")
        self.send_header("Content-Disposition", f'attachment; filename="{os.path.basename(path)}"')
        self.end_headers()
        with open(path, "rb") as source:
            source.seek(start)
            self.stream(source, end - start + 1, mode == "flaky")

    def send_chunked(self, path):
        self.send_response(200)
        self.send_header("Transfer-Encoding", "chunked")
        self.send_header("Content-Type", "application/octet-stream")
        self.end_headers()
        with open(path, "rb") as source:
            while True:
                block = source.read(CHUNK)
                if not block:
                    break
                self.throttle(len(block))
                self.wfile.write(f"{len(block):X}\r\n".encode() + block + b"\r\n")
        self.wfile.write(b"0\r\n\r\n")

    def stream(self, source, remaining, flaky):
        drop_at = -1
        if flaky:
            with stats_lock:
                turn = stats["flaky"]
                stats["flaky"] += 1
            if turn % FLAKY_DROP_EVERY == 0:
                drop_at = random.randint(0, remaining // 2)
        sent = 0
        while remaining > 0:
            block = source.read(min(CHUNK, remaining))
            if 0 <= drop_at <= sent:
                bump("dropped")
                self.close_connection = True
                self.connection.shutdown(2)
                return
            self.throttle(len(block))
            try:
                self.wfile.write(block)
            except (ConnectionError, OSError):
                return
            sent += len(block)
            remaining -= len(block)

    def throttle(self, size):
        rate = self.server.per_conn_bytes
        if rate <= 0:
            return
        time.sleep(size / rate)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", required=True)
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--per-conn-kbps", type=int, default=0)
    parser.add_argument("--max-conns", type=int, default=3)
    args = parser.parse_args()

    server = ThreadingHTTPServer(("127.0.0.1", args.port), Handler)
    server.daemon_threads = True
    server.root = args.root
    server.per_conn_bytes = args.per_conn_kbps * 1024
    server.max_conns = args.max_conns
    print(f"servindo {args.root} em http://127.0.0.1:{args.port}", flush=True)
    server.serve_forever()


if __name__ == "__main__":
    main()
