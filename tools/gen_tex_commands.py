#!/usr/bin/env python3
"""Generate resources/tex_commands.txt: the commands and environments that formulas may have, as
MicroTeX (which draws them) knows them. For the check of notes made without it (core/note_markdown.h).

Usage: python3 tools/gen_tex_commands.py .deps/microtex-src resources/tex_commands.txt
"""
import re
import sys

src, out = sys.argv[1] + "/src/", sys.argv[2]


def read(path):
    with open(src + path, encoding="utf-8") as f:
        return f.read()


macros, formulas, symbols = read("core/macro_def.cpp"), read("core/formula_def.cpp"), read("res/builtin/tex_symbols.res.cpp")
commands = set(re.findall(r'\bmac\([^)]*?"([^"]+)"\)', macros))
commands |= set(re.findall(r'\bcmd\(\s*\d+\s*,\s*L"([^"]+)"', macros))
commands |= set(re.findall(r'\{\s*L"([^"]+)",\s*L"', formulas))
commands |= set(re.findall(r"\b(?:sym|del)\(\s*\w+\s*,\s*(\w+)\s*\)", symbols))
commands |= {"begin", "end", "right"}  # read by the parser itself
commands -= {"name", "debug", "undebug"}  # (the argument of a macro there; boxes drawn round everything)
environments = set(re.findall(r'\benv\(\s*\d+\s*,\s*L"([^"]+)"', macros))
word = re.compile(r"^[A-Za-z]+$")
with open(out, "w", encoding="utf-8", newline="\n") as f:
    f.write(" ".join(sorted(c for c in commands if word.match(c))) + "\n")
    f.write(" ".join(sorted(environments)) + "\n")
print(len(commands), "commands,", len(environments), "environments")
