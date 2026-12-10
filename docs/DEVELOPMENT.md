# Working on CTR Decrypted

See [build instructions](../BUILDING.md), [open work](../ROADMAP.md) and the [release process](../RELEASING.md).

## Syncing upstream

Use `python tools/decrypted/upstream_status.py` to see what the project follows and which commits are missing. Import upstream history through `sync-upstream.ps1` with `git-filter-repo` installed. Merge the resulting `clean/` ref.

```powershell
pwsh tools/decrypted/sync-upstream.ps1
pwsh tools/decrypted/sync-upstream.ps1 -Remote ctr-native -Branch master
pwsh tools/decrypted/sync-upstream.ps1 -Remote apworld -Branch main -Path worlds/ctr -Prefix apworld/ctr
pwsh tools/decrypted/sync-upstream.ps1 -Remote apworld -Branch main -Path tools -Prefix apworld/tools -Name apworld-tools
```

Check moved functions for dropped local changes with `python tools/decrypted/merge_audit.py <merge-base> HEAD^1 --moved`. Review the broader output without `--moved` if a change is still missing. Port High Octane selectively with `git cherry-pick -x` and preserve the original source credit. Record partial or skipped ports in `tools/decrypted/highoctane.txt`.

## Testing

- `python tools/ci/run-harnesses.py --only <substring>` runs matching host checks. On Windows, use system Python with the MinGW compiler on `PATH`.
- `pwsh tools/decrypted/apworld-test.ps1` runs the world tests. To reproduce a fuzz failure, use its uploaded player YAML and the log's `PYTHONHASHSEED` in the same Archipelago revision.
- Before moving `dev` to `main`, play a race and enter the Adventure hub in a test build, then connect to a local room. For rendering and timing changes, use [paired captures](DEV-TOOLS.md) and check both frame rates where applicable.

## Site

The published site renders the Markdown sources selected in `site/build.py`. The YAML builder consumes option metadata from the world. Keep a Start Here step's `data-id` when rewording it so saved checklist progress survives.
