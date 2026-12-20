# Third-party notices

SNCasual's own code (everything not listed below) is under the MIT License in [LICENSE](LICENSE).

## Included in this repository

| Files | Project | License |
| --- | --- | --- |
| `extern/SkyrimNet/PublicAPI.h`, `PublicAPIDiaryQuery.h`, `PublicAPIMemoryQuery.h` | SkyrimNet plugin API headers, (c) 2025-2026 Fateless.Ai | MIT (notice kept in each file). SkyrimNet itself is not open source and is not included. |
| `extern/MagelightUI_API.h` | Magelight UI public API header, (c) 2026 Severause | MIT, see `extern/MagelightUI_LICENSE.txt` |
| `extern/PoliticalEngineStrictAPI.h` | Political Engine shared strictness API header (interface declarations only) | Part of Political Engine, copied as its API documentation asks clients to do. Political Engine is optional and is not included. |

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
| [CommonLibSSE-NG](https://github.com/alandtse/CommonLibVR) v20.1.0 (alandtse), via CMake FetchContent | [GPL-3.0-or-later with modding and linking exceptions](https://github.com/alandtse/CommonLibVR/blob/v20.1.0/EXCEPTIONS.md) |
| [commonlib-shared](https://github.com/libxse/commonlib-shared), fetched by CommonLibSSE-NG | GPL-3.0-or-later |
| [nlohmann/json](https://github.com/nlohmann/json), via vcpkg | MIT |
| spdlog, fmt, DirectXTK, DirectXMath, rapidcsv, xbyak, via vcpkg | MIT and compatible |

The release DLL links these statically, so their notices apply to it. Because CommonLibSSE-NG and
commonlib-shared are GPL-3.0-or-later, the DLL as a whole is distributed under the GPL-3.0-or-later; its complete source is
this repository at the release's tag plus the libraries above at the versions pinned in `CMakeLists.txt`
and `vcpkg-configuration.json`. SNCasual's own source files stay under the MIT License.
The release zip carries these notices and the license texts in `SKSE/Plugins/SNCasual.LICENSE.txt`.

## Mods SNCasual works with

SKSE, Address Library, SexLab Framework, SkyrimNet, SkyrimNet SexLab, Magelight UI, powerofthree's
Papyrus Extender, SexLab Aroused / OSL Aroused, SexLab Eager NPCs and OStim are separate mods by
their own authors. SNCasual calls them at run time and includes none of their files.

## Acknowledgements

SNCasual's design follows Arousal Based Match Maker (ABMM). The relationship-gain falloff follows
SexLab Eager NPCs' formula, and with SLEN installed SNCasual calls SLEN's own function.
