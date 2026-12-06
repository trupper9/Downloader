# Security

Downloader fetches files from the internet, takes requests from the browser and stores cookies and
passwords. This page lists each attack surface, what the app does about it and the test that checks it.

## Downloaded files

| Risk | Protection | Test |
|---|---|---|
| Name coming from the server (`Content-Disposition`) or from the URL with `..\`, `C:\`, `:stream` | Slashes, `:` and forbidden characters become `_`; reserved names (`CON`, `NUL`...) get a `_`; trailing dots and spaces are dropped | `sanitizeBlocksPathTraversal`, `sanitizeBlocksStreamsAndInvalidChars`, `sanitizeHandlesReservedAndEmptyNames` |
| Name disguised with invisible direction characters (`foto‮gpj.exe` shows up as `fotoexe.jpg`) | Removed from the name | `sanitizeRemovesDirectionTricks` |
| Downloaded executable opened without a warning | The file gets the "mark of the web" (`Zone.Identifier`, Internet zone), as browsers do: Windows and SmartScreen warn when it is opened | `markOfTheWebIsWritten`, engine: "the downloaded file gets the mark of the web" |
| Huge `Content-Length` that wraps around into a small size | Overflowing numbers are rejected | `parseUnsignedRejectsGarbageAndOverflow` |

## Network

| Risk | Protection | Test |
|---|---|---|
| Browser cookies leaking on a redirect to another site | Redirects are followed by the app (not by WinHTTP): if the origin changed (scheme, host or port), `Cookie`, `Authorization` and the site login are left behind. Segment connections follow the same rule | `credentialsStayWithTheirOrigin`, engine: "redirect to another origin drops the cookie" |
| Redirect from HTTPS to HTTP | Refused | `originChangesAcrossHostsSchemesAndPorts` |
| Redirect to `file://`, `ftp://`... | Only `http`/`https` are accepted, at every step | engine: "redirect to file:// is refused" |
| Infinite redirect | Gives up after 10 | engine: "redirect loop gives up" |
| Injected header (`value\r\nX-Other: ...`) coming from the browser | Line breaks and control characters are stripped from every header | `controlCharsCannotInjectHeaders`, engine: "a line break does not create a new header" |
| Password sent in the clear | `Basic` login only over HTTPS; over HTTP only Digest/NTLM/Negotiate | — |
| Old TLS | TLS 1.2 or 1.3; the certificate is always validated by Windows | — |

## Browser → app

| Risk | Protection | Test |
|---|---|---|
| Another extension or program talking to the host | `allowed_origins` in the registry only has our extension, and the host checks again the origin the browser passes | host: "another extension is refused", "no origin is refused" |
| Huge or broken message | 1 MB limit, size checked before reading, invalid JSON refused | host: "a message above 1 MB is refused", "a cut message is refused" |
| Web page pretending to be the extension | The extension has no `externally_connectable`; the background only accepts messages from its own content script and validates the content | extension: "a click notice from outside or invalid is ignored" |
| Another user on the machine creating the channel (named pipe) before the app to receive the requests with cookies | The channel only accepts the current user and SYSTEM (DACL), refuses network connections, the app requires being the first owner of the name and never leaves the name free, and the sender checks that the channel's owner is the same user (without allowing impersonation) | `pipeDeliversMessagesToTheServer`, `secondServerCannotTakeThePipe` |

## Stored data

| Risk | Protection | Test |
|---|---|---|
| Site passwords in plain text | Encrypted with DPAPI (only your Windows user can open them) | `passwordsAreNotStoredInPlainText`, `secretsRoundTripAndAreNotPlainText` |
| Session cookies in the download list in plain text | `Cookie` and `Authorization` are encrypted as well | `cookiesAreEncryptedInDownloadList` |

## The program itself

- **DLLs**: only from the app folder and System32 (`SetDefaultDllDirectories`); a DLL planted in the
  current folder (e.g. Downloads) is not loaded.
- **Build**: Control Flow Guard, shadow stack (CET), 64-bit ASLR, DEP and the extra SDL checks in
  every executable.
- **Updates**: they come only from this repository's Releases over HTTPS; Velopack checks the hash of
  each package. The published build is exactly the one that passed the CI tests.
- **CI**: actions pinned by commit, minimal permissions (only the publishing job writes to the
  repository).

## Memory

Leaks and memory misuse are watched by tests, in CI, before every release:

- **Every unit test runs twice**: the second run may not leave open handles nor, in Debug, heap
  blocks (CRT debug heap). A deliberate leak is caught right away.
- **AddressSanitizer**: the unit tests and the end-to-end engine (`dl.exe` downloading from a local
  server, with dropped connections, resume and redirects) run with every memory access watched: use
  after free, out-of-bounds write, double free.
- **App under stress** (`tests/memory_test.py`): opens and cancels the capture 120 times and
  downloads 60 files, measuring memory, handles, GDI/USER objects and threads. Measured over 200
  downloads: handles and threads stay stable, and memory grows only by the few KB of each download's
  new row in the list.
- **In the code**: no loose `new`/`delete` (RAII, `unique_ptr`/`shared_ptr`, `wil`), threads always
  joined (`join`), windows created once and reused (closing a WinUI window has known leaks), network
  responses that arrive after the window is gone are discarded (`weak_ptr`), messages from the
  browser and from the local channel limited to 1 MB.

Already fixed thanks to these tests: every finished download left its thread handle open until it
left the list.

## Still missing

- **Code signing**: the installer and the executables are not signed, so SmartScreen warns on the
  first install and Windows cannot confirm who published them. Open source projects can get a free
  certificate through the SignPath Foundation, or a paid one through Azure Trusted Signing; Velopack
  signs everything at packaging time once there is one.
- **Extension in the stores**: today it is loaded "unpacked". Published on the Chrome Web Store /
  Edge Add-ons, it goes through the stores' review and updates itself.

## Found a problem?

Open an issue without exploit details and ask for a private contact.
