# Arquitetura do Downloader

## Arquitetura

```
extension/ (MV3, Chrome/Edge)
   │ chrome.runtime.sendNativeMessage (JSON via stdin/stdout)
   ▼
src/NativeHost  (DownloaderHost.exe, console, iniciado pelo navegador)
   │ named pipe \\.\pipe\Downloader.<usuário>  (abre o app se não estiver rodando)
   ▼
src/App  (Downloader.exe, C++/WinUI 3, unpackaged, self-contained)
   │
   ▼
src/Core (lib estática, C++20 puro + WinHTTP, sem WinRT)
   ├─ Http          wrapper síncrono do WinHTTP (HTTP/1.1 e HTTP/2, proxy do sistema)
   ├─ Download      segmentos dinâmicos, workers, resume, arquivo esparso
   ├─ RateLimiter   balde de tokens global
   └─ Manager       fila, N simultâneos, persistência da lista
src/Cli  (dl.exe) usa o Core direto; é o banco de testes do motor
tests/range_server.py  servidor local com Range, limite por conexão e falhas simuladas
```

## Algoritmo do motor
1. **Sonda**: `GET` com `Range: bytes=0-0`. Se vier `206`, pega o tamanho do `Content-Range` e
   sabe que pode segmentar. Se vier `200`, o download é de conexão única. Também lê `ETag`,
   `Last-Modified`, `Content-Disposition` e a URL final depois dos redirecionamentos.
2. Cria `arquivo.ext.dlpart` (esparso) e `arquivo.ext.dlstate` (segmentos + validadores).
3. Começa com um segmento `[0, tamanho)`. Cada worker (até N) chama `AcquireWork`:
   - primeiro pega um segmento sem dono (vindo de um resume ou de um worker que falhou);
   - senão divide ao meio o segmento com **mais bytes restantes**, se o resto for ≥ 2 × `minSegment`.
4. O worker pede `Range: bytes=pos-fim` com `If-Range` e grava com `WriteFile` posicionado.
   A cada bloco relê o `fim` do segmento, porque outro worker pode ter "roubado" a metade de cima.
5. Erros: retry com backoff exponencial. Com `429`/`503` o worker sai e devolve o segmento
   (reduz conexões). Se `If-Range` falhar (`200` no lugar de `206`), o arquivo mudou: erro claro.
6. A cada ~3 s: `FlushFileBuffers` e depois grava o `.dlstate` (tmp + rename atômico), para que o
   estado nunca diga que há mais dados do que os que estão de fato no disco.
7. Ao terminar: renomeia `.dlpart` para o nome final (com sufixo ` (1)` se já existir) e apaga o estado.
