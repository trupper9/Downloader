#ifndef DOWNLOADER_APP_BROWSER_INTEGRATION_H
#define DOWNLOADER_APP_BROWSER_INTEGRATION_H

namespace Downloader {

// Registra o host de native messaging (DownloaderHost.exe ao lado do app) no Chrome e no Edge,
// só para o usuário atual (HKCU). Feito pelo instalador e a cada atualização, já que o caminho
// do app muda de versão para versão.
void registerBrowserHost();
void unregisterBrowserHost();

}  // namespace Downloader

#endif  // DOWNLOADER_APP_BROWSER_INTEGRATION_H
