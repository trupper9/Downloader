# Downloader

Gerenciador de downloads pessoal para Windows, em C++20 + WinUI 3.
Arquitetura: [docs/ARQUITETURA.md](docs/ARQUITETURA.md).
Regras de código: [docs/ESTILO.md](docs/ESTILO.md).

## O que já faz
- Divide cada download em segmentos dinâmicos (até 32 conexões). Uma conexão livre corta ao meio
  o maior pedaço que falta.
- Retoma depois de pausar, fechar o app, travar ou a rede cair (`.dlpart` + `.dlstate`).
  Se o arquivo mudou no servidor (ETag/Last-Modified), recomeça do zero em vez de corromper.
- Tolera servidor sem Range (1 conexão), tamanho desconhecido, conexões caindo e servidor
  recusando conexões extras (HTTP 429/503 reduz o número de conexões).
- Fila com N downloads simultâneos e limite global de velocidade.
- Extensão para Chrome/Edge que manda os downloads para o app, com cookies, Referer e User-Agent.

## Compilar
Precisa do Visual Studio 2026 com "Desenvolvimento para desktop com C++". O workload de WinUI
**não** é necessário: o Windows App SDK vem por NuGet e as telas (`src/App/Ui/*.xaml`) são
carregadas em tempo de execução com `XamlReader`.

```powershell
& "C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe" Downloader.sln -restore -p:Configuration=Release -p:Platform=x64 -m
```

Tudo sai em `bin\x64\Release\`:
- `Downloader.exe` é o app.
- `DownloaderHost.exe` é a ponte com o navegador.
- `dl.exe` é a linha de comando.

O app é self-contained e não precisa do Windows App Runtime instalado.

## Extensão do navegador
1. Registre o host para o usuário atual (só HKCU, só Chrome e Edge):
   ```powershell
   .\tools\install-host.ps1
   ```
2. Em `chrome://extensions` ou `edge://extensions`, ligue o **Modo do desenvolvedor**, clique em
   **Carregar sem compactação** e escolha a pasta `extension`.
3. Clique no ícone da extensão e confira se aparece "Conectado ao Downloader".

Para desfazer: `.\tools\install-host.ps1 -Uninstall` e remova a extensão.

Limitação: downloads que o site gera via POST ou `blob:` não podem ser repetidos fora do
navegador. Os `blob:` ficam no navegador. Os POST podem falhar no app.

## Linha de comando e testes
```powershell
.\bin\x64\Release\dl.exe https://exemplo.com/arquivo.zip -c 8 -o C:\Downloads
```

```powershell
python tests\engine_tests.py
```

O segundo comando sobe um servidor local (`tests/range_server.py`) que limita a velocidade por
conexão, derruba conexões e recusa conexões extras. Depois confere hash, pausa/retomada, kill no
meio do download, arquivo alterado no servidor e mais.
