# Rebasing onto a new SoH release

The `archipelia` branch is Ship of Harkinian's latest release tag plus our commits. When HarbourMasters tags a new
release, move our commits onto it. Run it once a month, or when a release comes out.

## Remotes

| Remote | Use |
|---|---|
| `origin` | the fork, `drizztdourden08/archipelia-soh` (branch `archipelia`, tags `archipelia-v*`) |
| `upstream` | HarbourMasters/Shipwright, fetch only (push is `DISABLED`; never push or open a PR there) |
| `community` | jeromkiller/Shipwright_archipellago, fetch only (the ported Archipelago client) |

The fork's `develop` mirrors upstream's `develop`. Leave it alone: our work lives only on `archipelia`.

## Steps

1. Fetch the new release: `git fetch upstream --tags`. Find the release tag (for example `9.3.2`) and the tag the
   branch sits on now: `git merge-base archipelia <old-tag>` must be the old tag.
2. Make a branch for the work: `git switch -c rebase-<new-tag> archipelia`.
3. Rebase our commits only: `git rebase --onto <new-tag> <old-tag> rebase-<new-tag>`.
   - Conflicts are expected only where upstream files carry our hooks (see `PORT-FOOTPRINT.md`). Keep upstream's
     change and put our hook back in the new code.
   - Our own folders (`soh/soh/Network/Archipelia`, `tools/archipelia-test`, `docs/archipelia`) should not conflict.
4. Update the submodules to what the new tag pins: `git submodule update --init --recursive`.
5. Configure from scratch and build (BUILD.md): `cmake -S . -B build/x64 ...`, then
   `cmake --build build/x64 --config Release --target soh --parallel`.
6. Test: the lobby client tests (BUILD.md), then the hidden e2e harness `tools/archipelia-test/e2e.mjs` in
   `--mode lobby --lobby-auto` and `--mode server`. Both must pass (an item is received).
7. Check the options page still matches the Randomizer tab. Settings upstream added or renamed appear in
   `OPTIONS.md`'s export; regenerate the schema and re-run the YAML golden test.
8. Move `archipelia` to the result: `git switch archipelia && git reset --hard rebase-<new-tag>` (on the local branch
   only, after the tests pass). The next daily sync force-pushes it with `--force-with-lease`.
9. Record the rebase below.

## Log

| Date | From | To | Notes |
|---|---|---|---|
