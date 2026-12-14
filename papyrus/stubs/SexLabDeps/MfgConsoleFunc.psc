Scriptname MfgConsoleFunc Hidden
{Compile-time stub only, never shipped. SexLab's own sources call these (sslBaseExpression,
sslBaseVoice, sslSystemConfig), so compiling SNCasual_SexLab.psc pulls them in. The real script
comes with Mfg Fix / Mfg Fix NG.}

bool function SetPhonemeModifier(Actor act, int mode, int id, int value) native global
int function GetPhonemeModifier(Actor act, int mode, int id) native global

bool function ResetPhonemeModifier(Actor act) global
	return SetPhonemeModifier(act, -1, 0, 0)
endfunction
