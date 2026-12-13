<div align="center">

# ⬇ Downloader

**A download manager for Windows: fast, lightweight and good-looking.**
C++20 + WinUI 3 · in English, Portuguese and Spanish

[![Latest release](https://img.shields.io/github/v/release/trupper9/Downloader?label=release)](https://github.com/trupper9/Downloader/releases/latest)
[![Tests](https://github.com/trupper9/Downloader/actions/workflows/ci.yml/badge.svg)](https://github.com/trupper9/Downloader/actions/workflows/ci.yml)
![Windows 10/11](https://img.shields.io/badge/Windows-10%20%7C%2011-0078D4)

[**Download the installer**](https://github.com/trupper9/Downloader/releases/latest/download/DownloaderApp-win-Setup.exe)

<br>

<img src="docs/media/principal.webp" alt="Main window with finished, paused and running downloads" width="860">

</div>

---

## 📸 A closer look

<table>
<tr>
<td width="50%" valign="top">

**Caught in the browser, confirmed with Enter**

<img src="docs/media/captura.png" alt="Download capture window">

The link arrives from the extension with cookies and referer. The category picks the folder, and the
size shows up before the download starts.

</td>
<td width="50%" valign="top">

**Every download in its own window**

<img src="docs/media/progresso.webp" alt="Progress window with eight connections downloading">

Speed, time left and where each connection is in the file, in real time.

</td>
</tr>
</table>

---

## ✨ What it does

| | |
|---|---|
| 🚀 **Accelerated downloads** | Splits each file into up to 32 connections. When one finishes, it cuts the largest remaining piece in half, so every connection keeps working until the end. |
| 📊 **Follow every download** | A progress window with speed, time left, where each connection is in the file, a speed limit just for that download and what to do when it finishes (open the file or the folder). |
| ⏯️ **Resumes where it left off** | Paused it, closed the app, the PC froze or the connection dropped: it continues from where it was. If the file changed on the server, it starts over instead of corrupting it. |
| 🌐 **Integrated with the browser** | A Chrome and Edge extension sends downloads to the app, with cookies and referer (it works on sites that require a login). Alt lets the browser download; Alt+Shift forces the app. |
| 🎬 **Videos from pages** | The extension spots the videos a page plays (HLS and DASH streams, plain video files) and puts a button over the player. Pick the quality, and the pieces come down with several connections and are joined into one MP4. YouTube and other sites with their own players go through [yt-dlp](https://github.com/yt-dlp/yt-dlp). DRM-protected videos and live streams are refused. |
| 🗂️ **Organized** | Categories by file type, each with its own folder. A queue with N downloads at the same time. |
| 🎚️ **Under your control** | Speed limit, quota (X MB every N hours), connections per server, HTTP/SOCKS proxy, per-site login, server date on the file. |
| 🪟 **Made for Windows 11** | Lives in the tray with an animated icon, acrylic glass with adjustable transparency, light/dark theme, windows that open in ~25 ms without flickering. |
| 🔄 **Always up to date** | Looks for new versions on its own and updates with one click, downloading only what changed. |
| 🔒 **Secure** | Encrypted cookies and passwords, files marked as "from the internet", protection against malicious redirects and file names. [Details](docs/SECURITY.md). |

## 📦 Installing

1. Download [**DownloaderApp-win-Setup.exe**](https://github.com/trupper9/Downloader/releases/latest/download/DownloaderApp-win-Setup.exe) and run it.
   It installs for your user only: no administrator prompt.
2. The installer is not signed yet, so SmartScreen warns you the first time:
   **More info → Run anyway**.

The app goes to `%LocalAppData%\DownloaderApp`, with shortcuts on the Desktop and in the Start menu.
Uninstalling (Settings → Apps) keeps your list and your options in `%LocalAppData%\Downloader`.

### Browser extension

1. Open `chrome://extensions` or `edge://extensions` and turn on **Developer mode**.
2. Click **Load unpacked** and choose `%LocalAppData%\DownloaderApp\current\extension`.
3. Click the extension icon: it should say **Connected to Downloader**.

> Downloads that a site generates through POST or `blob:` cannot be repeated outside the browser, so they stay in it.

### Videos

Videos that come as one file need nothing else. For the rest, install two free tools (the app finds them on its own;
**Options → Downloads → Videos** shows where they are):

```powershell
winget install Gyan.FFmpeg
```

```powershell
winget install yt-dlp.yt-dlp
```

- **FFmpeg** joins the video and the audio that DASH streams and most sites send apart. Without it, only streams with
  both in one track are kept (as `.ts` or `.mp4`).
- **yt-dlp** reads YouTube and other sites whose player does not expose the video address.

Videos protected by DRM (Netflix, Prime Video, Disney+ and the like) are not downloaded, and neither are live streams.

> Cancelled the same download twice? The app offers to leave that link to the browser for good. The links it keeps are
> listed in **Options → File types**; delete one there to capture it again.

## 🌍 Languages

Downloader opens in the Windows language (English, Portuguese or Spanish; anything else falls back to
English). To change it: **Options → General → Language**.

**Want to translate it into your language?** Copy [`src/Lang/en-US.lang`](src/Lang/en-US.lang), translate
the strings (keeping the `{}`), add a line to [`src/Lang/Languages.rc`](src/Lang/Languages.rc) and open
a pull request. For the extension, create `extension/_locales/<language>/messages.json`. The tests
check that no string was left out.

## 🛠️ For developers

### Building

You need Visual Studio 2026 with **Desktop development with C++**. The WinUI workload is **not**
required: the Windows App SDK comes from NuGet and the screens (`src/App/Ui/*.xaml`) are loaded at
run time.

```powershell
& "C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe" Downloader.sln -restore -p:Configuration=Release -p:Platform=x64 -m
```

Everything lands in `bin\x64\Release\`:

| File | What it is |
|---|---|
| `Downloader.exe` | the app |
| `DownloaderHost.exe` | bridge to the browser extension |
| `dl.exe` | command line: `dl <url> -c 8 -o C:\Downloads` |

To use the extension with a development build, register the host (for your user only):

```powershell
.\bin\x64\Release\Downloader.exe --register-browser
```

To undo it: `--unregister-browser`.

### Testing

```powershell
pwsh scripts/test.ps1
```

| Suite | What it covers |
|---|---|
| Unit (`src/Tests`) | file names, URLs and redirects, languages, segments, resume state, speed limit, settings, encryption, mark of the web, inter-process channel |
| Languages | every translation has the same strings and placeholders, and no string in use is missing |
| Extension | the capture decision, keys, ignored sites and browser links, cookies, handing back to the browser |
| Browser host | allowed origin, message size and format |
| End-to-end engine | speed with several connections, pause/resume, kill in the middle, server without Range, dropped connections, 503, changed file, redirects and cookies |
| Videos | HLS and DASH lists joined in order, quality choice, DRM and live refused, pause/resume of the pieces; with FFmpeg, real clips joined into an MP4 with video and audio |
| App starts | the real app opens in each language and stays open |
| Browser offer | the same browser download cancelled twice offers the browser; "Not now" saves nothing |
| App memory | captures and downloads in a row without memory, handles, GDI/USER objects or threads growing |
| Core memory (`scripts/memory-check.ps1`) | unit tests without leaks in Debug, unit tests and engine under AddressSanitizer |

GitHub Actions runs all of it on every push and before every release.

### Publishing a release

Releases are automatic: the notes of a new version are what ask for it.

1. In the pull request with the change, write the release notes in `docs/releases/<version>.md` (they
   show up in the update window). Changes that are not for the users (tests, CI, docs) need no notes.
2. When it reaches `main`, Actions sees a version with notes and no tag, builds it, runs **every
   test** and, only if they pass, generates the installer and the update packages with
   [Velopack](https://velopack.io), publishes the release and creates the `v<version>` tag on that commit.

Pushing a `v<version>` tag by hand still releases that version the same way.

Locally: `pwsh scripts/pack.ps1 -Version 0.3.0` (output in `artifacts\releases`). To test the update
without GitHub, open the installed app with `DOWNLOADER_UPDATE_SOURCE` pointing to that folder.

### Layout

```
src/Core        download engine (WinHTTP), queue, settings, languages — no UI
src/App         WinUI 3 interface
src/NativeHost  bridge to the extension (native messaging + named pipe)
src/Cli         dl.exe
src/Lang        translations
src/Tests       unit tests
extension       Chrome/Edge extension
tests           end-to-end tests
```

More details in [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) and [docs/SECURITY.md](docs/SECURITY.md).
