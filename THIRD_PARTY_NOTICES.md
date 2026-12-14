# Third-party notices

SNCasual's own code (everything not listed below) is under the MIT License in [LICENSE](LICENSE).

## Included in this repository

| Files | Project | License |
| --- | --- | --- |
| `extern/SkyrimNet/PublicAPI.h`, `PublicAPIDiaryQuery.h`, `PublicAPIMemoryQuery.h` | SkyrimNet plugin API headers, (c) 2025-2026 Fateless.Ai | MIT (notice kept in each file). SkyrimNet itself is not open source and is not included. |
| `extern/MagelightUI_API.h` | Magelight UI public API header, (c) 2026 Severause | MIT, see `extern/MagelightUI_LICENSE.txt` |

## Compile-time stubs (`papyrus/stubs`)

These files only declare the few function signatures that SNCasual's scripts, or SexLab's own
sources, call, so the scripts compile without the full source of each mod. They contain no
implementation, are never compiled into the release and are never shipped; in game the real
scripts from each mod are used.

| Stub | Stands in for |
| --- | --- |
| `papyrus/stubs/OStim/OActor.psc`, `OThreadBuilder.psc` | OStim Standalone |
| `papyrus/stubs/SexLabDeps/FNIS.psc` | FNIS (or Nemesis' FNIS stand-in) |
| `papyrus/stubs/SexLabDeps/MfgConsoleFunc.psc` | Mfg Fix / Mfg Fix NG |
| `papyrus/stubs/SexLabDeps/NiOverride.psc` | RaceMenu (NiOverride) |

## Libraries fetched at build time (not in this repository)

| Library | License |
| --- | --- |
| [CommonLibSSE-NG](https://github.com/CharmedBaryon/CommonLibSSE-NG), via vcpkg | MIT |
| [nlohmann/json](https://github.com/nlohmann/json), via vcpkg | MIT |
| spdlog, fmt and other CommonLibSSE-NG dependencies, via vcpkg | MIT and compatible |

The release DLL links these statically; their MIT notices apply to it.

## Mods SNCasual works with

SKSE, Address Library, SexLab Framework, SkyrimNet, SkyrimNet SexLab, Magelight UI, powerofthree's
Papyrus Extender, SexLab Aroused / OSL Aroused, SexLab Eager NPCs and OStim are separate mods by
their own authors. SNCasual calls them at run time and includes none of their files.

## Acknowledgements

SNCasual's design follows Arousal Based Match Maker (ABMM). The relationship-gain falloff follows
SexLab Eager NPCs' formula, and with SLEN installed SNCasual calls SLEN's own function.
