#ifndef DOWNLOADER_APP_BROWSER_INTEGRATION_H
#define DOWNLOADER_APP_BROWSER_INTEGRATION_H

namespace Downloader {

// Registers the native messaging host (DownloaderHost.exe next to the app) in Chrome and Edge,
// for the current user only (HKCU). Done by the installer and on every update, since the app
// path changes from version to version.
void registerBrowserHost();
void unregisterBrowserHost();

}  // namespace Downloader

#endif  // DOWNLOADER_APP_BROWSER_INTEGRATION_H
