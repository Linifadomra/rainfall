#!/usr/bin/env python3
"""
Generate the namespaced C++ forwarding header (foo.hpp) from a C header (foo.h)

TODO:
* Pull over documentation from the C header
"""

import argparse, hashlib, re, sys
from pathlib import Path
import clang.cindex as ci

K = ci.CursorKind
FUNC = re.compile(r"^rf_([a-z0-9]+)_([a-z0-9_]+)$")
TYPE = re.compile(r"^Rf([A-Z][a-z0-9]*)(\w+)$")
CXX_KEYWORDS = {"new", "delete", "class", "this", "template", "namespace", "private", "public",
                "virtual", "operator", "typename", "friend", "try", "catch", "throw", "using"}


def camel(s):
    return re.sub(r"_([a-z0-9])", lambda m: m[1].upper(), s)


def cxx_type(t): # C-mode spellings that aren't valid C++
    if t.kind in (ci.TypeKind.INCOMPLETEARRAY, ci.TypeKind.CONSTANTARRAY): # `T x[]` decays to `T *`
        return cxx_type(t.get_array_element_type()) + " *"
    return re.sub(r"\b_Bool\b", "bool", t.spelling)


def notes(cur):                       # {"skip": "", "name": "resetState"}
    return dict(c.spelling[3:].partition("=")[::2] for c in cur.get_children()
                if c.kind == K.ANNOTATE_ATTR and c.spelling.startswith("rf:"))


def forward(c, name):
    params, names = [], []

    for i, a in enumerate(c.get_arguments()):
        n, t = a.spelling or f"arg{i}", cxx_type(a.type)
        params.append(t.replace("(*)", f"(*{n})") if "(*)" in t else f"{t} {n}")
        names.append(n)
    pre = ""

    if c.type.is_function_variadic(): # forward "..." through a template pack
        pre, params, names = "template <class... A>\n", params + ["A&&... va"], names + ["std::forward<A>(va)..."]

    return (f"{pre}inline {cxx_type(c.result_type)} {name}({', '.join(params)}) noexcept {{\n"
            f"    return ::{c.spelling}({', '.join(names)});\n}}")


def generate(path, clang_args):
    tu = ci.Index.create().parse(str(path), args=["-x", "c", "-DRF_CODEGEN", *clang_args])
    errors = [str(d) for d in tu.diagnostics if d.severity >= ci.Diagnostic.Error]
    if errors:
        sys.exit("\n".join(errors))

    ns = {} # module -> {cxx_name: code}, declaration order

    def add(mod, base, code):
        if base in ns.setdefault(mod, {}):
            sys.exit(f"{path}: duplicate C++ name {mod}::{base}")
        ns[mod][base] = code

    for c in tu.cursor.get_children():
        if not (c.location.file and c.location.file.name == str(path)) or "skip" in notes(c):
            continue

        if c.kind == K.TYPEDEF_DECL and c.spelling.startswith("Rf"):
            m = TYPE.match(c.spelling) or sys.exit(f"{path}: type {c.spelling} breaks naming convention")
            add(m[1].lower(), m[2], f"using {m[2]} = ::{c.spelling};")

        elif c.kind == K.FUNCTION_DECL and not c.is_definition():
            m = FUNC.match(c.spelling) or sys.exit(f"{path}: {c.spelling} breaks naming convention")
            base = notes(c).get("name") or camel(m[2])

            if base in CXX_KEYWORDS:
                sys.exit(f"{path}: {c.spelling} maps to C++ keyword '{base}', add RF_CXX_NAME(...)")

            add(m[1], base, forward(c, base))

    body = "\n".join(f"namespace rainfall::{mod} {{\n" + "\n".join(items.values()) + f"\n}} // namespace rainfall::{mod}\n"
                     for mod, items in sorted(ns.items()))
    digest = hashlib.sha256(path.read_bytes()).hexdigest()[:12]

    return (f"// GENERATED from {path.name} (sha256:{digest}) by gen_cxx.py. DO NOT EDIT.\n"
            f'#pragma once\n\n#include "{path.name}"\n#include <utility>\n\n{body}')


if __name__ == "__main__":
    argv = sys.argv[1:]
    cut = argv.index("--") if "--" in argv else len(argv)
    ap = argparse.ArgumentParser()
    ap.add_argument("header", type=Path)
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args(argv[:cut])

    if not a.header.exists():
        raise RuntimeError("Supplied header does not exist.")

    out, text = a.header.with_suffix(".hpp"), generate(a.header, argv[cut + 1:])

    if a.check:
        sys.exit(0 if out.exists() and out.read_text() == text else f"{out} is stale, run gen_cxx.py {a.header}")

    out.write_text(text)
