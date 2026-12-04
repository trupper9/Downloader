#ifndef DOWNLOADER_CORE_TEXT_H
#define DOWNLOADER_CORE_TEXT_H

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace dl {

std::string toUtf8(std::wstring_view text);
std::wstring fromUtf8(std::string_view text);

std::wstring trim(std::wstring_view text);
std::wstring toLower(std::wstring_view text);
bool startsWith(std::wstring_view text, std::wstring_view prefix);
std::optional<uint64_t> parseUnsigned(std::wstring_view text);

// Decodifica %XX como bytes UTF-8.
std::wstring percentDecode(std::wstring_view text);

// Troca caracteres proibidos no Windows por '_' e aplica um nome padrão quando vazio.
std::wstring sanitizeFileName(std::wstring_view name);

// Último segmento do caminho da URL, sem query nem fragmento.
std::wstring fileNameFromUrl(std::wstring_view url);

// Lê filename*= (RFC 5987) ou filename= do Content-Disposition.
std::wstring fileNameFromContentDisposition(std::wstring_view header);

// Tira quebras de linha e outros caracteres de controle: um valor vindo de fora não consegue
// inventar cabeçalhos HTTP novos ("valor\r\nX-Outro: ...").
std::wstring withoutControlChars(std::wstring_view text);

// Texto pronto para ir entre aspas num JSON (UTF-8): escapa aspas, barra invertida e controles.
std::string jsonEscaped(std::wstring_view text);

// URL absoluta a partir de um Location relativo ("/x", "//host/x", "x", "?q") e da URL atual.
std::wstring resolveUrl(std::wstring_view base, std::wstring_view reference);

// "https://exemplo.com:443": esquema, host e porta, sem usuário/senha, caminho nem query.
// Cookies e senhas só seguem um redirecionamento quando a origem não muda.
std::wstring urlOrigin(std::wstring_view url);

// "1,5 MB", "820 KB"...
std::wstring formatBytes(uint64_t bytes);

// "45 s", "3 min 20 s", "2 h 05 min"
std::wstring formatDuration(uint64_t seconds);

}  // namespace dl

#endif  // DOWNLOADER_CORE_TEXT_H
