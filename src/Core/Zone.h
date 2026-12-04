#ifndef DOWNLOADER_CORE_ZONE_H
#define DOWNLOADER_CORE_ZONE_H

#include <string>
#include <vector>

namespace dl {

// Texto do Zone.Identifier ("marca da web", zona Internet) de um arquivo baixado de `url`.
// Sem usuário/senha das URLs e sem caracteres de controle.
std::string zoneIdentifierFor(const std::wstring& url, const std::wstring& referrer);

// Grava a marca no arquivo (fluxo NTFS :Zone.Identifier), como os navegadores fazem: ao abrir um
// executável baixado, o Windows e o SmartScreen avisam que ele veio da internet.
// Em disco sem NTFS (FAT, rede) não há onde gravar e retorna false.
bool markFromInternet(const std::wstring& path, const std::wstring& url, const std::wstring& referrer);

// Valor do cabeçalho Referer guardado em "Nome: valor", ou vazio.
std::wstring referrerOf(const std::vector<std::wstring>& headers);

}  // namespace dl

#endif  // DOWNLOADER_CORE_ZONE_H
