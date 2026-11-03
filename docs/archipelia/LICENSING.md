# Licensing review (board item I-4)

Date of review: 2026-11-03. Sources: files in this fork (9.3.1, branch `archipelia`), the
`community/Harkipellago` branch (jeromkiller/Shipwright_archipellago) via `git show`/`git ls-tree`,
and read-only fetches of GitHub raw files and the GitHub repo API. This is an engineering reading of the
licence texts, not legal advice. Note: in this worktree the `libultraship/` and `torch/` submodules are
not checked out (empty directories), so their licences were read upstream.

## Summary table

| Repo / component | Licence | Where the licence is | What it allows us | Obligations |
|---|---|---|---|---|
| Shipwright (HarbourMasters/Shipwright), our fork base | **None declared.** GitHub API `license: null`; no LICENSE/COPYING at root or in `soh/`; README and `docs/CREDITS.md` give no licence terms | n/a (only `soh/soh/Enhancements/randomizer/3drando/LICENSE.md`, covering that subfolder) | Nothing is granted in writing. Default copyright applies (all rights reserved). Public forking and long-standing public distribution of builds are implied permission only | Keep upstream credits (`docs/CREDITS.md`). See "Risks" |
| Shipwright subfolder `3drando/` (derived from OoT-Randomizer) | MIT, (c) 2017 Amazing Ampharos (credits Junglechief87, LLCoolDave, KevinCathcart) | `soh/soh/Enhancements/randomizer/3drando/LICENSE.md` | Use, modify, distribute, sell | Keep copyright + permission notice in copies; the file is already in the tree and must ship with source |
| libultraship (kenix3), submodule | MIT, (c) 2022 kenix3 | `LICENSE` in upstream repo (submodule not checked out here) | Use, modify, distribute, sell | Include copyright + permission notice with distributions |
| Torch (HarbourMasters), submodule | MIT, (c) 2023 Lywx | `LICENSE` in upstream repo (submodule not checked out here) | As above | As above |
| OoT decompilation (zeldaret/oot), basis of SoH game code | None declared (GitHub `license: null`) | n/a | Nothing in writing | Same position as Shipwright; code only, no ROM data |
| Community client, `community/Harkipellago` (jeromkiller/Shipwright_archipellago) | **None declared.** No LICENSE file anywhere in the tree (`git ls-tree -r`), no licence text in `soh/soh/Network/Archipelago/` sources or README, repo API `license: null`. The branch README is Shipwright's, unchanged. It is a GitHub fork of Shipwright, so a derivative of unlicensed code | n/a | Nothing in writing. We have no grant to copy it into our fork | Need explicit permission from the author(s) (jeromkiller and contributors), ideally a committed LICENSE |
| apclientpp (black-sliver), pinned `7f33a384` | MIT, (c) 2022-2025 black-sliver, FelicitusNeko, highrow623, NewSoupVi | `LICENSE` | Use, modify, distribute, sell | Keep copyright + permission notice in source and in bundled third-party notices |
| wswrap (black-sliver), pinned `d0505e0e` | MIT, (c) 2021 black-sliver | `LICENSE` | As above | As above |
| websocketpp (zaphoyd), pinned `bce25867` | BSD 3-Clause (c) 2014 Peter Thorson, plus bundled: base64 (Rene Nyffenegger licence; acknowledgement appreciated, altered versions must be marked), sha1 (Micael Hildenborg, 3-clause BSD), md5 (Aladdin Enterprises / L. Peter Deutsch, zlib-like), utf8_validation (Bjoern Hoehrmann, MIT-style) | `COPYING` | Use, modify, distribute, sell | Binaries: reproduce each copyright notice, conditions and disclaimer in documentation/accompanying materials; no use of authors' names for endorsement |
| asio (chriskohlhoff), tag `asio-1-30-2` | Boost Software License 1.0 | `asio/LICENSE_1_0.txt` | Use, modify, distribute, sell | Notice not required for machine-executable binaries; required if source is redistributed |
| valijson (tristanpenman), tag `v1.0.6` | BSD 2-Clause (text unnamed in file), (c) 2016 Tristan Penman, (c) 2016 Akamai Technologies | `LICENSE` | Use, modify, distribute, sell | Binaries: reproduce notice, conditions and disclaimer in documentation/accompanying materials |
| nlohmann/json | MIT, (c) 2013-2026 Niels Lohmann | `LICENSE.MIT` | As above | Keep notice (already a SoH dependency) |
| OpenSSL (used for wss), via vcpkg/system | Apache-2.0 for 3.x (not fetched in this review; verify the version actually linked) | upstream | Use, redistribute | Include licence (and NOTICE) if linked/shipped; check version |
| dr_libs (mackron), pinned in community CMake | Public domain / MIT-0 dual (not fetched in this review) | upstream | Use | None; verify when porting |
| Archipelago core (ArchipelagoMW/Archipelago) | MIT | `LICENSE` in HarbourMasters/Archipelago-SoH root (copyright lines: LLCoolDave 2017, Berserker66 2025, CaitSith2 2022, LegendaryLinux 2021). Text says subdirectories with their own LICENSE follow that file | Use, modify, distribute, sell | Keep copyright + permission notice with copies |
| HarbourMasters/Archipelago-SoH branch `oot-soh`, `worlds/oot_soh` (the `oot_soh` apworld) | Covered by the repo's root MIT licence. GitHub API shows `NOASSERTION` ("Other") only because the file has several copyright lines. `worlds/oot_soh/` has no LICENSE, README or credits file; `archipelago.json` lists 16 authors | root `LICENSE` | Use, modify, distribute, sell (including a modified apworld) | Keep the root MIT notice; credit the authors listed in `archipelago.json` |
| Archipelago-SoH `worlds/oot` (original Archipelago OoT world; not the one we ship) | MIT, (c) 2017 Amazing Ampharos, (c) 2022 espeon65536 | `worlds/oot/LICENSE` | As above | Only relevant if we copy files from `worlds/oot` into our apworld: then carry this LICENSE |

## Game assets

Shipwright states it contains no copyrighted assets; the player supplies their own legally acquired ROM,
and the game extracts and reformats assets into `.o2r` archives locally (README "Quick Start" and
"Project Overview"). Our builds and apworld must keep that rule: never ship a ROM, `oot.o2r`/`oot-mq.o2r`,
or any ROM-derived data, and keep the `.o2r` generation step on the player's machine. The community
branch's `soh/assets/custom/objects/object_archipelago_item/*` are display lists and textures made by the
community authors (provenance unknown, no licence), so they fall under the same permission question as the
client code.

## Risks and open points

1. **Shipwright has no licence.** Everything we build on (including our existing fork) rests on implied
   permission. This is upstream's position and we cannot fix it, but it means we have no written grant for
   SoH code, the OoT decomp, or the community client. Asking HarbourMasters for a licence statement would
   settle the base question.
2. **Community client has no licence.** It is derived from unlicensed Shipwright code and carries no grant
   of its own. Copying its `soh/soh/Network/Archipelago/` sources, its CMake changes or its custom assets
   into our fork needs written permission from jeromkiller (and other contributors). Asking them to add a
   LICENSE would be enough.
3. **`oot_soh` provenance.** It sits under the MIT root licence, but its logic files (`Hints.py`,
   `ItemPool.py`, `LogicHelpers.py`, `Regions.py`, etc.) appear to port Shipwright's randomizer logic (itself
   derived from MIT OoT-Randomizer per `3drando/LICENSE.md`). Carry the Amazing Ampharos MIT notice if any
   file derives from OoT-Randomizer. Low practical risk, but unverified.
4. **websocketpp bundled licences** and the **OpenSSL version** must go into the third-party notices file.
5. Not verified: dr_libs licence text, OpenSSL version, exact submodule commits of libultraship/Torch.

## Conclusion

The client's third-party dependencies (apclientpp, wswrap, websocketpp, asio, valijson, nlohmann/json,
OpenSSL) are all permissively licensed (MIT, BSD, Boost, Apache-2.0) and may be bundled in our builds, and
Archipelago core and the `oot_soh` apworld are MIT, so we may ship an apworld built from `oot_soh` source
(modified if needed) provided we keep the Archipelago MIT notice and the author credits. The blocker is the
community client itself: `community/Harkipellago` has no licence and descends from unlicensed Shipwright, so
we have no legal grant to port its code or custom assets. We should get explicit written permission from
jeromkiller (ideally a LICENSE commit) before porting, or reimplement against apclientpp ourselves. Every
build must carry a third-party notices file containing: the libultraship (kenix3) and Torch (Lywx) MIT
notices, the 3drando/OoT-Randomizer MIT notice, apclientpp and wswrap MIT notices, the websocketpp `COPYING`
text (BSD-3 plus bundled base64/sha1/md5/utf8 notices), the valijson BSD-2 notice, nlohmann/json MIT, and
OpenSSL Apache-2.0 if linked. The apworld must carry the Archipelago MIT LICENSE (plus the `worlds/oot`
LICENSE if any file is copied from it). We never distribute ROMs or ROM-derived assets.
