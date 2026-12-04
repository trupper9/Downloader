#ifndef DOWNLOADER_CORE_SECRETS_H
#define DOWNLOADER_CORE_SECRETS_H

#include <string>

namespace dl {

// Protege um texto com a DPAPI do Windows (só o mesmo usuário, nesta máquina, consegue abrir)
// e devolve em base64 para gravar em arquivo. Texto vazio continua vazio.
std::wstring protectSecret(const std::wstring& plain);
std::wstring unprotectSecret(const std::wstring& protectedBase64);

}  // namespace dl

#endif  // DOWNLOADER_CORE_SECRETS_H
