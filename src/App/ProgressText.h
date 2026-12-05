#ifndef DOWNLOADER_APP_PROGRESS_TEXT_H
#define DOWNLOADER_APP_PROGRESS_TEXT_H

#include "Download.h"

#include <string>

namespace Downloader {

// Texts of a list row, from the engine progress.
std::wstring statusText(const dl::DownloadProgress& progress);  // "Downloading 42%"
std::wstring detailText(const dl::DownloadProgress& progress);  // "12 MB of 50 MB · 4 MB/s · ..."
double percentDone(const dl::DownloadProgress& progress);
std::wstring speedLimitText(uint64_t bytesPerSecond);

}  // namespace Downloader

#endif  // DOWNLOADER_APP_PROGRESS_TEXT_H
