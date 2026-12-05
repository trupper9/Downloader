<#
Roda todos os testes do Downloader (o CI roda este mesmo script antes de cada versão).

  pwsh scripts/test.ps1            depois de compilar em Release (bin\x64\Release)

  1. Unitários do Core (UnitTests.exe): texto, URLs, idiomas, segmentos, configurações, segurança.
  2. Idiomas: todas as traduções com as mesmas chaves e campos.
  3. Extensão do navegador (Node).
  4. Host do navegador (DownloaderHost.exe): origem, limites e mensagens quebradas.
  5. Motor de ponta a ponta (dl.exe contra um servidor local): velocidade, retomada, falhas,
     redirecionamentos, marca da web.
  6. O app abre de verdade em cada idioma e continua aberto, com a janela principal.
  7. Atualização: com uma versão nova simulada, a janela com as novidades abre sozinha, Enter
     abre a de progresso e o app fecha sozinho para reiniciar.
  8. Memória do app: abre e cancela a captura e baixa dezenas de arquivos, e confere que memória,
     handles, objetos GDI/USER e threads não crescem sem parar.

A verificação de memória do Core (Debug + AddressSanitizer) fica em scripts/memory-check.ps1.
#>
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$bin = Join-Path $root 'bin\x64\Release'
$env:PYTHONIOENCODING = 'utf-8'
$failed = @()

function Invoke-Suite([string]$Name, [scriptblock]$Command) {
    Write-Host "`n=== $Name ===" -ForegroundColor Cyan
    & $Command

    if ($LASTEXITCODE -ne 0) {
        $script:failed += $Name
    }
}

Invoke-Suite 'Unitários' { & (Join-Path $bin 'tests\UnitTests.exe') }
Invoke-Suite 'Idiomas' { python -I (Join-Path $root 'tests\lang_tests.py') }
Invoke-Suite 'Extensão' { node --test (Join-Path $root 'tests\extension_tests.mjs') }
Invoke-Suite 'Host do navegador' { python -I (Join-Path $root 'tests\host_tests.py') (Join-Path $bin 'DownloaderHost.exe') }
Invoke-Suite 'Motor' { python -I (Join-Path $root 'tests\engine_tests.py') (Join-Path $bin 'dl.exe') }
Invoke-Suite 'App abre' { python -I (Join-Path $root 'tests\app_smoke_test.py') (Join-Path $bin 'Downloader.exe') }
Invoke-Suite 'Atualização' { python -I (Join-Path $root 'tests\update_window_test.py') (Join-Path $bin 'Downloader.exe') }
Invoke-Suite 'Memória do app' { python -I (Join-Path $root 'tests\memory_test.py') (Join-Path $bin 'Downloader.exe') }

if ($failed.Count -gt 0) {
    Write-Host "`nFalharam: $($failed -join ', ')" -ForegroundColor Red
    exit 1
}

Write-Host "`nTodos os testes passaram." -ForegroundColor Green
