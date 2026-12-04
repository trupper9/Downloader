# Downloader — regras do projeto

Gerenciador de downloads pessoal em C++20 + WinUI 3 (C++/WinRT). Arquitetura em
[docs/ARQUITETURA.md](docs/ARQUITETURA.md).

## Regra absoluta: nenhum `else`
- Proibido `else`, `else if` e qualquer variação, em todo o código (C++, JS, PowerShell, Python).
- O operador ternário `?:` também conta como `else` e não é usado.
- Use no lugar: retorno antecipado (guard clause), funções pequenas com um caminho só, tabelas de
  consulta (array/mapa) e `switch` quando cada caso retorna.

## Código fácil de ler, reaproveitável e prático
Baseado em https://github.com/kelvins/boas-praticas-cpp:
- Classes e structs em `PascalCase`; funções, métodos e variáveis em `camelCase`;
  membros com prefixo `m_`; constantes em `UPPER_SNAKE_CASE` (`constexpr`, nunca `#define`).
- Sem números mágicos: toda constante tem nome.
- Chaves sempre, mesmo em blocos de uma linha. Indentação de 4 espaços.
- Include guards `#ifndef ARQUIVO_H` em todo header; includes do projeto com aspas, do sistema com `<>`.
- `const` sempre que possível (variáveis, parâmetros por referência, métodos).
- Tipos simples por valor; objetos por `const&`. Muitos parâmetros → agrupar numa struct.
- Sem `new`/`delete` soltos: `std::unique_ptr`, `std::vector` e RAII para handles do Windows.
- Escopo de variável o menor possível; `++i` em laços.
- Nada de código comentado ou morto. Comentários explicam o "porquê", não o "o quê".
- Funções curtas e de responsabilidade única; lógica repetida vira função em `src/Core`.

Exceção inevitável: nomes impostos por APIs externas (WinRT/IDL, handlers XAML, Win32) seguem a
convenção da própria API.

## Estrutura
- `src/Core` — motor (lib estática, sem WinRT): HTTP, segmentos, arquivo, fila.
- `src/Cli` — `dl.exe`, banco de testes do motor.
- `src/App` — interface WinUI 3 (unpackaged, self-contained).
- `src/NativeHost` — ponte da extensão do navegador para o app (native messaging + named pipe).
- `extension` — extensão MV3 para Chrome/Edge.
- `tests` — servidor local com Range e scripts de teste.
