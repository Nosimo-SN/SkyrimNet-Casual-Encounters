Scriptname FNIS Hidden
{Compile-time stub only, never shipped. SexLab's sslSystemConfig calls these; compiling
SNCasual_SexLab.psc pulls them in. The real script comes with FNIS (or Nemesis' FNIS stand-in).}

int Function GetMajor(bool abCheckIfGenerated = false) global
	return 0
EndFunction

int Function VersionCompare(int iCompMajor, int iCompMinor1, int iCompMinor2, bool abCheckIfGenerated = false) global
	return 0
EndFunction

bool Function IsGenerated() global
	return false
EndFunction
