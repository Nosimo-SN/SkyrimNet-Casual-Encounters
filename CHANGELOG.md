# Changelog

## 0.9.2-beta (unreleased)

- **SkyrimNet 1.5 ready** (tested against 1.5.0-rc1's files, not yet in game): SNCasual is meant to run on SkyrimNet 1.2 to 1.5 (played on 1.4.2).
  1.5 picks NPC actions in a new way: the reply names an action from a short menu, and a check afterwards decides
  whether it runs. *GoSomewherePrivate* still works there (under Other, with a label SkyrimNet makes from its name), and its
  description now says it is for leaving right now, not for suggesting it. If AI-driven mode would start scenes
  through a SkyrimNet SexLab without version 2 actions (0.37.x), the startup message says scenes may not start
  until it is updated, and suggests Classic. No SkyrimNet 1.5 features are used yet.
- **Planned, after SkyrimNet 1.5's official release:** speaker turns for approaches (SkyrimNet 1.5's turn owners and
  directed events): the cues reach only the speaker, and SNCasual hears whether each line was heard instead of guessing.
- **SexLab is no longer required:** SexLab or OStim is enough. With only OStim, Classic scenes use it whatever
  *Scene framework* says; creatures and *Respect orientation* need SexLab. The startup message now appears only
  when both are missing, or when AI-driven mode has OStim but no OStimNet to start scenes.
- **OStim solos** now open on a masturbation scene (they could start on an idle or a bath). OStim ships none, so
  without an animation pack that adds them solos use SexLab, or are skipped when SexLab is not installed.
- **One approach at a time** (AI-driven): new setting *Max approaches at once*, default 1. A new approach
  starts only after the current one ends in a scene, a "no" or a timeout, so two conversations no longer talk
  over each other in SkyrimNet's queue. Classic scenes and solos are not affected.
- **Quiet bystanders** (AI-driven, optional, off by default): holds SkyrimNet's *speaker strictness* on Strict while
  an approach is talking, so other NPCs interrupt less, and puts your own choice back when it ends. For the flirty
  approach only, or all AI approaches. Your choice is kept in a recovery file, so it also comes back after a crash
  or quitting mid-approach (when a save is next loaded). If Political Engine is installed, the switch goes through
  its shared strictness API (needs a version that has one; with an older one SNCasual leaves the setting alone).
- **Walk check:** six seconds into an approach, if nobody is walking because another mod's package outranks
  SNCasual's, the approach ends at once ("held by <package>", failed-approach reason `held:<package>`) instead
  of waiting out the timeout. No desperation is added.
- **SeverActions home and relax:** NPCs on a SeverActions home, relax or leisure sandbox are walked over at a
  higher package priority and go back to it afterwards (*Include SeverActions NPCs at home or relaxing*, on by
  default). Work, guard, travel, wait, arrest and furniture orders are never overridden.
- **Political Letters** (soft dependency): envoys, delegation guards and anyone on one of its packages are left out.
- **Flirty stall rescue** now only needs the pair itself to be quiet for 30 seconds, not the whole room, and
  counts the quiet from the end of their last line (it counted from the start, so long lines set pushes off early).
- **Arrival:** NPC pairs count as arrived within 280 units. SkyrimNet's walk package stops at 256, so pairs that
  stopped at about 240 used to time out with "did not arrive in time".
- **Poll now** (Debug tab) always shows a popup: what started, or why nothing did.
- **GoSomewherePrivate** (AI-driven, on by default): a SkyrimNet action offered to NPCs in an approach. If the AI
  picks it, everyone walks to a quieter spot nearby (a seated NPC gets up), the one who picked it speaks there,
  and the wait starts over. *AI-driven: NPCs may go somewhere private* and *private spot text* on the AI tab.
  The spot is within 1500 units; the walk is kept going through every line, and if someone is still stuck after
  the private walk timeout plus 30 s, everyone gathers around whoever got closest before the cue is spoken.
  Someone who arrives first may drift or sit down nearby; that no longer holds the others up.
- **Private means out of sight:** private spots (the action and Classic private places) are now picked by how many
  people can see them, with walls and closed doors blocking the view, then a free bed, then how crowded it is.
  A spot more than 2 people can see is never picked. It used to count everyone nearby, even behind a wall.
- **No starting halfway there:** when they set off, both are told they are still walking (*private walk text*), and
  the cue on arrival now says they are there and may begin.
- **Lost cues:** SkyrimNet drops a narration that waits more than 15 seconds behind other talk, so in a busy inn
  the private spot cue and the nudges could vanish unspoken. The private cue now waits for a gap, and any of
  them that gets no line within 20 seconds is sent again (twice at most).
- **The talk package stays on:** SkyrimNet removes TalkToNPC from a speaker (whoever registered it) when their
  line ends, so after one line the initiator wandered back to their own packages. SNCasual now puts it back
  until the approach ends, unless they are mid-line or talking to someone else.
- **SeverActions:** NPCs who are guarding someone or on a journey for SeverActions are left out, so an
  approach does not pull them away. On by default: *Skip SeverActions guards and travelers* under Participants.
- **Flirty approach** (AI-driven, optional, off by default): opens with small talk, then a flirt push a
  quarter through the wait and a proposition three quarters through, with a 4-minute wait. For players who
  want more conversation before a scene. Both pushes are spoken by default, and if the pair goes quiet for
  30 seconds the next push comes early.
- **Private places** (Classic, optional, off by default): NPC-only scenes walk to a free bed or a quieter spot
  first. With a follower, the spot stays close to the player so follower frameworks do not teleport them back.
- **OStimNet** (optional): when its LLM evaluation accepts a scene, an approach waits up to 2 more minutes for
  it to start; a declined evaluation counts as a "no". The log and debug stats name the OStim scene type (sex,
  hug/kiss or dance); any OStim scene with both of them still counts as success.
- **OStim** is no longer marked experimental: players confirmed it works.

## 0.9.1-beta (2026-12-16)

- **Skyrim 1.7.104 support.** SNCasual now reads the new Address Library format that Skyrim 1.7.99
  and newer use. 0.9.0 stopped at startup there with "failed to open address library file".
  SE, AE 1.6.x and VR still use the same DLL.
- Built on CommonLibSSE-NG 20.1.0 (was the older 3.x line). That library is GPL-3.0-or-later, so the
  release DLL is now distributed under the GPL; SNCasual's own source stays MIT.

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
