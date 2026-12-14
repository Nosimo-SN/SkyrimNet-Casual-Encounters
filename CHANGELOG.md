# Changelog

## 0.9.0-beta (2026-12-14)

First public beta.

- **Two modes.** AI-driven (default, needs SkyrimNet): the initiator walks over, both learn the other
  is interested, and SkyrimNet / SkyrimNet SexLab decide whether a scene follows. Classic: SNCasual
  starts the scene itself in SexLab (or, experimental, OStim) and tells SkyrimNet about it.
- **Approach tracking.** Waits up to *AI-driven: wait for a scene*, longer while the pair is still
  talking or SkyrimNet SexLab is setting up a scene; optional halfway nudge.
- **Desperation.** Classic builds it over time; AI-driven builds it from rejections. At the
  limit an NPC goes solo, with its own cap and an editable SkyrimNet note (separate text after
  rejections).
- **Groups** up to *Max participants* (AI-driven groups stop at three).
- **Mod events** `SNCasual_pair`, `_approach`, `_scene`, `_approachsuccess` and `_failedapproach`
  with reasons `refused`, `scene_failed`, `never_spoke`, `timeout`, `interrupted` and `other`;
  SexLab hook `SNCasual` for the scenes SNCasual starts.
- **Pauses:** children nearby, combat, a 60 s settle-in delay after entering a new place,
  time-of-day window, location blacklist (temples and jails by default, optional castles and
  palaces, inns, towns), with a one-time notice when you are in a skipped place.
- **Filters:** marriages, orientation (SexLab sexuality), sleeping and quest-busy NPCs, bards,
  races, factions, creatures, followers, the exclusion API and the `SNCasual_Exclude` keyword.
- **Relationships:** partners may grow closer; uses SexLab Eager NPCs when installed.
- **Settings** on one Magelight UI page, saved per save game; named profiles with Load, Save and
  Delete, and a `Default` profile for new games.
- Renamed from the test tag SNCE: save data and profiles carry over; event names changed to
  `SNCasual_*`.

Known limits: OStim support is untested, VR is untested, SexLab P+ is untested.
