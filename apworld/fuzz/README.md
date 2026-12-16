# CTR world CI

[The CTR world workflow](../../.github/workflows/apworld.yml) packs `ctr.apworld`, runs the world tests and fuzzes the packed world inside Archipelago.

`arms.txt` is the active arm registry: name, full generation count, push generation count, meta template and hook. `matrix.py push` selects arms with a push count; `matrix.py full` selects every arm at its full count. Pushes and pull requests use the quick set. Nightly runs and manual runs with `tier=full` use the full set. The nightly run tests `dev`, or `main` while there is no `dev` branch.

`harness/` is everything the jobs run besides Archipelago itself: `fuzz.py` (Archipelago-fuzzer, printing each generation's seed), the check hooks in `hooks/` (`ctr_ut_hook.py` is ours, the rest came from apworld-fuzz-hooks), `empty.apworld` for the multiworld hooks, and `canonical.py`, which generates one seed from the default options template. Nothing is fetched from another repository, so edit these files like our own; `harness/LICENSE` keeps the MIT notices of the imported ones.

Gem Cup templates replace count, track selection and both gauntlet toggles; a meta name ending in `-gauntlet` enables the toggles, while other Gem Cup arms disable them.

A failed generation uploads its YAML and log as `fuzz-failure-<arm>`. The log records the generation seed and `PYTHONHASHSEED`. Use both to reproduce it in the [Archipelago test checkout](../../docs/DEVELOPMENT.md#testing).
