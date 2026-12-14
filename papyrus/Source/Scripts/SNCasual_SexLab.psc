Scriptname SNCasual_SexLab Hidden
{The only Papyrus in SNCasual. SNCasual.dll picks the actors; this script asks SexLab to
start the scene, because SexLab exposes scene starts only to Papyrus.
Uses only calls that base SexLab Framework and SexLab P+ share.}

; Called by SNCasual.dll after every game load and new game.
Function Init() global
	SexLabFramework SexLab = SexLabUtil.GetAPI()
	if SexLab
		; GenderFaction lives on SexLab's config script, not on SexLabFramework.
		Faction gender = none
		if SexLab.Config
			gender = SexLab.Config.GenderFaction
		endif
		SNCasual_Native.SetSexLabForms(SexLab.AnimatingFaction, gender, true)
		SNCasual_Native.SetSexLabVersion(SexLabUtil.GetVersion())
	else
		SNCasual_Native.SetSexLabForms(none, none, false)
	endif

	; Optional arousal mod. OSL Aroused ships a SexLabAroused.esm stand-in with the same faction.
	; 0x03FC36 = sla_Arousal (verified against OSL Aroused's SexLabAroused.esm).
	Faction arousal = none
	if Game.GetModByName("SexLabAroused.esm") != 255
		arousal = Game.GetFormFromFile(0x0003FC36, "SexLabAroused.esm") as Faction
	endif
	SNCasual_Native.SetArousalFaction(arousal)
EndFunction

; Called by SNCasual.dll. Always answers through SNCasual_Native.OnSceneResult.
Function StartScene(int requestId, Actor[] actors, bool solo, bool preferBed, float bedRadius) global
	SexLabFramework SexLab = SexLabUtil.GetAPI()
	if !SexLab
		SNCasual_Native.OnSceneResult(requestId, -2)
		return
	endif

	int i = 0
	Actor creature = none
	Keyword npcKeyword = Keyword.GetKeyword("ActorTypeNPC")
	while i < actors.Length
		if !actors[i] || SexLab.ValidateActor(actors[i]) < 0
			SNCasual_Native.OnSceneResult(requestId, -3)
			return
		endif
		if npcKeyword && !actors[i].HasKeyword(npcKeyword)
			creature = actors[i]
		endif
		i += 1
	endwhile

	sslBaseAnimation[] anims
	if solo
		anims = SexLab.GetAnimationsByTags(1, "Masturbation", "", true)
		if !anims || anims.Length == 0
			SNCasual_Native.OnSceneResult(requestId, -4)
			return
		endif
	elseif creature
		anims = SexLab.GetCreatureAnimationsByRace(actors.Length, creature.GetRace())
		if !anims || anims.Length == 0
			SNCasual_Native.OnSceneResult(requestId, -4)
			return
		endif
	endif
	; Otherwise anims stays empty and SexLab picks its default, non-aggressive animations.

	Actor[] sorted = SexLab.SortActors(actors)
	ObjectReference center = none
	if preferBed && !solo
		center = SexLab.FindBed(sorted[0], bedRadius)
	endif

	int tid = SexLab.StartSex(sorted, anims, none, center, preferBed, "SNCasual")
	SNCasual_Native.OnSceneResult(requestId, tid)
EndFunction

; Called by SNCasual.dll when "Respect orientation" is on: SexLab's sexuality stat for each actor
; (base SexLab API, also in SexLab P+). Answers through SNCasual_Native.SetSexuality.
Function ReportSexuality(Actor[] actors) global
	SexLabFramework SexLab = SexLabUtil.GetAPI()
	if !SexLab
		return
	endif
	int i = 0
	while i < actors.Length
		if actors[i]
			SNCasual_Native.SetSexuality(actors[i], SexLab.GetSexuality(actors[i]))
		endif
		i += 1
	endwhile
EndFunction
