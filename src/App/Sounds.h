#ifndef DOWNLOADER_APP_SOUNDS_H
#define DOWNLOADER_APP_SOUNDS_H

#include "Settings.h"

#include <string>

namespace Downloader {

enum class SoundEvent { Completed, Failed };

// Plays the event sound (the chosen .wav file or the default Windows sound), without blocking.
void playSound(const dl::Settings& settings, SoundEvent event);
void playSoundFile(const std::wstring& path, SoundEvent event);

}  // namespace Downloader

#endif  // DOWNLOADER_APP_SOUNDS_H
