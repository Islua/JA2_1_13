#ifndef _SHADE_MATH_H_
#define _SHADE_MATH_H_

/*
 * shade math.h — pure, dependency-free palette shading primitives extracted
 * from sgp/shading.cpp so they can be unit-tested headless (no DirectDraw/
 * video dependency). shading.cpp builds its shade/brighten tables from
 * these two helpers, so the tested code is the shipped code.
 */

#ifdef __cplusplus
extern "C" {
#endif

/**
 * ShadeComputeLuminance — ITU-R BT.601 luma of a color with integer-truncated
 * per-channel weights (R*299/1000 + G*587/1000 + B*114/1000).
 * Inputs:  red, green, blue channel values (0..255)
 * Outputs: luma value (0..254; max is 254 due to per-term truncation)
 */
UINT32 ShadeComputeLuminance( UINT8 red, UINT8 green, UINT8 blue );

/**
 * ShadeScaleChannel — scale one channel by a 0..255+ brightness factor and
 * clamp: min(scale * channel / 255, 255). Factors above 255 brighten
 * (saturating at 255), factors below darken proportionally.
 * Inputs:  channel (0..255), scale (0..65535, 255 == identity)
 * Outputs: clamped scaled channel (0..255)
 */
UINT8 ShadeScaleChannel( UINT8 channel, UINT16 scale );

#ifdef __cplusplus
}
#endif

#endif