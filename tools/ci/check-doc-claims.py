#!/usr/bin/env python3
"""Fail when prose names something the tree does not have.

Docs rot by naming files, switches and symbols that were renamed or removed.
site/build.py already checks Markdown-to-Markdown links; this covers the rest:

  1. A `*.md` path (with optional #anchor) named in code, scripts or CI exists,
     and the anchor is a heading in it.
  2. A repository path in backticks in a tracked Markdown file exists.
  3. Every CTR_DEV_* switch a doc names is read somewhere in the program.
  4. Every CHEAT_* bit a doc names is defined in include/namespace_Main.h.
  5. The Screen Filter and Colour Filter tables in docs/SCREEN-FILTERS.md list
     the menu names and config values game/230/MM_ConfigMenu.c uses.
  6. Every docs/*.md is a site page (site/build.py PAGES) or linked from
     somewhere, so no doc sits unread.
  7. Every Start Here step id pinned in tools/fixtures/start-step-ids.txt is
     still in site/start.html (saved checklist progress is keyed by it).
  8. With --commits RANGE: no commit message carries contributor tooling
     attribution (Co-Authored-By an assistant, "Generated with ...").

Run from anywhere: python3 tools/ci/check-doc-claims.py [--commits BASE..HEAD]
"""
import argparse
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SKIP = ("externals/", "vendor/", "include/psn00bsdk/", "ap/vendor/", "metadata/")
TOP = ("ap/", "apworld/", "docs/", "game/", "include/", "platform/", "site/", "tools/", ".github/")
# Paths prose may name that live outside this tree: upstream's, a ROM's, an
# external checkout's, or a build output.
NOT_OURS = {
    "docs/features/CONTROLS.md",  # CTR Native Expanded's page CONTROLS.md is adapted from
    "game/assets.bin",            # inside a Diddy Kong Racing DS ROM
    "include/aplogo.h",           # MMRecompRando's path for the mesh tools/aplogo vendors
    "tools/editor-shots/shot.py", # in the external editor checkout flag-crates.py drives
}
TEXT = {".c", ".h", ".cpp", ".hpp", ".py", ".ps1", ".sh", ".yml", ".yaml", ".txt", ".cmake", ".bat", ".json"}


def tracked(*patterns):
    out = subprocess.check_output(["git", "ls-files", "-z", "--", *patterns], cwd=ROOT, text=True, encoding="utf-8")
    return [p for p in out.split("\0") if p and not p.startswith(SKIP) and (ROOT / p).is_file()]


def read(path):
    return (ROOT / path).read_text(encoding="utf-8-sig", errors="replace")


def slug(heading):
    # GitHub's anchor rule: lower case, drop punctuation but - and _, spaces to -.
    h = re.sub(r"[`*_]{1,2}(.+?)[`*_]{1,2}", r"\1", heading.strip().lower())
    return re.sub(r"[^\w\- ]", "", h).replace(" ", "-")


def anchors(path, cache={}):
    if path not in cache:
        fence, out = False, set()
        for line in read(path).splitlines():
            if line.lstrip().startswith("```"):
                fence = not fence
            elif not fence and (m := re.match(r"#{1,6}\s+(.*?)\s*#*$", line)):
                out.add(slug(m.group(1)))
        cache[path] = out
    return cache[path]


def check_code_doc_refs(errors):
    ref = re.compile(r"(?<![\w./-])((?:" + "|".join(map(re.escape, TOP)) + r")[\w./-]*?\.md)(?:#([\w-]+))?")
    for path in tracked():
        if Path(path).suffix not in TEXT and Path(path).name != "CMakeLists.txt":
            continue
        for n, line in enumerate(read(path).splitlines(), 1):
            for m in ref.finditer(line):
                target, frag = m.group(1), m.group(2)
                if target in NOT_OURS:
                    continue
                hit = next((p for p in (target, str(Path(path).parent / target)) if (ROOT / p).is_file()), None)
                if hit is None:
                    errors.append(f"{path}:{n}: names missing doc {target}")
                elif frag and frag not in anchors(hit):
                    errors.append(f"{path}:{n}: {target} has no heading #{frag}")


def check_md_paths(errors):
    tick = re.compile(r"`((?:" + "|".join(map(re.escape, TOP)) + r")[\w./-]*(?:\.\w+|/))[`\s#:]")
    for path in tracked("*.md"):
        fence = False
        for n, line in enumerate(read(path).splitlines(), 1):
            if line.lstrip().startswith("```"):
                fence = not fence
                continue
            for m in tick.finditer(line):
                p = m.group(1)
                if p in NOT_OURS or (ROOT / p).exists():
                    continue
                errors.append(f"{path}:{n}: names missing path {p}")


def program_text():
    return "\n".join(read(p) for p in tracked("ap", "game", "platform", "include", "main.c", "tools/decrypted"))


def check_symbols(errors):
    docs = {p: read(p) for p in tracked("*.md")}
    program = program_text()
    cheats = read("include/namespace_Main.h")
    for path, text in docs.items():
        for name in sorted(set(re.findall(r"\bCTR_DEV_[A-Z0-9_]*[A-Z0-9]\b", text))):
            if f'"{name}"' not in program:
                errors.append(f"{path}: {name} is not read by the program")
        for name in sorted(set(re.findall(r"\bCHEAT_[A-Z0-9_]+\b", text))):
            if not re.search(rf"\b{name}\b", cheats):
                errors.append(f"{path}: {name} is not defined in include/namespace_Main.h")


def check_filter_tables(errors):
    doc, menu = "docs/SCREEN-FILTERS.md", read("game/230/MM_ConfigMenu.c")
    for key, array in (("screen_filter", "s_screenFilterNames"), ("colour_filter", "s_colourFilterNames")):
        m = re.search(array + r"\[\]\s*=\s*\{(.*?)\}", menu, re.S)
        names = re.findall(r'"([^"]*)"', m.group(1)) if m else []
        rows, table = [], False
        for line in read(doc).splitlines():
            if line.startswith("|") and f"`{key}=`" in line:
                table = True
            elif table and line.startswith("|"):
                cells = [c.strip() for c in line.strip("|").split("|")]
                if cells[1].isdigit():
                    rows.append((cells[0], int(cells[1])))
            elif table:
                break
        want = list(zip(names, range(len(names))))
        if not names or rows != want:
            errors.append(f"{doc}: {key} table {rows} does not match {array} {want}")


def check_orphan_docs(errors):
    pages = set(re.findall(r'"(docs/[^"]+\.md)"\s*:', read("site/build.py")))
    others = [p for p in tracked() if Path(p).suffix in TEXT | {".md"} or Path(p).name == "CMakeLists.txt"]
    texts = {p: read(p) for p in others}
    for doc in tracked("docs/*.md"):
        if doc in pages:
            continue
        name = Path(doc).name
        if not any(name in t for p, t in texts.items() if p != doc):
            errors.append(f"{doc}: not a site page and nothing links to it; delete it or link it")


def check_start_ids(errors):
    have = set(re.findall(r'data-id="([^"]+)"', read("site/start.html")))
    for line in read("tools/fixtures/start-step-ids.txt").splitlines():
        if line.strip() and not line.startswith("#") and line.strip() not in have:
            errors.append(f"site/start.html: Start Here step id {line.strip()!r} is gone; saved progress for it is lost")


ATTRIBUTION = re.compile(r"(?im)^(co-authored-by:.*\b(claude|copilot|cursor|chatgpt|openai|anthropic|gemini|codex)\b"
                         r"|.*generated (with|by) .*\b(claude|copilot|cursor|chatgpt|codex|ai)\b)")


def check_commits(errors, rng):
    log = subprocess.check_output(["git", "log", "--format=%H%x00%B%x01", rng], cwd=ROOT, text=True, encoding="utf-8")
    for entry in filter(str.strip, log.split("\x01")):
        sha, body = entry.strip().split("\0", 1)
        if m := ATTRIBUTION.search(body):
            errors.append(f"commit {sha[:12]}: tooling attribution {m.group(0).strip()!r}")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--commits", metavar="RANGE", help="also check these commit messages, e.g. origin/main..HEAD")
    args = ap.parse_args()
    errors = []
    check_code_doc_refs(errors)
    check_md_paths(errors)
    check_symbols(errors)
    check_filter_tables(errors)
    check_orphan_docs(errors)
    check_start_ids(errors)
    if args.commits:
        check_commits(errors, args.commits)
    if errors:
        print("\n".join(errors))
        sys.exit(f"{len(errors)} stale doc claim(s)")
    print("doc claims: ok")


if __name__ == "__main__":
    main()
