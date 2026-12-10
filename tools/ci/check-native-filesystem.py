"""Keep native link checks and recursive deletion behind the Windows-safe API."""

import re
import subprocess
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
IMPLEMENTATION = "include/platform/native_fs_link.hpp"
SOURCE_EXTENSIONS = {".c", ".cc", ".cpp", ".cxx", ".h", ".hpp", ".hh", ".hxx", ".inc"}
TOKENS = re.compile(
    r'R"(?P<delimiter>[^\s()\\]{0,16})\(.*?\)(?P=delimiter)"'
    r'|//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"'
    r"|(?<![\w'])'(?:\\.|[^'\\\n])*'"
    r"|(?P<forbidden>\b(?:is_symlink|remove_all)\b)",
    re.DOTALL,
)


def violations(source):
    for token in TOKENS.finditer(source):
        if token["forbidden"]:
            yield source.count("\n", 0, token.start()) + 1, token["forbidden"]


def main():
    paths = subprocess.check_output(
        ["git", "ls-files", "-z", "--", "ap", "game", "include", "platform", "main.c"],
        cwd=ROOT, text=True, encoding="utf-8",
    )
    failed = False
    for path in filter(None, paths.split("\0")):
        source = ROOT / path
        if (path == IMPLEMENTATION or Path(path).suffix not in SOURCE_EXTENSIONS
                or path.startswith("include/psn00bsdk/") or not source.is_file()):
            continue
        for line, name in violations(source.read_text(encoding="utf-8", errors="replace")):
            replacement = {"is_symlink": "NativeFs_IsLink", "remove_all": "NativeFs_RemoveAll"}[name]
            print(f"{path}:{line}: use {replacement} instead of {name} (Windows junctions)")
            failed = True
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
