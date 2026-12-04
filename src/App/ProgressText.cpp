#include "pch.h"

#include "ProgressText.h"

#include "Text.h"

#include <format>

namespace Downloader {

namespace {

constexpr double PERCENT = 100.0;
constexpr double MIN_SPEED_FOR_ESTIMATE = 1.0;
constexpr std::wstring_view SEPARATOR = L"  ·  ";

std::wstring sizeText(const dl::DownloadProgress& progress)
{
    if (!progress.totalBytes) {
        return dl::formatBytes(progress.receivedBytes);
    }
    return std::format(L"{} de {}", dl::formatBytes(progress.receivedBytes), dl::formatBytes(*progress.totalBytes));
}

std::wstring remainingText(const dl::DownloadProgress& progress)
{
    if (!progress.totalBytes || progress.bytesPerSecond < MIN_SPEED_FOR_ESTIMATE ||
        progress.receivedBytes >= *progress.totalBytes) {
        return {};
    }
    const double seconds = static_cast<double>(*progress.totalBytes - progress.receivedBytes) / progress.bytesPerSecond;
    return std::wstring(SEPARATOR) + L"faltam " + dl::formatDuration(static_cast<uint64_t>(seconds));
}

std::wstring connectionsText(int count)
{
    if (count == 1) {
        return L"1 conexão";
    }
    return std::format(L"{} conexões", count);
}

std::wstring downloadingText(const dl::DownloadProgress& progress)
{
    const std::wstring speed = dl::formatBytes(static_cast<uint64_t>(progress.bytesPerSecond)) + L"/s";
    return sizeText(progress) + std::wstring(SEPARATOR) + speed + std::wstring(SEPARATOR) +
           connectionsText(progress.connections) + remainingText(progress);
}

std::wstring pausedText(const dl::DownloadProgress& progress)
{
    if (progress.receivedBytes > 0 && !progress.resumable) {
        return sizeText(progress) + std::wstring(SEPARATOR) + L"o servidor não permite retomar: vai recomeçar do zero";
    }
    return sizeText(progress);
}

std::wstring completedText(const dl::DownloadProgress& progress)
{
    return dl::formatBytes(progress.totalBytes.value_or(progress.receivedBytes)) + std::wstring(SEPARATOR) +
           progress.filePath;
}

}  // namespace

std::wstring statusText(const dl::DownloadProgress& progress)
{
    const std::wstring label = dl::statusLabel(progress.status);
    if (progress.status != dl::DownloadStatus::Downloading || !progress.totalBytes) {
        return label;
    }
    return std::format(L"{} {:.0f}%", label, percentDone(progress));
}

std::wstring detailText(const dl::DownloadProgress& progress)
{
    switch (progress.status) {
    case dl::DownloadStatus::Queued:
        return L"Aguardando vaga na fila";
    case dl::DownloadStatus::Connecting:
        return L"Conectando ao servidor…";
    case dl::DownloadStatus::Downloading:
        return downloadingText(progress);
    case dl::DownloadStatus::Paused:
        return pausedText(progress);
    case dl::DownloadStatus::Completed:
        return completedText(progress);
    case dl::DownloadStatus::Failed:
        return progress.error;
    }
    return {};
}

double percentDone(const dl::DownloadProgress& progress)
{
    if (!progress.totalBytes || *progress.totalBytes == 0) {
        return 0.0;
    }
    return PERCENT * static_cast<double>(progress.receivedBytes) / static_cast<double>(*progress.totalBytes);
}

std::wstring speedLimitText(uint64_t bytesPerSecond)
{
    if (bytesPerSecond == 0) {
        return L"sem limite de velocidade";
    }
    return L"limite " + dl::formatBytes(bytesPerSecond) + L"/s";
}

}  // namespace Downloader
