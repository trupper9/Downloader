<#
Runs every Downloader test (CI runs this same script before each version).

  pwsh scripts/test.ps1            after building in Release (bin\x64\Release)

  1. Core unit tests (UnitTests.exe): text, URLs, languages, segments, settings, security.
  2. Languages: every translation with the same keys and fields.
  3. Browser extension (Node).
  4. Browser host (DownloaderHost.exe): origin, limits and broken messages.
  5. End-to-end engine (dl.exe against a local server): speed, resume, failures,
     redirects, mark of the web. Videos: HLS and DASH lists, quality choice, DRM and live refused,
     pause and resume; with FFmpeg installed, real clips joined into an MP4.
  6. The real app opens in each language and stays open, with the main window.
  7. Update: with a simulated new version, the window with the release notes opens by itself, Enter
     opens the progress window and the app closes by itself to restart.
  8. Browser offer: closing "New download" twice for the same browser link offers to leave it to
     the browser; "Not now" saves nothing.
  9. Progress bars: during a slow download the bars of the progress window only grow, they never blink.
  10. App memory: opens and cancels the capture and downloads dozens of files, and checks that memory,
     handles, GDI/USER objects and threads do not keep growing.

The Core memory check (Debug + AddressSanitizer) lives in scripts/memory-check.ps1.
#>
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$bin = Join-Path $root 'bin\x64\Release'
$env:PYTHONIOENCODING = 'utf-8'
$failed = @()

function Invoke-Suite([string]$Name, [scriptblock]$Command) {
    Write-Host "`n=== $Name ===" -ForegroundColor Cyan
    & $Command

    if ($LASTEXITCODE -ne 0) {
        $script:failed += $Name
    }
}

Invoke-Suite 'Unit tests' { & (Join-Path $bin 'tests\UnitTests.exe') }
Invoke-Suite 'Languages' { python -I (Join-Path $root 'tests\lang_tests.py') }
Invoke-Suite 'Extension' { node --test (Join-Path $root 'tests\extension_tests.mjs') }
Invoke-Suite 'Browser host' { python -I (Join-Path $root 'tests\host_tests.py') (Join-Path $bin 'DownloaderHost.exe') }
Invoke-Suite 'Engine' { python -I (Join-Path $root 'tests\engine_tests.py') (Join-Path $bin 'dl.exe') }
Invoke-Suite 'Videos' { python -I (Join-Path $root 'tests\media_tests.py') (Join-Path $bin 'dl.exe') }
Invoke-Suite 'App opens' { python -I (Join-Path $root 'tests\app_smoke_test.py') (Join-Path $bin 'Downloader.exe') }
Invoke-Suite 'Update' { python -I (Join-Path $root 'tests\update_window_test.py') (Join-Path $bin 'Downloader.exe') }
Invoke-Suite 'Browser offer' { python -I (Join-Path $root 'tests\browser_offer_test.py') (Join-Path $bin 'Downloader.exe') (Join-Path $bin 'DownloaderHost.exe') }
Invoke-Suite 'Progress bars' { python -I (Join-Path $root 'tests\progress_bar_test.py') (Join-Path $bin 'Downloader.exe') }
Invoke-Suite 'App memory' { python -I (Join-Path $root 'tests\memory_test.py') (Join-Path $bin 'Downloader.exe') }

if ($failed.Count -gt 0) {
    Write-Host "`nFailed: $($failed -join ', ')" -ForegroundColor Red
    exit 1
}

Write-Host "`nAll tests passed." -ForegroundColor Green
