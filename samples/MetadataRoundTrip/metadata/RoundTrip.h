#pragma once

#include <stdint.h>
#include <sal.h>

typedef enum ROUNDTRIP_OPERATION
{
    RoundTripAdd = 1,
    RoundTripMultiply = 2
} ROUNDTRIP_OPERATION;

typedef struct ROUNDTRIP_STATE
{
    int32_t value;
    int32_t minimum;
    int32_t maximum;
    uint32_t updates;
} ROUNDTRIP_STATE;

#ifdef __cplusplus
extern "C" {
#endif

int32_t __stdcall RoundTripInitialize(
    _Out_ ROUNDTRIP_STATE* state,
    int32_t initial,
    int32_t minimum,
    int32_t maximum);

int32_t __stdcall RoundTripApply(
    _Inout_ ROUNDTRIP_STATE* state,
    ROUNDTRIP_OPERATION operation,
    int32_t operand);

#ifdef __cplusplus
}
#endif
