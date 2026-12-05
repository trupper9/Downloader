# Segurança

O Downloader baixa arquivos da internet, recebe pedidos do navegador e guarda cookies e senhas.
Esta página lista cada ponto de ataque, o que o app faz contra ele e o teste que confere.

## Arquivos baixados

| Risco | Proteção | Teste |
|---|---|---|
| Nome vindo do servidor (`Content-Disposition`) ou da URL com `..\`, `C:\`, `:stream` | Barras, `:` e caracteres proibidos viram `_`; nomes reservados (`CON`, `NUL`...) ganham `_`; pontos e espaços finais saem | `sanitizeBlocksPathTraversal`, `sanitizeBlocksStreamsAndInvalidChars`, `sanitizeHandlesReservedAndEmptyNames` |
| Nome disfarçado com caracteres invisíveis de direção (`foto‮gpj.exe` aparece como `fotoexe.jpg`) | Removidos do nome | `sanitizeRemovesDirectionTricks` |
| Executável baixado aberto sem aviso | O arquivo recebe a "marca da web" (`Zone.Identifier`, zona Internet), como nos navegadores: o Windows e o SmartScreen avisam ao abrir | `markOfTheWebIsWritten`, motor: "arquivo baixado recebe a marca da web" |
| `Content-Length` gigante que dá a volta e vira tamanho pequeno | Números com estouro são recusados | `parseUnsignedRejectsGarbageAndOverflow` |

## Rede

| Risco | Proteção | Teste |
|---|---|---|
| Cookies do navegador vazando num redirecionamento para outro site | Os redirecionamentos são seguidos pelo app (não pelo WinHTTP): mudou a origem (esquema, host ou porta), `Cookie`, `Authorization` e o login do site ficam para trás. As conexões de segmento seguem a mesma regra | `credentialsStayWithTheirOrigin`, motor: "redirecionamento para outra origem descarta o cookie" |
| Redirecionamento de HTTPS para HTTP | Recusado | `originChangesAcrossHostsSchemesAndPorts` |
| Redirecionamento para `file://`, `ftp://`... | Só `http`/`https` são aceitos, em qualquer etapa | motor: "redirecionamento para file:// é recusado" |
| Redirecionamento infinito | Desiste depois de 10 | motor: "redirecionamento em loop desiste" |
| Cabeçalho injetado (`valor\r\nX-Outro: ...`) vindo do navegador | Quebras de linha e controles são removidos de todo cabeçalho | `controlCharsCannotInjectHeaders`, motor: "quebra de linha não cria cabeçalho novo" |
| Senha enviada legível | Login `Basic` só por HTTPS; por HTTP só Digest/NTLM/Negotiate | — |
| TLS antigo | TLS 1.2 ou 1.3; o certificado é sempre validado pelo Windows | — |

## Navegador → app

| Risco | Proteção | Teste |
|---|---|---|
| Outra extensão ou programa falando com o host | `allowed_origins` no registro só tem a nossa extensão, e o host confere de novo a origem que o navegador passa | host: "outra extensão é recusada", "sem origem é recusado" |
| Mensagem enorme ou quebrada | Limite de 1 MB, tamanho conferido antes de ler, JSON inválido recusado | host: "mensagem acima de 1 MB...", "mensagem cortada..." |
| Página da web fingindo ser a extensão | A extensão não tem `externally_connectable`; o background só aceita mensagens do próprio content script e valida o conteúdo | extensão: "aviso de clique de fora ou inválido é ignorado" |
| Outro usuário da máquina criando o canal (named pipe) antes do app para receber os pedidos com cookies | O canal só aceita o usuário atual e o SYSTEM (DACL), recusa conexões de rede, o app exige ser o primeiro dono do nome e nunca deixa o nome livre, e quem envia confere que o dono do canal é o mesmo usuário (sem permitir impersonation) | `pipeDeliversMessagesToTheServer`, `secondServerCannotTakeThePipe` |

## Dados guardados

| Risco | Proteção | Teste |
|---|---|---|
| Senhas de sites em texto puro | Criptografadas com DPAPI (só o seu usuário do Windows abre) | `passwordsAreNotStoredInPlainText`, `secretsRoundTripAndAreNotPlainText` |
| Cookies de sessão na lista de downloads em texto puro | `Cookie` e `Authorization` também vão criptografados | `cookiesAreEncryptedInDownloadList` |

## O próprio programa

- **DLLs**: só da pasta do app e do System32 (`SetDefaultDllDirectories`); uma DLL plantada na pasta
  atual (ex.: Downloads) não é carregada.
- **Compilação**: Control Flow Guard, pilha de sombra (CET), ASLR de 64 bits, DEP e as verificações
  extras do SDL em todos os executáveis.
- **Atualizações**: vêm só das Releases deste repositório por HTTPS; o Velopack confere o hash de cada
  pacote. O build publicado é exatamente o que passou nos testes do CI.
- **CI**: actions fixadas por commit, permissões mínimas (só o job que publica escreve no repositório).

## Memória

Vazamento e uso errado de memória são vigiados por testes, no CI, antes de cada versão:

- **Cada teste unitário roda duas vezes**: a segunda rodada não pode deixar handles abertos nem, em
  Debug, blocos do heap (heap de depuração do CRT). Um vazamento de propósito é pego na hora.
- **AddressSanitizer**: os testes unitários e o motor de ponta a ponta (`dl.exe` baixando de um
  servidor local, com conexões caindo, retomada e redirecionamentos) rodam com cada acesso à memória
  vigiado: uso depois de liberar, escrita fora do limite, liberar duas vezes.
- **App sob estresse** (`tests/memory_test.py`): abre e cancela a captura 120 vezes e baixa 60
  arquivos, medindo memória, handles, objetos GDI/USER e threads. Medido em 200 downloads: handles e
  threads ficam estáveis, e a memória sobe só os poucos KB da linha nova de cada download na lista.
- **No código**: sem `new`/`delete` soltos (RAII, `unique_ptr`/`shared_ptr`, `wil`), threads sempre
  esperadas (`join`), janelas criadas uma vez e reaproveitadas (fechar janela WinUI tem vazamentos
  conhecidos), respostas de rede que chegam depois de a janela sumir são descartadas (`weak_ptr`),
  mensagens do navegador e do canal local limitadas a 1 MB.

Já corrigido por esses testes: cada download concluído deixava o handle da sua thread aberto até
sair da lista.

## Ainda falta

- **Assinatura de código**: o instalador e os executáveis não são assinados, então o SmartScreen avisa
  na primeira instalação e o Windows não consegue confirmar quem publicou. Projetos open source
  conseguem certificado gratuito pela SignPath Foundation, ou pago pelo Azure Trusted Signing; o
  Velopack assina tudo no empacotamento quando houver um.
- **Extensão nas lojas**: hoje ela é carregada "sem compactação". Publicada na Chrome Web Store / Edge
  Add-ons, passa pela revisão das lojas e se atualiza sozinha.

## Encontrou um problema?

Abra uma issue sem detalhes de exploração e peça um contato privado.
