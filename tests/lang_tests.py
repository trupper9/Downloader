"""Confere os idiomas do app e da extensão.

- Cada src/Lang/*.lang tem exatamente as chaves do en-US.lang, com os mesmos campos {}.
- Todo idioma está listado em src/Lang/Languages.rc e diz o próprio language.tag.
- Toda chave usada no C++ (tr/trf e tabelas) e no XAML ([[chave]]) existe no en-US.
- A extensão: mesmas mensagens em todos os _locales e todas as usadas existem.

uso: python tests/lang_tests.py
"""

import json
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
LANG_DIR = os.path.join(ROOT, "src", "Lang")
BASE_LANGUAGE = "en-US"
PLACEHOLDER = re.compile(r"\{[^{}]*\}")
CODE_KEY = re.compile(r"\btrf?\(\s*\"([A-Za-z0-9_.]+)\"")
TABLE_KEY = re.compile(r"\"((?:status|category|step)\.[A-Za-z]+)\"")
XAML_KEY = re.compile(r"\[\[([A-Za-z0-9_.]+)\]\]")
EXTENSION_KEY = re.compile(r"getMessage\(\s*\"([A-Za-z0-9_]+)\"|data-i18n=\"([A-Za-z0-9_]+)\"|__MSG_([A-Za-z0-9_]+)__")

results = []


def check(name, passed, detail=""):
    results.append(passed)
    label = "    ok"
    if not passed:
        label = "FALHOU"
    print(f"[{label}] {name} {detail}".rstrip())


def read_catalog(path):
    catalog = {}
    with open(path, encoding="utf-8-sig") as source:
        for raw in source:
            line = raw.strip()
            if not line or line.startswith("#") or "=" not in line:
                continue
            key, _, value = line.partition("=")
            catalog[key.strip()] = value.strip()
    return catalog


def files_with(extensions, folder):
    for base, _, names in os.walk(os.path.join(ROOT, folder)):
        for name in names:
            if os.path.splitext(name)[1] in extensions:
                yield os.path.join(base, name)


def keys_in(paths, pattern):
    found = {}
    for path in paths:
        with open(path, encoding="utf-8") as source:
            for match in pattern.finditer(source.read()):
                key = next(group for group in match.groups() if group)
                found.setdefault(key, os.path.relpath(path, ROOT))
    return found


def test_app_languages():
    names = sorted(name for name in os.listdir(LANG_DIR) if name.endswith(".lang"))
    catalogs = {name[:-len(".lang")]: read_catalog(os.path.join(LANG_DIR, name)) for name in names}
    base = catalogs[BASE_LANGUAGE]
    with open(os.path.join(LANG_DIR, "Languages.rc"), encoding="utf-8") as source:
        resource_list = source.read()
    check("pelo menos en-US, pt-BR e es", {"en-US", "pt-BR", "es"} <= set(catalogs), str(sorted(catalogs)))
    for tag, catalog in catalogs.items():
        missing = sorted(set(base) - set(catalog))
        extra = sorted(set(catalog) - set(base))
        check(f"{tag}: mesmas chaves do en-US", not missing and not extra, f"faltam {missing} sobram {extra}")
        wrong = [key for key in base if key in catalog and len(PLACEHOLDER.findall(base[key])) != len(PLACEHOLDER.findall(catalog[key]))]
        check(f"{tag}: mesmos campos {{}}", not wrong, str(wrong))
        empty = [key for key, value in catalog.items() if not value]
        check(f"{tag}: nenhum texto vazio", not empty, str(empty))
        check(f"{tag}: language.tag certo", catalog.get("language.tag") == tag, catalog.get("language.tag", ""))
        check(f"{tag}: listado em Languages.rc", f"{tag}.lang" in resource_list)
    return base


def test_keys_used_by_app(base):
    # Os testes de Localization usam chaves inexistentes de propósito.
    tests_dir = os.path.join(ROOT, "src", "Tests")
    cpp = [path for path in files_with({".cpp", ".h"}, "src") if not path.startswith(tests_dir)]
    used = keys_in(cpp, CODE_KEY)
    used.update(keys_in(cpp, TABLE_KEY))
    used.update(keys_in(files_with({".xaml"}, "src"), XAML_KEY))
    missing = {key: where for key, where in used.items() if key not in base}
    check(f"as {len(used)} chaves usadas no código e no XAML existem", not missing, str(missing))
    unused = sorted(set(base) - set(used) - {"language.tag", "language.name", "number.decimal"})
    check("nenhuma chave sobrando no en-US", not unused, str(unused))


def test_extension_languages():
    locales_dir = os.path.join(ROOT, "extension", "_locales")
    locales = {}
    for name in sorted(os.listdir(locales_dir)):
        with open(os.path.join(locales_dir, name, "messages.json"), encoding="utf-8") as source:
            locales[name] = json.load(source)
    with open(os.path.join(ROOT, "extension", "manifest.json"), encoding="utf-8") as source:
        manifest = json.load(source)
    default = manifest.get("default_locale", "")
    check("extensão: default_locale existe", default in locales, default)
    base = locales.get(default, {})
    for name, messages in locales.items():
        check(f"extensão {name}: mesmas mensagens", set(messages) == set(base), str(set(messages) ^ set(base)))
    used = keys_in(files_with({".js", ".html", ".json"}, "extension"), EXTENSION_KEY)
    missing = sorted(key for key in used if key not in base)
    check("extensão: mensagens usadas existem", not missing, str(missing))


def main():
    base = test_app_languages()
    test_keys_used_by_app(base)
    test_extension_languages()
    passed = sum(results)
    print(f"\n{passed}/{len(results)} verificações ok")
    sys.exit(passed != len(results))


if __name__ == "__main__":
    main()
