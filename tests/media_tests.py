"""End-to-end video tests of the engine (dl.exe -m hls|dash) against a small local folder server.

The pieces are made-up bytes, so the result is checked byte by byte: FFmpeg cannot read them and the
engine keeps the joined track as it came. When FFmpeg is installed, a real clip (video and audio apart)
is also cut into HLS and DASH and the joined file must have both streams.

usage: python tests/media_tests.py [path to dl.exe]
"""

import functools
import hashlib
import http.server
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_DL = os.path.join(HERE, "..", "bin", "x64", "Release", "dl.exe")
PORT = 8771
SLOW_PORT = 8772
EXIT_COMPLETED = 0
EXIT_FAILED = 1
EXIT_PAUSED = 2
PIECE_BYTES = 96 * 1024
PIECES = 8


def piece(seed, index):
    block = hashlib.sha256(f"{seed}-{index}".encode()).digest()
    return block * (PIECE_BYTES // len(block))


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    mode = "wb"
    if isinstance(data, str):
        data = data.encode()
    with open(path, mode) as target:
        target.write(data)


def media_playlist(prefix, count, end=True, key_line=""):
    lines = ["#EXTM3U", "#EXT-X-VERSION:3", "#EXT-X-TARGETDURATION:4", "#EXT-X-MEDIA-SEQUENCE:0"]
    if key_line:
        lines.append(key_line)
    for index in range(count):
        lines += ["#EXTINF:4.0,", f"{prefix}{index}.ts"]
    if end:
        lines.append("#EXT-X-ENDLIST")
    return "\n".join(lines) + "\n"


def build_site(root):
    """Writes every made-up stream and returns the bytes each download must give."""
    expected = {}

    # Plain media playlist: the pieces one after the other.
    pieces = [piece("plain", index) for index in range(PIECES)]
    for index, data in enumerate(pieces):
        write(os.path.join(root, "plain", f"s{index}.ts"), data)
    write(os.path.join(root, "plain", "index.m3u8"), media_playlist("s", PIECES))
    expected["plain"] = b"".join(pieces)

    # Master playlist with two qualities in their own folders.
    master = ["#EXTM3U"]
    for name, height, bandwidth in (("low", 360, 800000), ("high", 1080, 5000000)):
        data = [piece(name, index) for index in range(4)]
        for index, chunk in enumerate(data):
            write(os.path.join(root, "master", name, f"p{index}.ts"), chunk)
        write(os.path.join(root, "master", name, "list.m3u8"), media_playlist("p", 4))
        master += [f"#EXT-X-STREAM-INF:BANDWIDTH={bandwidth},RESOLUTION={height * 16 // 9}x{height}", f"{name}/list.m3u8"]
        expected[f"master-{name}"] = b"".join(data)
    write(os.path.join(root, "master", "index.m3u8"), "\n".join(master) + "\n")

    # Refused: protected (DRM) and live.
    write(os.path.join(root, "drm", "index.m3u8"),
          media_playlist("s", 2, key_line='#EXT-X-KEY:METHOD=SAMPLE-AES,URI="skd://key"'))
    write(os.path.join(root, "live", "index.m3u8"), media_playlist("s", 2, end=False))

    # DASH: one video Representation with SegmentTemplate $Number$.
    init = piece("dash-init", 0)[:2048]
    segments = [piece("dash", index) for index in range(1, 6)]
    write(os.path.join(root, "dash", "v", "init.mp4"), init)
    for index, data in enumerate(segments, start=1):
        write(os.path.join(root, "dash", "v", f"seg-{index}.m4s"), data)
    write(os.path.join(root, "dash", "manifest.mpd"), f"""<?xml version="1.0"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" type="static" mediaPresentationDuration="PT20S" minBufferTime="PT2S">
  <Period>
    <AdaptationSet mimeType="video/mp4" contentType="video">
      <SegmentTemplate initialization="v/init.mp4" media="v/seg-$Number$.m4s" startNumber="1" duration="4" timescale="1" />
      <Representation id="v1" bandwidth="1000000" width="640" height="360" codecs="avc1.4d401e" />
    </AdaptationSet>
  </Period>
</MPD>
""")
    expected["dash"] = init + b"".join(segments)

    write(os.path.join(root, "dash-drm", "manifest.mpd"), """<?xml version="1.0"?>
<MPD xmlns="urn:mpeg:dash:schema:mpd:2011" type="static" mediaPresentationDuration="PT8S">
  <Period>
    <AdaptationSet mimeType="video/mp4">
      <ContentProtection schemeIdUri="urn:uuid:edef8ba9-79d6-4ace-a3c8-27dcd51d21ed" />
      <SegmentTemplate initialization="i.mp4" media="s$Number$.m4s" duration="4" timescale="1" />
      <Representation id="v1" bandwidth="1000000" width="640" height="360" />
    </AdaptationSet>
  </Period>
</MPD>
""")
    return expected


class FolderHandler(http.server.SimpleHTTPRequestHandler):
    """Serves the site folder; with a speed limit, sends each answer slowly."""

    bytes_per_second = 0

    def log_message(self, *args):
        pass

    def copyfile(self, source, outputfile):
        if not self.bytes_per_second:
            shutil.copyfileobj(source, outputfile)
            return
        step = max(self.bytes_per_second // 10, 1024)
        while True:
            block = source.read(step)
            if not block:
                return
            outputfile.write(block)
            time.sleep(0.1)


class Server:
    def __init__(self, root, port, bytes_per_second=0):
        handler = type("Handler", (FolderHandler,), {"bytes_per_second": bytes_per_second})
        self.server = http.server.ThreadingHTTPServer(("127.0.0.1", port),
                                                      functools.partial(handler, directory=root))
        self.server.daemon_threads = True
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()

    def terminate(self):
        self.server.shutdown()
        self.server.server_close()


def start_server(root, port, bytes_per_second=0):
    return Server(root, port, bytes_per_second)


def read(path):
    with open(path, "rb") as source:
        return source.read()


def folder_name(name):
    return "".join(character if character.isalnum() else "-" for character in name)


class Runner:
    def __init__(self, dl, workdir):
        self.dl = dl
        self.workdir = workdir
        self.failures = 0

    def command(self, url, folder, media, *extra):
        return [self.dl, url, "-o", folder, "-m", media, "-q", *extra]

    def run(self, url, folder, media, *extra, timeout=120):
        os.makedirs(folder, exist_ok=True)
        completed = subprocess.run(self.command(url, folder, media, *extra), capture_output=True, text=True,
                                   encoding="utf-8", errors="replace", timeout=timeout)
        return completed.returncode, completed.stdout + completed.stderr

    def check(self, name, passed, detail=""):
        mark = "ok  " if passed else "FAIL"
        print(f"[{mark}] {name}  {detail}".rstrip())
        if not passed:
            self.failures += 1


WORK_SUFFIXES = (".dlmedia", ".dlpart", ".dlstate")


def finished_files(folder):
    return [name for name in os.listdir(folder) if not name.endswith(WORK_SUFFIXES)]


def only_file(folder):
    files = finished_files(folder)
    if len(files) != 1:
        return None
    return os.path.join(folder, files[0])


def check_bytes(runner, name, url, media, expected, *extra):
    folder = os.path.join(runner.workdir, folder_name(name))
    code, output = runner.run(url, folder, media, *extra)
    result = only_file(folder)
    same = result is not None and read(result) == expected
    runner.check(name, code == EXIT_COMPLETED and same, f"code {code} {output.strip()[-120:]}")
    return result


def check_refused(runner, name, url, media):
    folder = os.path.join(runner.workdir, folder_name(name))
    code, output = runner.run(url, folder, media)
    runner.check(name, code == EXIT_FAILED and not finished_files(folder), f"code {code} {output.strip()[-120:]}")


def check_pause(runner, root, expected):
    """Ctrl+C in the middle keeps the finished pieces; running again fetches only the rest."""
    server = start_server(root, SLOW_PORT, 48 * 1024)
    folder = os.path.join(runner.workdir, "pause")
    os.makedirs(folder, exist_ok=True)
    url = f"http://127.0.0.1:{SLOW_PORT}/plain/index.m3u8"
    try:
        process = subprocess.Popen(runner.command(url, folder, "hls", "-c", "2"), stdout=subprocess.PIPE,
                                   stderr=subprocess.STDOUT, creationflags=subprocess.CREATE_NEW_PROCESS_GROUP)
        time.sleep(2.5)
        os.kill(process.pid, signal.CTRL_BREAK_EVENT)
        process.wait(timeout=30)
        work = [name for name in os.listdir(folder) if name.endswith(".dlmedia")]
        runner.check("video: Ctrl+C pauses (code 2) and keeps the pieces", process.returncode == EXIT_PAUSED and
                     len(work) == 1, f"code {process.returncode} {os.listdir(folder)}")
    finally:
        server.terminate()

    server = start_server(root, SLOW_PORT)
    try:
        code, output = runner.run(url, folder, "hls")
    finally:
        server.terminate()
    result = only_file(folder)
    same = result is not None and read(result) == expected
    runner.check("video: resumes and the pieces folder goes away", code == EXIT_COMPLETED and same,
                 f"code {code} {os.listdir(folder)} {output.strip()[-80:]}")


def real_clip(root, ffmpeg):
    """A 6 s clip with video and audio, cut into HLS (TS) and DASH (separate audio and video)."""
    source = os.path.join(root, "clip.mp4")
    subprocess.run([ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-f", "lavfi", "-i",
                    "testsrc=size=320x240:rate=25:duration=6", "-f", "lavfi", "-i", "sine=frequency=440:duration=6",
                    "-c:v", "libx264", "-g", "50", "-pix_fmt", "yuv420p", "-c:a", "aac", "-shortest", source],
                   check=True, timeout=120)
    os.makedirs(os.path.join(root, "real-hls"), exist_ok=True)
    subprocess.run([ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-i", source, "-c", "copy", "-hls_time", "2",
                    "-hls_playlist_type", "vod", os.path.join(root, "real-hls", "index.m3u8")], check=True, timeout=120)
    os.makedirs(os.path.join(root, "real-dash"), exist_ok=True)
    # Run inside the folder: with a Windows path the DASH muxer writes the pieces to the current folder.
    subprocess.run([ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-i", source, "-map", "0:v", "-map", "0:a",
                    "-c", "copy", "-seg_duration", "2", "-use_template", "1", "-use_timeline", "1", "manifest.mpd"],
                   check=True, timeout=120, cwd=os.path.join(root, "real-dash"))


def streams(ffprobe, path):
    completed = subprocess.run([ffprobe, "-v", "error", "-show_entries", "stream=codec_type", "-of", "csv=p=0", path],
                               capture_output=True, text=True, timeout=60)
    return sorted(set(completed.stdout.split()))


def check_real(runner, root):
    ffmpeg = shutil.which("ffmpeg")
    ffprobe = shutil.which("ffprobe")
    if not ffmpeg or not ffprobe:
        print("[skip] real clips: FFmpeg is not installed")
        return
    real_clip(root, ffmpeg)
    for name, url, media in (("real HLS becomes an MP4 with video and audio", "real-hls/index.m3u8", "hls"),
                             ("real DASH joins video and audio in an MP4", "real-dash/manifest.mpd", "dash")):
        folder = os.path.join(runner.workdir, name.split()[1])
        code, output = runner.run(f"http://127.0.0.1:{PORT}/{url}", folder, media)
        result = only_file(folder)
        found = []
        if result:
            found = streams(ffprobe, result)
        runner.check(name, code == EXIT_COMPLETED and result is not None and result.endswith(".mp4") and
                     found == ["audio", "video"], f"code {code} {found} {output.strip()[-120:]}")


def main():
    dl = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else DEFAULT_DL)
    workdir = tempfile.mkdtemp(prefix="dl-media-")
    root = os.path.join(workdir, "site")
    expected = build_site(root)
    runner = Runner(dl, os.path.join(workdir, "out"))
    server = start_server(root, PORT)
    base = f"http://127.0.0.1:{PORT}"
    try:
        check_bytes(runner, "HLS media list: pieces joined in order", f"{base}/plain/index.m3u8", "hls",
                    expected["plain"])
        check_bytes(runner, "HLS master: the best quality by default", f"{base}/master/index.m3u8", "hls",
                    expected["master-high"])
        check_bytes(runner, "HLS master: the chosen quality", f"{base}/master/index.m3u8", "hls",
                    expected["master-low"], "-Q", f"{base}/master/low/list.m3u8")
        check_bytes(runner, "DASH: init and numbered pieces", f"{base}/dash/manifest.mpd", "dash", expected["dash"])
        check_refused(runner, "HLS with DRM is refused", f"{base}/drm/index.m3u8", "hls")
        check_refused(runner, "HLS live is refused", f"{base}/live/index.m3u8", "hls")
        check_refused(runner, "DASH with DRM is refused", f"{base}/dash-drm/manifest.mpd", "dash")
        check_refused(runner, "missing list fails", f"{base}/nothing/index.m3u8", "hls")
        check_real(runner, root)
    finally:
        server.terminate()

    check_pause(runner, root, expected["plain"])
    shutil.rmtree(workdir, ignore_errors=True)

    if runner.failures:
        print(f"\n{runner.failures} media test(s) failed")
        return 1
    print("\nAll media tests passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
