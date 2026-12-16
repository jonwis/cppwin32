#include <win32/imports.h>

using namespace win32::RoundTrip;

extern "C" int sample_entry()
{
    ROUNDTRIP_STATE state{};
    if (RoundTripInitialize(&state, 4, -100, 100) != 0 ||
        RoundTripApply(&state, ROUNDTRIP_OPERATION::RoundTripAdd, 3) != 0 ||
        RoundTripApply(&state, ROUNDTRIP_OPERATION::RoundTripMultiply, -2) != 0 ||
        state.value != -14 || state.updates != 2)
    {
        return 1;
    }
    if (RoundTripApply(&state, ROUNDTRIP_OPERATION::RoundTripMultiply, 100) != 2 ||
        state.value != -14 || state.updates != 2 ||
        RoundTripApply(&state, static_cast<ROUNDTRIP_OPERATION>(99), 0) != 1 ||
        RoundTripInitialize(&state, 0, 10, -10) != 1 ||
        RoundTripInitialize(nullptr, 0, -1, 1) != 1 ||
        RoundTripApply(nullptr, ROUNDTRIP_OPERATION::RoundTripAdd, 1) != 1)
    {
        return 2;
    }
    if (RoundTripInitialize(&state, 2147483647, -2147483647 - 1, 2147483647) != 0 ||
        RoundTripApply(&state, ROUNDTRIP_OPERATION::RoundTripAdd, 1) != 2 ||
        RoundTripApply(&state, ROUNDTRIP_OPERATION::RoundTripMultiply, 2147483647) != 2 ||
        state.value != 2147483647 || state.updates != 0)
    {
        return 3;
    }
    state.updates = 0xffffffff;
    if (RoundTripApply(&state, ROUNDTRIP_OPERATION::RoundTripAdd, 0) != 3 ||
        state.value != 2147483647 || state.updates != 0xffffffff)
    {
        return 4;
    }
    return 0;
}
