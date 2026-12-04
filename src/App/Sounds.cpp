#include "pch.h"

#include "Sounds.h"

#include <mmsystem.h>

#pragma comment(lib, "winmm.lib")

namespace Downloader {

namespace {

// Sons do esquema do Windows usados quando nenhum arquivo foi escolhido.
const wchar_t* systemAlias(SoundEvent event)
{
    if (event == SoundEvent::Failed) {
        return L"SystemHand";
    }

    return L"SystemAsterisk";
}

}  // namespace

void playSound(const dl::Settings& settings, SoundEvent event)
{
    if (!settings.playSounds) {
        return;
    }

    std::wstring file = settings.completedSound;

    if (event == SoundEvent::Failed) {
        file = settings.failedSound;
    }

    playSoundFile(file, event);
}

void playSoundFile(const std::wstring& path, SoundEvent event)
{
    if (!path.empty() && PlaySoundW(path.c_str(), nullptr, SND_FILENAME | SND_ASYNC | SND_NODEFAULT)) {
        return;
    }

    PlaySoundW(systemAlias(event), nullptr, SND_ALIAS | SND_ASYNC);
}

}  // namespace Downloader
