#define CPPWIN32_C99_API __declspec(dllexport)
#include <win32/imports.h>

int32_t __stdcall RoundTripInitialize(
    ROUNDTRIP_STATE* state, int32_t initial, int32_t minimum, int32_t maximum)
{
    if (!state || minimum > maximum || initial < minimum || initial > maximum)
    {
        return 1;
    }

    state->value = initial;
    state->minimum = minimum;
    state->maximum = maximum;
    state->updates = 0;
    return 0;
}

int32_t __stdcall RoundTripApply(
    ROUNDTRIP_STATE* state, ROUNDTRIP_OPERATION operation, int32_t operand)
{
    int64_t result;
    if (!state || state->minimum > state->maximum ||
        state->value < state->minimum || state->value > state->maximum)
    {
        return 1;
    }

    switch (operation)
    {
    case RoundTripAdd:
        result = (int64_t)state->value + operand;
        break;
    case RoundTripMultiply:
        result = (int64_t)state->value * operand;
        break;
    default:
        return 1;
    }

    if (result < state->minimum || result > state->maximum)
    {
        return 2;
    }
    if (state->updates == UINT32_MAX)
    {
        return 3;
    }

    state->value = (int32_t)result;
    ++state->updates;
    return 0;
}
