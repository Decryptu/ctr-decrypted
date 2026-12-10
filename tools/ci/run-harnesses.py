#!/usr/bin/env python3
"""Build and run the host harnesses under tools/test-*.c, tools/test-*.cpp and tools/test-*.py.

Each harness is a single translation unit compiled against the freestanding
_logic.h headers. Most carry their own build line in the leading comment block
(a line starting with cc, gcc or g++, possibly continued on following comment
lines). This runner uses that line when present and a default recipe otherwise.

Python harnesses (tools/test-*.py) are run directly with python3 from the repo root.
A line `cmd <name> :: <shell command>` in the list runs a non-file step (for example
a unittest discover) from the repo root. CI's ci.yml runs this script for all of
them, so the local run and CI use one list and cannot drift.

Which harnesses CI enforces is decided by tools/ci/harnesses.txt: one harness
path per line, optionally followed by `skip <reason>`. A harness file a `cmd`
line names counts as run (it runs through that command, for example once per
argument). `elsewhere <workflow>: <why>` marks a harness another workflow runs
(it needs a setup this job lacks). A harness file that is none of these
fails the run, so adding a harness means deciding whether CI runs it.

Harnesses run in parallel, one per CPU (HARNESS_JOBS overrides it; 1 runs them
one at a time). Each builds to its own output file, and those that write files
do it in their own mkdtemp directory under /tmp (C:\tmp on Windows). Anything a
run leaves in /tmp is deleted when it ends. Results print in a fixed order.

Usage:
  tools/ci/run-harnesses.py            run the listed harnesses, fail on any failure
  tools/ci/run-harnesses.py --only P   run only listed harnesses/commands matching substring P (repeatable)
  tools/ci/run-harnesses.py --all      try every harness, report, never fail (discovery)
  tools/ci/run-harnesses.py --write-list  discovery, then rewrite harnesses.txt from the result
  tools/ci/run-harnesses.py --shard K/N --results DIR  run a weighted shard, K from 0
  tools/ci/run-harnesses.py --summary DIR --count N   check all shard results
"""
import concurrent.futures, glob, hashlib, os, re, shlex, shutil, subprocess, sys, time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
LIST = os.path.join(ROOT, "tools", "ci", "harnesses.txt")
OUT = os.environ.get("HARNESS_OUT", "/tmp/ctr-harness")
JSON_INC = os.environ.get("HARNESS_JSON_INCLUDE", "ap/vendor/json/include")
JOBS = int(os.environ.get("HARNESS_JOBS", "0")) or os.cpu_count() or 1
# Sources are UTF-8. Python steps open files in UTF-8 mode, as on Linux;
# Windows would otherwise read them in its locale code page.
os.environ["PYTHONUTF8"] = "1"

DEFAULT_C = "cc -Wall -Wextra -DCTR_NATIVE -DCTR_AP -I ap -I . -I include -o {out} {src} -lm"
# Harnesses without a header build line that compile a production unit name it
# in their text; map the name to the unit to link.
EXTRA_UNITS = {"ap_seedcfg": "ap/ap_seedcfg.cpp", "ap_charseat": "ap/ap_charseat.c"}

DEFAULT_CPP = ("g++ -m32 -std=c++17 -DCTR_AP -I ap -I . -I include -I " + JSON_INC +
               " -o {out} {src}")


def header_command(src):
    """Return the build command from the leading comment, or None."""
    lines = open(src, encoding="utf-8", errors="replace").read().splitlines()[:40]
    cmd = None
    for i, ln in enumerate(lines):
        if not ln.startswith("//"):
            if cmd is not None:
                break
            continue
        body = ln[2:].strip()
        if cmd is None:
            if re.match(r"^(cc|gcc|g\+\+|c\+\+|clang|clang\+\+)\s", body):
                cmd = body
            continue
        # continuation: option-looking line, or a line that names the source file
        if body.startswith("/tmp/") or body.startswith("&&"):
            break  # the run step; we run the binary ourselves
        if (body.startswith("-") or body.startswith("\\") or body.endswith("\\") or "-o /tmp/" in body
                or re.match(r"^(tools|ap|platform|game|include)/", body)):
            cmd += " " + body
        else:
            break
    if cmd is None:
        return None
    cmd = cmd.replace("\\", " ")
    # drop the trailing "&& /tmp/x" run step; we run the binary ourselves
    cmd = cmd.split("&&")[0].strip()
    return cmd


def build_command(src):
    name = os.path.splitext(os.path.basename(src))[0]
    # Forward slash, not os.path.join: on Windows a backslash would be eaten
    # by shlex.split below, and the binary would land beside the folder.
    out = OUT.rstrip("/") + "/" + name
    cmd = header_command(src)
    if cmd:
        # rewrite the header's -o target to our output dir
        cmd = re.sub(r"-o\s+\S+", lambda _: "-o " + out, cmd)
        if "-o " not in cmd:
            cmd += " -o " + out
        cmd = cmd.replace("ap/vendor/json/include", JSON_INC)
    else:
        tmpl = DEFAULT_CPP if src.endswith(".cpp") else DEFAULT_C
        cmd = tmpl.format(out=out, src=src)
        # production units a harness links against when it names them
        text = open(os.path.join(ROOT, src), encoding="utf-8", errors="replace").read()
        for needle, unit in EXTRA_UNITS.items():
            if needle in text:
                # g++ would compile a .c unit as C++, with mangled names
                cmd += f" -x c {unit} -x none" if src.endswith(".cpp") and unit.endswith(".c") else " " + unit
    # A `// windows: <args>` line in the leading comment adds those arguments
    # on Windows only, for what MinGW needs and Linux does not (-lwinhttp).
    if os.name == "nt":
        for ln in open(os.path.join(ROOT, src), encoding="utf-8", errors="replace").read().splitlines()[:40]:
            m = re.match(r"^//\s*windows:\s*(.+)$", ln)
            if m:
                cmd += " " + m.group(1).strip()
    return cmd, out


def run_py(src):
    cmd = "python3 " + src
    try:
        r = subprocess.run([sys.executable, src], cwd=ROOT, capture_output=True, text=True, timeout=600)
    except Exception as e:  # noqa: BLE001
        return "run-error", cmd, str(e)
    if r.returncode != 0:
        return "run-fail", cmd, (r.stdout + r.stderr)[-1500:]
    return "pass", cmd, ""


def msys_bash():
    """MSYS2's bash.exe for the MinGW gcc on PATH (<msys>/usr/bin/bash.exe), or None."""
    real = os.environ.get("NOSAN_REAL_DIR") or os.path.dirname(shutil.which("gcc") or "")
    if not real:
        return None
    candidate = os.path.join(os.path.dirname(os.path.dirname(real)), "usr", "bin", "bash.exe")
    return candidate if os.path.exists(candidate) else None


def run_cmd(cmd):
    # `python3` steps run on this interpreter, as the .py harnesses do. On
    # Windows the shell's python3 is MinGW's, which starts the real compilers
    # from its own folder by bare name; gcc then finds its install through
    # PATH, where the nosan shims come first, and cannot find cc1.
    args = [sys.executable] + shlex.split(cmd[len("python3 "):]) if cmd.startswith("python3 ") else cmd
    # `bash` steps run on MSYS2's bash, beside the MinGW toolchain: the shell's
    # first `bash` on Windows is often WSL's, a different system.
    env = None
    if os.name == "nt" and cmd.startswith("bash ") and msys_bash():
        args = [msys_bash()] + shlex.split(cmd[len("bash "):])
        # Its own tools (dirname, mktemp) after the shims and compilers.
        env = dict(os.environ, MSYSTEM="MINGW32", CHERE_INVOKING="1",
                   PATH=os.environ["PATH"] + os.pathsep + os.path.dirname(msys_bash()))
    try:
        r = subprocess.run(args, shell=isinstance(args, str), cwd=ROOT, capture_output=True, text=True,
                           timeout=1200, env=env)
    except Exception as e:  # noqa: BLE001
        return "run-error", cmd, str(e)
    if r.returncode != 0:
        return "run-fail", cmd, (r.stdout + r.stderr)[-1500:]
    return "pass", cmd, ""


def unreached_stubs(src, out, log):
    """Windows: a stub for each symbol a C harness links to but never calls.

    A harness compiles game files whole, and their functions name others the
    harness never runs. Linux drops those functions with --gc-sections before
    resolving their references; MinGW's linker resolves them first and fails.
    When the link failed on undefined references alone, this writes a unit
    with one stub per name, each printing its name and aborting, so a stub
    that does run fails the harness loudly. Returns its path, or None."""
    if not src.endswith(".c") or re.search(r"\.(c|h|inc):\d+:\d+: error:", log):
        return None
    names = sorted(set(re.findall(r"undefined reference to `([A-Za-z_][A-Za-z0-9_]*)'", log)))
    if not names:
        return None
    path = out + "-unreached.c"
    with open(path, "w") as f:
        f.write("#include <stdio.h>\n#include <stdlib.h>\n")
        f.write("static void unreached(const char *name)\n{\n"
                "\tfprintf(stderr, \"harness called %s, which only links on Windows as a stub\\n\", name);\n"
                "\tabort();\n}\n")
        for name in names:
            f.write(f"void {name}(void) {{ unreached(\"{name}\"); }}\n")
    return path


def run_one(src):
    if src.endswith(".py"):
        return run_py(src)
    cmd, out = build_command(src)
    t0 = time.time()
    try:
        b = subprocess.run(shlex.split(cmd), cwd=ROOT, capture_output=True, text=True, timeout=600)
        if b.returncode != 0 and os.name == "nt":
            stubbed = unreached_stubs(src, out, b.stderr + b.stdout)
            if stubbed:
                cmd += " " + stubbed
                b = subprocess.run(shlex.split(cmd), cwd=ROOT, capture_output=True, text=True, timeout=600)
    except Exception as e:  # noqa: BLE001
        return "build-error", cmd, str(e)
    if b.returncode != 0:
        return "build-fail", cmd, (b.stderr or b.stdout)[-1500:]
    built = time.time() - t0
    try:
        r = subprocess.run([out], cwd=ROOT, capture_output=True, text=True, timeout=600)
    except Exception as e:  # noqa: BLE001
        return "run-error", cmd, str(e)
    if r.returncode != 0:
        return "run-fail", cmd, (r.stdout + r.stderr)[-1500:]
    return "pass", cmd, f"build {built:.1f}s run {time.time() - t0 - built:.1f}s"


ELSEWHERE = {}  # harness -> the workflow that runs it, from `elsewhere` lines


def read_list():
    listed, skipped, cmds = {}, {}, {}
    if not os.path.exists(LIST):
        return listed, skipped, cmds
    for ln in open(LIST):
        ln = ln.strip()
        if not ln or ln.startswith("#"):
            continue
        if ln.startswith("cmd "):
            name, _, command = ln[4:].partition("::")
            cmds[name.strip()] = command.strip()
            continue
        parts = ln.split(None, 2)
        if len(parts) >= 2 and parts[1] == "elsewhere":
            ELSEWHERE[parts[0]] = parts[2] if len(parts) > 2 else ""
        elif len(parts) >= 2 and parts[1] == "skip":
            skipped[parts[0]] = parts[2] if len(parts) > 2 else ""
        else:
            listed[parts[0]] = True
    return listed, skipped, cmds


def covered(all_rel, cmds):
    """Harness files a `cmd` line runs (it names the file in its command)."""
    return {r for r in all_rel if any(r in command for command in cmds.values())}


def install_nosan_shim():
    """On Windows, put compilers that drop -fsanitize first on PATH (see nosan-shim.c)."""
    real = shutil.which("gcc")
    if os.name != "nt" or real is None:
        return
    # Windows looks in the launching program's own folder before PATH, so under
    # MinGW's python the real compilers next to it would win over the shims.
    if os.path.exists(os.path.join(os.path.dirname(sys.executable), "gcc.exe")):
        sys.exit("run this with a Python outside the MinGW bin folder, e.g. py -3 tools/ci/run-harnesses.py")
    shim_dir = os.path.join(OUT, "nosan")
    os.makedirs(shim_dir, exist_ok=True)
    first = os.path.join(shim_dir, "cc.exe")
    subprocess.run([real, "-O2", "-o", first, os.path.join(ROOT, "tools", "ci", "nosan-shim.c")], check=True)
    for name in ("gcc.exe", "g++.exe", "c++.exe"):
        shutil.copyfile(first, os.path.join(shim_dir, name))
    os.environ["NOSAN_REAL_DIR"] = os.path.dirname(real)
    os.environ["PATH"] = shim_dir + os.pathsep + os.environ["PATH"]
    print("windows: harnesses build without -fsanitize (MinGW has no UBSan runtime)")


WEIGHTS = os.path.join(ROOT, "tools", "ci", "harness-weights.txt")
DEFAULT_WEIGHT = 0.7


def read_weights():
    weights = {}
    if os.path.exists(WEIGHTS):
        for ln in open(WEIGHTS):
            ln = ln.strip()
            if ln and not ln.startswith("#"):
                name, _, secs = ln.rpartition("::")
                weights[name.strip()] = float(secs)
    return weights


def shard_of(name, count, _cache={}):
    key = count
    if key not in _cache:
        listed, _skipped, cmds = read_list()
        names = [n for n in discover() if n in listed] + list(cmds)
        weights = read_weights()
        plan, load = {}, [0.0] * count
        for n in names:
            if n not in weights:
                plan[n] = int(hashlib.sha1(n.encode()).hexdigest(), 16) % count
                load[plan[n]] += DEFAULT_WEIGHT
        for n in sorted((n for n in names if n in weights), key=lambda n: (-weights[n], n)):
            plan[n] = min(range(count), key=lambda i: (load[i], i))
            load[plan[n]] += weights[n]
        _cache[key] = plan
    return _cache[key].get(name, int(hashlib.sha1(name.encode()).hexdigest(), 16) % count)


def flag_value(flag):
    i = sys.argv.index(flag)
    if i + 1 >= len(sys.argv):
        sys.exit(f"{flag} needs a value")
    return sys.argv[i + 1]


def discover():
    all_src = sorted(glob.glob(os.path.join(ROOT, "tools", "test-*.c")) +
                     glob.glob(os.path.join(ROOT, "tools", "test-*.cpp")) +
                     glob.glob(os.path.join(ROOT, "tools", "test-*.py")))
    return [os.path.relpath(p, ROOT).replace(os.sep, "/") for p in all_src]


def summarize(results_dir):
    """Global verdict for sharded CI: every shard file present, nothing failed, nothing unlisted."""
    listed, skipped, cmds = read_list()
    all_rel = discover()
    files = sorted(glob.glob(os.path.join(results_dir, "**", "shard-*.txt"), recursive=True))
    passed, failed, seen, shards = 0, [], set(), set()
    for f in files:
        shards.add(int(re.search(r"shard-(\d+)\.txt$", f).group(1)))
        for ln in open(f):
            status, name, _secs = ln.rstrip("\n").split("\t")
            seen.add(name)
            if status == "pass":
                passed += 1
            else:
                failed.append(name)
    problems = []
    if "--count" in sys.argv and shards != set(range(int(flag_value("--count")))):
        problems.append(f"expected shards 0..{int(flag_value('--count')) - 1}, found {sorted(shards)}")
    for name in sorted(p for p in listed if p not in all_rel):
        problems.append(f"listed but missing from tools/: {name}")
    for name in sorted(({p for p in all_rel if p in listed} | set(cmds)) - seen):
        problems.append(f"not run by any shard: {name}")
    unlisted = [r for r in all_rel if r not in listed and r not in skipped and r not in ELSEWHERE and r not in covered(all_rel, cmds)]
    for r in unlisted:
        print(f"unlisted    {r}  (add it to tools/ci/harnesses.txt, or `skip <reason>`)")
    for r in failed:
        print(f"failed      {r}")
    for pr in problems:
        print(pr)
    print(f"\n{passed} passed, {len(failed)} failed, {len(skipped)} skipped, {len(unlisted)} unlisted")
    return 1 if (failed or unlisted or problems) else 0


def main():
    tmp = os.path.abspath("/tmp")
    before = set(os.listdir(tmp)) if os.path.isdir(tmp) else set()
    try:
        return run(sys.argv[1] if len(sys.argv) > 1 else "ci")
    finally:
        # Harnesses don't all delete their mkdtemp folders; nothing in /tmp
        # outlives the run, the build output in OUT included.
        if os.path.isdir(tmp):
            for name in set(os.listdir(tmp)) - before:
                path = os.path.join(tmp, name)
                if os.path.isdir(path):
                    shutil.rmtree(path, ignore_errors=True)
                else:
                    try:
                        os.remove(path)
                    except OSError:
                        pass


def flag_values(flag):
    out = []
    for i, arg in enumerate(sys.argv):
        if arg == flag and i + 1 < len(sys.argv):
            out.append(sys.argv[i + 1])
    return out


def run(mode):
    if "--summary" in sys.argv:
        return summarize(flag_value("--summary"))
    only = flag_values("--only")
    if only:
        mode = "ci"
    shard = None
    if "--shard" in sys.argv:
        k, _, n = flag_value("--shard").partition("/")
        shard = (int(k), int(n))
        results_dir = flag_value("--results")
        os.makedirs(results_dir, exist_ok=True)
        mode = "ci"
    if mode not in ("ci", "--all", "--write-list"):
        raise SystemExit(f"unknown argument: {mode} (expected --only, --all, --write-list, --shard, or --summary)")
    os.makedirs(OUT, exist_ok=True)
    install_nosan_shim()
    all_src = sorted(glob.glob(os.path.join(ROOT, "tools", "test-*.c")) +
                     glob.glob(os.path.join(ROOT, "tools", "test-*.cpp")) +
                     glob.glob(os.path.join(ROOT, "tools", "test-*.py")))
    # harnesses.txt uses forward slashes; Windows Python's relpath does not.
    all_rel = [os.path.relpath(p, ROOT).replace(os.sep, "/") for p in all_src]
    listed, skipped, cmds = read_list()
    results, times = {}, {}
    mine = (lambda name: True) if shard is None else (lambda name: shard_of(name, shard[1]) == shard[0])
    matches = (lambda name: True) if not only else (lambda name: any(p in name for p in only))
    targets = all_rel if mode in ("--all", "--write-list") else [p for p in all_rel if p in listed and mine(p) and matches(p)]
    # The `cmd` steps go first: they are the longest (one builds SDL), so they
    # start while the short harnesses fill the other workers.
    jobs = [(name, run_cmd, command) for name, command in cmds.items() if mine(name) and matches(name)] if mode == "ci" else []
    jobs += [(rel, run_one, rel) for rel in targets]
    if only and not jobs:
        raise SystemExit(f"no listed harness or command matched --only {only!r}")
    def timed(job):
        start = time.time()
        result = job[1](job[2])
        return result, time.time() - start

    with concurrent.futures.ThreadPoolExecutor(max_workers=JOBS) as pool:
        for (name, _, _), (result, elapsed) in zip(jobs, pool.map(timed, jobs)):
            times[name] = elapsed
            status, cmd, detail = result
            results[name] = result
            print(f"{status:11s} {name}", flush=True)
            if status != "pass" and mode == "ci":
                print("  cmd: " + cmd)
                print("  " + detail.replace("\n", "\n  "))
    if mode == "--write-list":
        with open(LIST, "w") as f:
            f.write("# Harnesses CI runs (tools/ci/run-harnesses.py). One per line; `skip <reason>` opts out.\n")
            f.write("# Regenerate with: tools/ci/run-harnesses.py --write-list\n")
            for name, command in cmds.items():
                f.write(f"cmd {name} :: {command}\n")
            for rel in all_rel:
                st = results[rel][0]
                if st == "pass":
                    f.write(rel + "\n")
                else:
                    f.write(f"{rel} skip {st} under the generic recipe; give it a build line in its header comment\n")
        print("wrote " + LIST)
        return 0
    if mode == "--all":
        return 0
    failed = [r for r, v in results.items() if v[0] != "pass"]
    if shard is not None:
        # The summary job owns the global unlisted check and the totals.
        with open(os.path.join(results_dir, f"shard-{shard[0]}.txt"), "w") as f:
            for name, v in results.items():
                f.write(f"{v[0]}\t{name}\t{times[name]:.1f}\n")
        print(f"\nshard {shard[0]}/{shard[1]}: {len(results) - len(failed)} passed, {len(failed)} failed")
        return 1 if failed else 0
    if only:
        print(f"\n{len(results) - len(failed)} passed, {len(failed)} failed (filtered by --only)")
        return 1 if failed else 0
    unlisted = [r for r in all_rel if r not in listed and r not in skipped and r not in ELSEWHERE and r not in covered(all_rel, cmds)]
    for r in unlisted:
        print(f"unlisted    {r}  (add it to tools/ci/harnesses.txt, or `skip <reason>`)")
    print(f"\n{len(results) - len(failed)} passed, {len(failed)} failed, {len(skipped)} skipped, {len(unlisted)} unlisted")
    return 1 if (failed or unlisted) else 0


if __name__ == "__main__":
    sys.exit(main())
