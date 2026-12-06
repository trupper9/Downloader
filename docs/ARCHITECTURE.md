# Downloader architecture

## Architecture

```
extension/ (MV3, Chrome/Edge)
   │ chrome.runtime.sendNativeMessage (JSON over stdin/stdout)
   ▼
src/NativeHost  (DownloaderHost.exe, console, started by the browser)
   │ named pipe \\.\pipe\Downloader.<user>  (starts the app if it is not running)
   ▼
src/App  (Downloader.exe, C++/WinUI 3, unpackaged, self-contained)
   │
   ▼
src/Core (static lib, pure C++20 + WinHTTP, no WinRT)
   ├─ Http          synchronous WinHTTP wrapper (HTTP/1.1 and HTTP/2, system proxy)
   ├─ Download      dynamic segments, workers, resume, sparse file
   ├─ RateLimiter   global token bucket
   └─ Manager       queue, N at a time, list persistence
src/Cli  (dl.exe) uses the Core directly; it is the engine's test bench
tests/range_server.py  local server with Range, per-connection limit and simulated failures
```

## Engine algorithm
1. **Probe**: `GET` with `Range: bytes=0-0`. On `206`, it takes the size from `Content-Range` and
   knows it can segment. On `200`, the download uses a single connection. It also reads `ETag`,
   `Last-Modified`, `Content-Disposition` and the final URL after the redirects.
2. Creates `file.ext.dlpart` (sparse) and `file.ext.dlstate` (segments + validators).
3. Starts with one segment `[0, size)`. Each worker (up to N) calls `AcquireWork`:
   - first it takes a segment with no owner (from a resume or from a worker that failed);
   - otherwise it splits in half the segment with the **most bytes remaining**, if what is left is
     ≥ 2 × `minSegment`.
4. The worker requests `Range: bytes=pos-end` with `If-Range` and writes with a positioned `WriteFile`.
   On every block it reads the segment's `end` again, because another worker may have "stolen" the
   upper half.
5. Errors: retry with exponential backoff. On `429`/`503` the worker leaves and gives the segment
   back (fewer connections). If `If-Range` fails (`200` instead of `206`), the file changed: a clear
   error.
   Changing the connection limit in the options reaches running downloads too
   (`Download::setConnectionLimit`): a worker above the new limit leaves after the block it is reading
   and its segment goes back to the others; when the limit goes up, the monitor starts the missing
   workers on its next tick.
6. Every ~3 s: `FlushFileBuffers`, then it writes the `.dlstate` (tmp + atomic rename), so the state
   never claims more data than what is actually on disk.
7. When done: renames `.dlpart` to the final name (with a ` (1)` suffix if it already exists) and
   deletes the state.
