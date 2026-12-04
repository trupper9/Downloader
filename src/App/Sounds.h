#ifndef DOWNLOADER_APP_SOUNDS_H
#define DOWNLOADER_APP_SOUNDS_H

#include "Settings.h"

#include <string>

namespace Downloader {

enum class SoundEvent { Completed, Failed };

// Toca o som do evento (arquivo .wav escolhido ou o som padrão do Windows), sem bloquear.
void playSound(const dl::Settings& settings, SoundEvent event);
void playSoundFile(const std::wstring& path, SoundEvent event);

}  // namespace Downloader

#endif  // DOWNLOADER_APP_SOUNDS_H
