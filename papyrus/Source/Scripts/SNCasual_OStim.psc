Scriptname SNCasual_OStim Hidden
{Starts an SNCasual scene in OStim Standalone. SNCasual.dll calls this only when OStim.esp is
loaded and OStim is the chosen framework. Always answers through SNCasual_Native.OnSceneResult:
a thread id (0 or more) on success, a negative code on failure, and SNCasual.dll then falls
back to SexLab for that scene when SexLab is installed.}

; -4 = no solo animation installed (OStim alone ships none), -3 = OStim refused one of the actors, -5 = no thread builder, -1 = OStim could not start it.
Function StartScene(int requestId, Actor[] actors, bool solo, bool preferBed) global
	if !OActor.VerifyActors(actors)
		SNCasual_Native.OnSceneResult(requestId, -3)
		return
	endif
	; Left to itself OStim opens a one-actor scene on an idle or a bath, so a solo names its scene.
	string soloScene = ""
	if solo
		soloScene = OLibrary.GetRandomSceneWithAnyActionCSV(actors, "malemasturbation,femalemasturbation")
		if soloScene == ""
			SNCasual_Native.OnSceneResult(requestId, -4)
			return
		endif
	endif
	int builder = OThreadBuilder.Create(actors)
	if builder < 0
		SNCasual_Native.OnSceneResult(requestId, -5)
		return
	endif
	if soloScene != ""
		OThreadBuilder.SetStartingAnimation(builder, soloScene)
	endif
	if !preferBed
		OThreadBuilder.NoFurniture(builder)
	endif
	int tid = OThreadBuilder.Start(builder)
	SNCasual_Native.OnSceneResult(requestId, tid)
EndFunction