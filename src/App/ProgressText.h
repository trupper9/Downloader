#ifndef DOWNLOADER_APP_PROGRESS_TEXT_H
#define DOWNLOADER_APP_PROGRESS_TEXT_H

#include "Download.h"

#include <string>

namespace Downloader {

// Textos de uma linha da lista, a partir do progresso do motor.
std::wstring statusText(const dl::DownloadProgress& progress);  // "Baixando 42%"
std::wstring detailText(const dl::DownloadProgress& progress);  // "12 MB de 50 MB · 4 MB/s · ..."
double percentDone(const dl::DownloadProgress& progress);
std::wstring speedLimitText(uint64_t bytesPerSecond);

}  // namespace Downloader

#endif  // DOWNLOADER_APP_PROGRESS_TEXT_H
