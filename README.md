<div align="center">

# ⬇ Downloader

**Gerenciador de downloads para Windows: rápido, leve e bonito.**
C++20 + WinUI 3 · em português, inglês e espanhol

[![Última versão](https://img.shields.io/github/v/release/trupper9/Downloader?label=vers%C3%A3o)](https://github.com/trupper9/Downloader/releases/latest)
[![Testes](https://github.com/trupper9/Downloader/actions/workflows/ci.yml/badge.svg)](https://github.com/trupper9/Downloader/actions/workflows/ci.yml)
![Windows 10/11](https://img.shields.io/badge/Windows-10%20%7C%2011-0078D4)

[**Baixar o instalador**](https://github.com/trupper9/Downloader/releases/latest/download/DownloaderApp-win-Setup.exe)

<br>

<img src="docs/media/principal.webp" alt="Janela principal com downloads concluídos, pausados e em andamento" width="860">

</div>

---

## 📸 Por dentro

<table>
<tr>
<td width="50%" valign="top">

**Capturou no navegador, confirma com Enter**

<img src="docs/media/captura.png" alt="Janela de captura de download">

O link chega da extensão com cookies e referer. A categoria escolhe a pasta, e o tamanho aparece
antes de começar.

</td>
<td width="50%" valign="top">

**Cada download na sua janela**

<img src="docs/media/progresso.webp" alt="Janela de progresso com oito conexões baixando">

Velocidade, tempo restante e onde cada uma das conexões está no arquivo, em tempo real.

</td>
</tr>
</table>

---

## ✨ O que ele faz

| | |
|---|---|
| 🚀 **Downloads acelerados** | Divide cada arquivo em até 32 conexões. Quando uma termina, ela corta ao meio o maior pedaço que falta, então todas trabalham até o fim. |
| 📊 **Acompanhe cada download** | Janela de progresso com velocidade, tempo restante, onde cada conexão está no arquivo, limite de velocidade só daquele download e o que fazer ao concluir (abrir o arquivo ou a pasta). |
| ⏯️ **Retoma de onde parou** | Pausou, fechou o app, o PC travou ou a internet caiu: continua do ponto em que estava. Se o arquivo mudou no servidor, recomeça do zero em vez de corromper. |
| 🌐 **Integrado ao navegador** | Extensão para Chrome e Edge manda os downloads para o app, com cookies e referer (funciona em sites com login). Alt deixa o navegador baixar; Alt+Shift força o app. |
| 🗂️ **Organizado** | Categorias por tipo de arquivo, cada uma com sua pasta. Fila com N downloads ao mesmo tempo. |
| 🎚️ **No seu controle** | Limite de velocidade, cota (X MB a cada N horas), conexões por servidor, proxy HTTP/SOCKS, login por site, data do servidor no arquivo. |
| 🪟 **Feito para o Windows 11** | Fica na bandeja com ícone animado, vidro acrílico com transparência ajustável, tema claro/escuro, janelas que abrem em ~25 ms sem piscar. |
| 🔄 **Sempre atualizado** | Procura versões novas sozinho e atualiza com um clique, baixando só o que mudou. |
| 🔒 **Seguro** | Cookies e senhas criptografados, arquivos marcados como "vindos da internet", proteção contra redirecionamentos e nomes maliciosos. [Detalhes](docs/SEGURANCA.md). |

## 📦 Instalar

1. Baixe o [**DownloaderApp-win-Setup.exe**](https://github.com/trupper9/Downloader/releases/latest/download/DownloaderApp-win-Setup.exe) e execute.
   A instalação é só para o seu usuário: não pede administrador.
2. O instalador ainda não é assinado, então o SmartScreen avisa na primeira vez:
   **Mais informações → Executar assim mesmo**.

O app vai para `%LocalAppData%\DownloaderApp`, com atalhos na Área de Trabalho e no Menu Iniciar.
Desinstalar (Configurações → Aplicativos) mantém sua lista e suas opções em `%LocalAppData%\Downloader`.

### Extensão do navegador

1. Abra `chrome://extensions` ou `edge://extensions` e ligue o **Modo do desenvolvedor**.
2. Clique em **Carregar sem compactação** e escolha `%LocalAppData%\DownloaderApp\current\extension`.
3. Clique no ícone da extensão: deve aparecer **Conectado ao Downloader**.

> Downloads que o site gera por POST ou `blob:` não podem ser repetidos fora do navegador e ficam nele.

## 🌍 Idiomas

O Downloader abre no idioma do Windows (português, inglês ou espanhol; qualquer outro usa inglês).
Para trocar: **Opções → Geral → Idioma**.

**Quer traduzir para o seu idioma?** Copie [`src/Lang/en-US.lang`](src/Lang/en-US.lang), traduza os
textos (mantendo os `{}`), acrescente uma linha em [`src/Lang/Languages.rc`](src/Lang/Languages.rc) e
abra um pull request. Para a extensão, crie `extension/_locales/<idioma>/messages.json`. Os testes
conferem se nenhuma frase ficou de fora.

## 🛠️ Para desenvolvedores

### Compilar

Precisa do Visual Studio 2026 com **Desenvolvimento para desktop com C++**. O workload de WinUI
**não** é necessário: o Windows App SDK vem por NuGet e as telas (`src/App/Ui/*.xaml`) são carregadas
em tempo de execução.

```powershell
& "C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe" Downloader.sln -restore -p:Configuration=Release -p:Platform=x64 -m
```

Sai tudo em `bin\x64\Release\`:

| Arquivo | O que é |
|---|---|
| `Downloader.exe` | o app |
| `DownloaderHost.exe` | ponte com a extensão do navegador |
| `dl.exe` | linha de comando: `dl <url> -c 8 -o C:\Downloads` |

Para usar a extensão com o build de desenvolvimento, registre o host (só no seu usuário):

```powershell
.\bin\x64\Release\Downloader.exe --register-browser
```

Para desfazer: `--unregister-browser`.

### Testar

```powershell
pwsh scripts/test.ps1
```

| Suíte | O que cobre |
|---|---|
| Unitários (`src/Tests`) | nomes de arquivo, URLs e redirecionamentos, idiomas, segmentos, estado de retomada, limite de velocidade, configurações, criptografia, marca da web, canal entre processos |
| Idiomas | todas as traduções com as mesmas frases e campos, nenhuma frase usada faltando |
| Extensão | decisão de capturar, teclas, sites ignorados, cookies, volta ao navegador |
| Host do navegador | origem permitida, tamanho e formato das mensagens |
| Motor de ponta a ponta | velocidade com várias conexões, pausa/retomada, kill no meio, servidor sem Range, conexões caindo, 503, arquivo alterado, redirecionamentos e cookies |
| App abre | o app de verdade abre em cada idioma e continua aberto |
| Memória do app | captura e downloads em série sem memória, handles, GDI/USER ou threads crescendo |
| Memória do Core (`scripts/memory-check.ps1`) | unitários sem vazamentos em Debug, unitários e motor com AddressSanitizer |

O GitHub Actions roda tudo em cada push e antes de cada versão.

### Publicar uma versão

1. Escreva as novidades em `docs/releases/<versão>.md` (aparecem no aviso de atualização).
2. `git tag v0.3.0` e `git push origin v0.3.0`.
3. O Actions compila, roda **todos os testes** e, só se passarem, gera o instalador e os pacotes de
   atualização com o [Velopack](https://velopack.io) e publica a release.

Localmente: `pwsh scripts/pack.ps1 -Version 0.3.0` (saída em `artifacts\releases`). Para testar a
atualização sem o GitHub, abra o app instalado com `DOWNLOADER_UPDATE_SOURCE` apontando para essa pasta.

### Estrutura

```
src/Core        motor de download (WinHTTP), fila, configurações, idiomas — sem interface
src/App         interface WinUI 3
src/NativeHost  ponte com a extensão (native messaging + named pipe)
src/Cli         dl.exe
src/Lang        traduções
src/Tests       testes unitários
extension       extensão para Chrome/Edge
tests           testes de ponta a ponta
```

Mais detalhes em [docs/ARQUITETURA.md](docs/ARQUITETURA.md) e [docs/SEGURANCA.md](docs/SEGURANCA.md).
