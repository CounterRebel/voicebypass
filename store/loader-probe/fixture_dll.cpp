#include <windows.h>

#ifndef FIXTURE_VALUE
#error FIXTURE_VALUE is required
#endif

extern "C" __declspec(dllexport) int fixture_value() {
	return FIXTURE_VALUE;
}
