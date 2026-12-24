# SNCasual: SkyrimNet Casual Encounters

> **Adults only.** This is an adult mod for Skyrim. It only ever involves adult NPCs: children are
> never participants, and nothing starts while a child is nearby.

**Version 0.9.1-beta.** An SKSE plugin for Skyrim SE and AE (one DLL) in the spirit of Arousal
Based Match Maker: aroused adult NPCs nearby pair up, and either SNCasual starts the scene or
SkyrimNet decides whether one happens. Every setting lives on one Magelight UI page; there is
no MCM and no ESP.

- **SexLab** is the tested path.
- **OStim** support is confirmed working by players (see below).
- **VR** is **untested**: the DLL is built for VR too, but whether Magelight UI and its pages work
  in VR is unknown.

See [CHANGELOG.md](CHANGELOG.md) for what is new. Please report problems on the
[Issues](../../issues) page with `SKSE/SNCasual.log` (set *Log level* to Debug first).

## Installing

Download `SNCasual-0.9.1-beta.zip` from [Releases](../../releases) and install it with Mod
Organizer 2 or Vortex like any other mod (the archive's root is the `Data` folder). It contains:

```
SKSE/Plugins/SNCasual.dll
SKSE/Plugins/SNCasual.LICENSE.txt
Scripts/SNCasual_Native.pex, SNCasual_SexLab.pex, SNCasual_OStim.pex
Source/Scripts/SNCasual_*.psc
Magelight/SNCasual/...        the settings page, popups and consent box
```

No ESP, so it takes no plugin slot and load order does not matter. Open the settings from
Magelight UI's launcher (or set *Open settings hotkey* on the General tab).

## Requirements

| Mod | Why |
| --- | --- |
| SKSE + Address Library for SKSE Plugins | The DLL. Use the builds made for your game version. Skyrim 1.7.104 needs SNCasual 0.9.1 or newer and an Address Library release that includes `versionlib-1-7-104-0.bin` |
| SexLab Framework 1.62 or newer (SexLab P+ should work, untested) **or** OStim Standalone 7 or newer | Starts the scenes. One of them is enough; with both, pick under *Scene framework*. See [OStim](#ostim) for what needs SexLab |
| Magelight UI 1.11.0 or newer | The settings page, popups and the consent box |
| SkyrimNet (C++ API v11 or newer; played on 1.4.2, ready for 1.5) | AI-driven mode and SkyrimNet events. Without it, Classic still works |
| powerofthree's Papyrus Extender | The AI-driven walk-over (SkyrimNet already needs it) |
| SkyrimNet SexLab | Recommended: narrates scenes, and in AI-driven mode its sex action starts them. On SkyrimNet 1.5, see [SkyrimNet 1.5](#skyrimnet-15) |
| SexLab Aroused or OSL Aroused | Optional. Read when found; otherwise SNCasual's built-in arousal is used |
| SexLab Eager NPCs (SLEN) | Optional. When found, scenes with you use SLEN's relationship roll and message |
| OStimNet | Needed for OStim scenes in AI-driven mode |

About 10 seconds after a save loads, SNCasual checks for SexLab or OStim, SkyrimNet and Magelight UI. If one is
missing or too old it shows one message box per session and writes the details to `SNCasual.log`.

## How it works

Every polling interval SNCasual looks at the actors near you. Aroused adults that pass every filter
roll the chance per poll (higher for people who like each other); a winner picks the partner it
likes best, then the most aroused, then the nearest.

**Classic mode** (General tab; the fallback when SkyrimNet is missing or too old): SNCasual starts the scene itself, in SexLab or OStim,
and tells SkyrimNet about it so the pair remember it. If you are in the pair and *Ask me first*
is on (the default), a Yes/No box comes up first and the game pauses until you answer. *No*
makes those NPCs rest as after a refusal. If SNCasual's own box cannot be shown, the vanilla message
box asks instead.

**AI-driven mode** (the default; needs SkyrimNet): the initiator walks over (a pair of NPCs walk toward each other), both learn
that the other is aroused, and the initiator is prompted to speak. SkyrimNet and SkyrimNet SexLab
decide whether a scene follows; SNCasual watches for 3 minutes (*AI-driven: wait for a scene*), longer while they are still talking (up to twice that), and as long as SkyrimNet SexLab is setting up a scene for them. Halfway
through, if they are talking but nothing has started, both get a nudge that it is time to make a
move: a quiet event by default, or narration the initiator speaks to with *Nudge as narration*
(*AI-driven: nudge text*; empty turns it off). SkyrimNet SexLab's own "ask before a scene
starts" option covers your consent in this mode.

**Flirty approach** (*AI-driven: flirty approach*, off by default): for more conversation before sex.
The initiator opens with small talk instead, the wait is 4 minutes (*AI-driven: flirty wait for a scene*),
and there are two nudges instead of one: a flirt a quarter of the way through and a clear proposition three quarters through, both spoken
(narration) by default. Each has its own text and narration switch on the AI tab. If the pair goes
quiet for 30 seconds while a push is still to come, it comes early, spoken, so a stalled or
interrupted conversation picks up again.

**Quiet bystanders** (*AI-driven: quiet bystanders while they talk*, off by default): holds SkyrimNet's speaker
strictness on Strict from the opening line until the approach ends, then restores your own choice. It is a
SkyrimNet-wide setting, so followers chime in less with you too while it is on; NPCs you talk to still answer. It
does not stop conversations SkyrimNet's GameMaster starts. SkyrimNet saves the setting, so SNCasual keeps your
choice in `PoliticalEngine-speaker-restore.ini` next to the SKSE logs and restores it on the next load after a
crash. The file is shared with Political Engine (optional), which does the switching for both mods when installed.

**Private places** (*Classic: go somewhere private*, Location tab, off by default): before a Classic
NPC-only scene, the NPCs walk to a spot fewer people can see (at most 2; walls and closed doors block the view), a free
bed if there is one, and the scene starts there. It uses SkyrimNet's walk package, so it needs SkyrimNet. With a
follower in the group the spot stays within 1500 units of you (*private place radius with a follower*), so
follower frameworks that teleport companions back at around 2000 units leave them alone. If nowhere
like that is close, someone is seated, or the walk takes over a minute, the scene starts where they are.

**Groups**: *Max participants* above 2 lets a pairing grow. Each extra member who qualifies joins
on a *Group chance* roll. Everyone in a group must like and see each other. AI-driven groups stop
at three (the most SkyrimNet SexLab's actions take); the initiator and the third walk to the partner.

**Desperation**: Classic builds it over time while an aroused NPC goes unpaired; at the maximum
they go solo. AI-driven builds it from rejections: each "no" makes the initiator keener (higher
chance, first in line, one rank less picky near the end) and keeps that pair apart for a while;
after enough rejections they go solo. Solo scenes have their own cap (*Max solo scenes at once*,
default 1). The NPC who goes solo learns why through SkyrimNet (*Solo: scene text*, or *Solo after
rejections* when they were turned down first), so they remember it.

**When nothing starts**: while a child is within the scan radius (an approach still walking is
called off), while you or anyone near you is in combat (*Pause during combat*; sneaking never
pauses it), for the first minute after you enter a new interior or location (*Settle-in delay*, so
no trail of encounters is left behind you while travelling), outside the optional time-of-day window (it may run past midnight), and in places on
the *Location blacklist* (temples and jails by default; *Skip castles and palaces* on the Location tab adds
palaces and Jarls' keeps; *Add current location* adds
where you stand). Children are never participants, whatever any setting says.

**Filters** worth knowing: *Respect marriages* (married NPCs pair only with their spouse; only
vanilla marriages are detected, so polygamy mods for the player may not be) and *Respect
orientation* (SexLab's sexuality stat; OStim has no equivalent, so SexLab's is used for OStim
scenes too). *Experiment when desperate* lets a very desperate NPC pair outside their orientation.

## Settings and profiles

| Tab | What it holds |
| --- | --- |
| General | On/off, mode (AI-driven or Classic), scene framework, arousal source, polling interval, cooldowns, scene caps, settle-in delay, combat pause, time-of-day window, hotkeys |
| Arousal | Minimum NPC and player arousal, chance per poll, "driven crazy" while you are in a scene, Classic desperation, built-in arousal rates |
| Participants | Group size and chance, player and followers, *Ask me first*, elders, relationship rank, line of sight, quest-busy NPCs, bards, SeverActions guards and travelers |
| Relationships | Whether partners grow closer (to you and to each other), SLEN, notifications |
| Filters | Gender rules, essential NPCs, races, factions, marriages, orientation, creatures, children |
| Location | Scan radius, beds, bystanders, Classic private places, location blacklist and the town / inn / castle switches |
| AI (SkyrimNet) | Every text sent to SkyrimNet (editable; empty turns a note off), approach timing, nudges, rejections and AI-driven desperation, prompt budget |
| Effects | SexLab voice for desperation, notifications, the scene popup |
| Debug | Log level |
| Profiles | Named settings files |

Settings are saved in each save game, like an MCM. The Profiles tab saves named copies to
`Documents/My Games/Skyrim Special Edition/SKSE/SNCasual/Profiles/`.

- **Save a profile named `Default`** to have it loaded automatically for new games and for saves
  that have no SNCasual settings yet. Saves that already have SNCasual settings keep their own.
- Each saved profile has **Load**, **Save** (writes the current settings over it, no retyping) and **Delete**.
- **Restore built-in defaults** always loads SNCasual's original values, never the Default profile.

Log level (Debug tab), written to `SKSE/SNCasual.log`: Errors, Warnings, Info (default: one line per
poll, every scene, approach and consent answer), Debug (also chance and group rolls, rule
decisions and mod events), Trace (also why each nearby actor was left out).

## For other mods and SkyrimNet triggers

### Mod events

SNCasual sends SKSE mod events. `strArg` holds the actors' names ("Belrand and Lydia"); for failed
approaches it ends with `|reason`. `numArg` is the number of actors, and the sender is the
initiator.

| Event | When | `strArg` |
| --- | --- | --- |
| `SNCasual_pair` | SNCasual matched a pair or group (both modes; in Classic before the consent box) | names |
| `SNCasual_approach` | AI-driven: the walk-over starts | names |
| `SNCasual_scene` | Classic only: the scene started (AI-driven scenes belong to SkyrimNet SexLab) | names, `names\|solo` for solos |
| `SNCasual_approachsuccess` | AI-driven: an approach led to a scene (SNCasual saw it start) | names of everyone in the scene |
| `SNCasual_failedapproach` | AI-driven: an approach ended without a scene | `names\|reason` |

SexLab adds its own hook events for the scenes SNCasual starts itself (Classic mode and solos; hook name `SNCasual`): `AnimationStarting_SNCasual`, `AnimationStart_SNCasual`, `StageStart_SNCasual`, `AnimationEnd_SNCasual` and so on, with the SexLab thread number in `strArg`. Scenes from AI-driven approaches are started by SkyrimNet SexLab with its own hook.

Reasons: `refused` (prompted, spoke, no scene followed), `scene_failed` (SkyrimNet SexLab picked a sex action and claimed the actors, but no scene started; no desperation is added), `never_spoke` (never got a line in),
`timeout` (did not arrive in time), `interrupted` (combat, a child came near, someone left or
joined another scene), `held:<package>` (another mod's AI package kept the initiator from walking over; names the package), `other` (no AI budget, SkyrimNet refused the prompt).

Papyrus:

```papyrus
RegisterForModEvent("SNCasual_failedapproach", "OnSNCasualFailed")
Event OnSNCasualFailed(string eventName, string strArg, float numArg, Form sender)
    ; strArg = "Belrand and Lydia|refused", sender = Belrand
EndEvent
```

#### Making a SkyrimNet trigger from these events

No programming needed; it is all in the SkyrimNet UI.

1. Play until the event happens once, then open SkyrimNet's event monitor. SNCasual's events show
   up as type `mod_event`, for example:
   ```json
   { "eventType": "mod_event",
     "extraData": { "event_name": "SNCasual_approachsuccess", "num_arg": 2, "str_arg": "Genevieve and Saga" } }
   ```
2. Create a custom trigger with event type `mod_event` and the condition `event_name` equals the
   event you want, such as `SNCasual_failedapproach`. Narrow it further with `str_arg`, for
   example "ends with `|refused`".
3. In the trigger's response, `{{ event_json.str_arg }}` is the names (and reason) and
   `{{ originator }}` is the initiator. (The events are confirmed in the monitor; a full trigger
   built on them has not been tested end to end yet.)

SexLab's `AnimationStart_SNCasual` and `AnimationEnd_SNCasual` appear the same way, sent by the
SexLab thread.

### Keeping actors out

No ESP needed:

- Papyrus: `SNCasual_Native.SetExcluded(akActor, true)` (and `false` to allow again);
  `SNCasual_Native.IsExcluded(akActor)`. Saved with the game.
- Keyword: give the actor a keyword with the editor ID `SNCasual_Exclude`. SPID can create it and hand
  it out, for example `Keyword = SNCasual_Exclude|ActorTypeNPC|MyFaction`.
  The old name `SNCE_Exclude` still works.

## OStim

With *Scene framework* set to OStim (or Auto), Classic mode starts scenes through OStim's thread
builder. Groups with a creature always use SexLab, and if OStim cannot start a scene SNCasual tries
SexLab. OStim scenes count as busy in both modes. Players have confirmed it works; please report problems.

**Without SexLab**, OStim is used whatever *Scene framework* says. Creatures are left out, *Respect
orientation* has no effect (its stat comes from SexLab; *Skip same sex* still works), and solo scenes
need an OStim animation pack with masturbation scenes, because OStim itself ships none. AI-driven mode needs
OStimNet to start scenes; without it, use Classic.

With **OStimNet** in AI-driven mode, any OStim scene with both of them counts as success, a hug, kiss or
dance included (the log names the type). When OStimNet's LLM evaluation accepts a scene, SNCasual waits
up to 2 more minutes for it to start; a declined evaluation counts as a "no".

## SkyrimNet 1.5

SNCasual is ready for SkyrimNet 1.5 (checked against 1.5.0-rc1's files, not yet in game; played on 1.4.2). It uses no 1.5 features yet.

SkyrimNet 1.5 picks NPC actions in a new way: the reply names one from a short menu of labels, and a check afterwards
decides whether it runs. In AI-driven mode the scene itself is started by another mod's action, so on 1.5 it also needs
that mod to support the new format:

- **SexLab:** SkyrimNet SexLab. 0.37.11 (the version checked) uses only the old format, so on 1.5 NPCs may agree and
  talk but never start the scene. Use a SkyrimNet SexLab version made for SkyrimNet 1.5 when one is out.
- **OStim:** OStimNet. 2.12.0 (released 2026-12-24) also uses only the old format. Check its page for a version made
  for 1.5.

Until then, use Classic mode on SkyrimNet 1.5, or stay on SkyrimNet 1.4.x for AI-driven mode. Classic starts scenes
through SexLab or OStim directly and doesn't depend on either mod. *GoSomewherePrivate* is SNCasual's own action and
still works on 1.5: it's listed under Other there.

## Renamed from SNCE

Test builds up to 0.9.0 used the tag SNCE (easily confused with the script extender). Settings, bonds,
desperation and exclusions in your save carry over. Profiles are copied from `SKSE/SNCE/Profiles/`
the first time the new folder is made. Mod events are now `SNCasual_*`, so SkyrimNet triggers or
scripts listening for `SNCE_*` need the new names. The old `SNCE_*` scripts no longer exist; a save
that mentions them only logs a harmless warning (ReSaver can clean them out).

## Uninstalling

Turn the mod off (General tab, or the toggle hotkey), let running scenes and approaches end, save,
then remove the mod. SNCasual has no ESP; its data lives in the SKSE co-save and is ignored once the
DLL is gone. SkyrimNet's walk-over packages are not saved, and any left from an approach in flight
are cleared when SNCasual loads such a save.

## What is where

```
src/                    SNCasual.dll (CommonLibSSE-NG)
  main.cpp              SKSE entry, message hooks
  Core.*                1 s ticker; poll, solo check, scene tracking, approaches, consent, hooks
  Scanner.*             who is eligible right now (participant, filter and state rules, pauses)
  Matcher.*             chance rolls, partner choice, gender, marriage and orientation rules
  Rules.*               exclusion API, marriages, SexLab sexuality cache, location blacklist
  Arousal.*             built-in arousal model, or the arousal mod's faction rank
  Relationships.*       relationship gains after scenes, SNCasual bonds
  SexLabBridge.*        reads SexLab and OStim factions natively; asks Papyrus to start scenes
  SkyrimNet.*           SkyrimNet C++ API (events, prompts, busy state) and the walk-over
  ConfigUI.*            Magelight pages: settings, popups, consent box
  Hotkeys.*             optional open-settings and toggle-mod keys (unset by default)
  Persistence.*         SKSE co-save
  Profiles.*            named settings files; "Default" applies to new games
  Papyrus.*             natives for SNCasual_Native.psc
papyrus/Source/Scripts  SNCasual_SexLab.psc, SNCasual_OStim.psc, SNCasual_Native.psc
papyrus/stubs           compile-time stubs, never shipped (OStim; MfgConsoleFunc, NiOverride, FNIS)
Data/Magelight/SNCasual     manifest.json, settings page, popup and consent views, icon
extern/                 MagelightUI_API.h (MIT, Severause), SkyrimNet public API headers
tools/                  build.ps1, compile-papyrus.ps1, package.ps1, deploy.ps1
```

## Build (Windows)

1. Visual Studio 2022 with "Desktop development with C++" (CMake and Ninja come with it), Git,
   and vcpkg (`VCPKG_ROOT` set, or `..\vcpkg` next to this folder).
2. `powershell -File tools\build.ps1` configures and builds `build\release\SNCasual.dll`
   (it also downloads and compiles CommonLibSSE-NG, so the first build takes a while).
3. Compile the scripts. Only the vanilla, SKSE and SexLab script sources are needed; the stubs in
   `papyrus\stubs` stand in for OStim and for what SexLab's own sources call:
   ```
   powershell -File tools\compile-papyrus.ps1 -Compiler "<Skyrim>\Papyrus Compiler\PapyrusCompiler.exe" -Imports "<SKSE Scripts\Source>,<SexLab scripts\Source>,<vanilla Data\Source\Scripts>"
   ```
   List SKSE's sources before the vanilla ones.
4. `powershell -File tools\package.ps1 [-Version 0.9.1-beta] [-NoPdb]` builds `dist\Data` and
   `dist\SNCasual-<version>.zip` (it also replaces the user and computer name the compiler writes
   into each `.pex`).
5. `tools\deploy.ps1 -ModDir <MO2 mod folder>` copies it into a mod folder (backs up first,
   refuses while the game runs). Put the folder on the first line of `deploy.local.txt` (not
   tracked by git) to leave out `-ModDir`.

The build uses the static CRT (`/MT`) to match SkyrimNet, whose C++ API passes `std::string`
across DLLs.

## License

SNCasual's source is under the [MIT License](LICENSE). The release DLL also contains CommonLibSSE-NG,
which is GPL-3.0-or-later, so the DLL as a whole is distributed under the GPL. The bundled
SkyrimNet and Magelight UI API headers are MIT licensed by their authors; see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for them,
the compile-time stubs and the build-time libraries.
