#define wmain legacy_voice_login_entry
#include "../tools/voice_login.cpp"
#undef wmain

int wmain() {
	std::fprintf(stderr, "Account setup is disabled in this development package until packaged/external credential visibility and isolation are verified.\n");
	return 5;
}
