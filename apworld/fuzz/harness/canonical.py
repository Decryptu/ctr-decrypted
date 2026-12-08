"""Generate one seed from the default options template of the packed world.

Run from the Archipelago folder, with ctr.apworld in custom_worlds/:

    python canonical.py [--out canonical_output] [--seed 0]

Archipelago writes the template a player gets from "Generate Template Options";
this generates a single-player seed from it (core generation only, no output
stage). It proves the shipped defaults load, fill and finish, which the random
fuzz arms do not: they never roll exactly the defaults. Exit code is
Generate.py's; the template, log and a JSON summary land in --out.
"""
import argparse
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

GAME = "Crash Team Racing"
ARCHIVE = Path("custom_worlds/ctr.apworld").resolve()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=Path, default=Path("canonical_output"))
    parser.add_argument("--seed", type=int, default=0)
    args = parser.parse_args()
    out = args.out.resolve()
    players = out / "players"
    players.mkdir(parents=True, exist_ok=True)

    sys.path.insert(0, str(Path.cwd()))
    import worlds  # noqa: F401  registers custom_worlds
    from worlds.AutoWorld import AutoWorldRegister
    from Options import generate_yaml_templates
    from Utils import get_file_safe_name

    world = AutoWorldRegister.world_types.get(GAME)
    source = Path(getattr(sys.modules.get(world.__module__ if world else ""), "__file__", "") or "")
    if world is None or ARCHIVE not in source.parents:
        print(f"{GAME} did not load from {ARCHIVE} (got {source or 'nothing'})")
        return 1

    with tempfile.TemporaryDirectory() as tmp:
        generate_yaml_templates(tmp, True)
        shutil.copy2(Path(tmp) / f"{get_file_safe_name(GAME)}.yaml", players / "Player1.yaml")

    done = subprocess.run(
        [sys.executable, "Generate.py", "--player_files_path", str(players),
         "--outputpath", str(out / "output"), "--seed", str(args.seed),
         "--multi", "1", "--spoiler", "0", "--skip_output"],
        text=True, capture_output=True)
    log = done.stdout + done.stderr
    (out / "generation.log").write_text(log, encoding="utf-8")
    print(log)
    (out / "result.json").write_text(json.dumps(
        {"game": GAME, "seed": args.seed, "returncode": done.returncode}, indent=2) + "\n")
    print(f"canonical default: {'passed' if done.returncode == 0 else 'FAILED'}")
    return done.returncode


if __name__ == "__main__":
    raise SystemExit(main())
