Scriptname SNCasual_Native Hidden
{Native functions implemented in SKSE/Plugins/SNCasual.dll.}

; Answer to a StartScene request: the SexLab thread id, or a negative code.
;   -1  SexLab refused to start the scene
;   -2  SexLab framework not found
;   -3  an actor failed SexLab's ValidateActor
;   -4  no animations for this group
Function OnSceneResult(int requestId, int threadId) global native

; SexLab's factions, handed over once per game load by SNCasual_SexLab.Init().
Function SetSexLabForms(Faction animating, Faction gender, bool sexlabFound) global native

; SexLab Aroused / OSL Aroused arousal faction (None when not installed).
Function SetArousalFaction(Faction arousal) global native

string Function GetVersion() global native

; Opens the SNCasual settings page (same as its card in Magelight's mod list).
Function OpenSettings() global native

; SexLab's version (SexLabUtil.GetVersion()), handed over by SNCasual_SexLab.Init() for the load-time check.
Function SetSexLabVersion(int version) global native

; SexLab's sexuality stat for an actor (1 = gay .. 100 = straight), answered by SNCasual_SexLab.ReportSexuality.
Function SetSexuality(Actor akActor, int sexuality) global native

; ---- For other mods: keep an actor out of SNCasual's encounters (saved with the game).
; SNCasual_Native.SetExcluded(akActor, true) to exclude, false to allow again. No ESP needed;
; the keyword "SNCasual_Exclude" on an actor (for example handed out by SPID) works the same way.
Function SetExcluded(Actor akActor, bool excluded) global native
bool Function IsExcluded(Actor akActor) global native
