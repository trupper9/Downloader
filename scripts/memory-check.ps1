<#
Core memory check (CI runs this script on every push and before each version).

  pwsh scripts/memory-check.ps1 [-Toolset v145]

  1. Unit tests in Debug: each test runs twice and the second run must not leave heap memory
     or handles behind (CRT debug heap).
  2. Unit tests with AddressSanitizer: use after free, out-of-bounds writes, double free.
  3. End-to-end engine (dl.exe with AddressSanitizer against the local server): HTTP, threads,
     resume, dropped connections and redirects running with every memory access watched.

The builds go to bin\x64\Debug and bin\x64\Asan; they do not touch the Release build.
#>
param(
    [string]$Toolset = 'v145'
)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$asanBin = Join-Path $root 'bin\x64\Asan'
$env:PYTHONIOENCODING = 'utf-8'
$failed = @()

function Find-VisualStudio {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'

    return & $vswhere -latest -requires Microsoft.Component.MSBuild -property installationPath
}

$visualStudio = Find-VisualStudio
$msbuild = Join-Path $visualStudio 'MSBuild\Current\Bin\MSBuild.exe'

# The AddressSanitizer DLL comes with the compiler: the executables need it on PATH.
$compiler = Get-ChildItem (Join-Path $visualStudio 'VC\Tools\MSVC') | Sort-Object Name | Select-Object -Last 1
$env:PATH = "$(Join-Path $compiler.FullName 'bin\Hostx64\x64');$env:PATH"

function Invoke-Build([string]$Project, [string[]]$Extra) {
    $arguments = @((Join-Path $root $Project), '-restore', '-m', '-v:m', '-nologo', '-p:Platform=x64',
        '-p:Configuration=Debug', "-p:PlatformToolset=$Toolset") + $Extra
    & $msbuild @arguments

    if ($LASTEXITCODE -ne 0) {
        throw "failed to build $Project"
    }
}

# Each project builds into its own intermediate folder: Tests and Cli both have a main.obj.
function Invoke-AsanBuild([string]$Project, [string]$Name) {
    Invoke-Build $Project @('-p:EnableASAN=true', "-p:OutDir=$asanBin\", "-p:IntDir=$(Join-Path $root "obj\asan\$Name")\")
}

function Invoke-Suite([string]$Name, [scriptblock]$Command) {
    Write-Host "`n=== $Name ===" -ForegroundColor Cyan
    & $Command

    if ($LASTEXITCODE -ne 0) {
        $script:failed += $Name
    }
}

Invoke-Build 'src\Tests\Tests.vcxproj' @()
Invoke-AsanBuild 'src\Tests\Tests.vcxproj' 'tests'
Invoke-AsanBuild 'src\Cli\Cli.vcxproj' 'cli'

Invoke-Suite 'Unit tests without leaks (Debug)' { & (Join-Path $root 'bin\x64\Debug\tests\UnitTests.exe') }
Invoke-Suite 'Unit tests with AddressSanitizer' { & (Join-Path $asanBin 'UnitTests.exe') }
Invoke-Suite 'Engine with AddressSanitizer' { python -I (Join-Path $root 'tests\engine_tests.py') (Join-Path $asanBin 'dl.exe') }

if ($failed.Count -gt 0) {
    Write-Host "`nFailed: $($failed -join ', ')" -ForegroundColor Red
    exit 1
}

Write-Host "`nMemory ok." -ForegroundColor Green
