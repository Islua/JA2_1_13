// Tests for sgp/shade math.cpp — pure palette shading primitives extracted
// from sgp/shading.cpp (mono luma + per-channel brightness scaling).
// The shipped ShadesCalculateTables() path uses these exact helpers, so the
// arithmetic pinned here is the arithmetic the renderer runs.

#include <gtest/gtest.h>

#include "types.h"
#include "shade math.h"

TEST(ShadeMathTest, LuminanceEndPoints)
{
    EXPECT_EQ(ShadeComputeLuminance(0, 0, 0), 0u);
    // Per-term integer truncation: 255*299/1000=76, 255*587/1000=149,
    // 255*114/1000=29 → white maps to 254, not 255.
    EXPECT_EQ(ShadeComputeLuminance(255, 255, 255), 254u);
}

TEST(ShadeMathTest, LuminanceChannelWeights)
{
    // BT.601 ordering: green dominates, red middle, blue lightest.
    EXPECT_EQ(ShadeComputeLuminance(255, 0, 0), 76u);
    EXPECT_EQ(ShadeComputeLuminance(0, 255, 0), 149u);
    EXPECT_EQ(ShadeComputeLuminance(0, 0, 255), 29u);
    EXPECT_LT(ShadeComputeLuminance(0, 0, 255), ShadeComputeLuminance(255, 0, 0));
    EXPECT_LT(ShadeComputeLuminance(255, 0, 0), ShadeComputeLuminance(0, 255, 0));
}

TEST(ShadeMathTest, LuminanceIsLinearInEachChannel)
{
    // Luma scales linearly with a channel before the integer division rounds.
    EXPECT_EQ(ShadeComputeLuminance(128, 0, 0), 128u * 299 / 1000);
    EXPECT_EQ(ShadeComputeLuminance(0, 64, 0), 64u * 587 / 1000);
    EXPECT_LE(ShadeComputeLuminance(85, 85, 85), 254u);
}

TEST(ShadeMathTest, ScaleChannelIdentityAndBlack)
{
    EXPECT_EQ(ShadeScaleChannel(255, 255), 255); // identity, no clamping needed
    EXPECT_EQ(ShadeScaleChannel(0, 255), 0);
    EXPECT_EQ(ShadeScaleChannel(200, 0), 0);
    EXPECT_EQ(ShadeScaleChannel(200, 254), (200 * 254) / 255); // 199.2 → 199
}

TEST(ShadeMathTest, ScaleChannelDarkensProportionally)
{
    // Darkening tables in ShadesCalculateTables use 195, 105, 45 ... 0.
    EXPECT_EQ(ShadeScaleChannel(255, 195), 195); // 195*255/255
    EXPECT_EQ(ShadeScaleChannel(200, 195), 152); // 39000/255 = 152.9 → 152
    EXPECT_EQ(ShadeScaleChannel(100, 45), 17);   // 4500/255 = 17.6 → 17
    EXPECT_EQ(ShadeScaleChannel(255, 0), 0);     // full black table entry
}

TEST(ShadeMathTest, ScaleChannelBrightensSaturatingAt255)
{
    // Brighten tables use factors up to 293 (>255): results clamp to 255.
    EXPECT_EQ(ShadeScaleChannel(255, 293), 255);
    EXPECT_EQ(ShadeScaleChannel(222, 293), 255); // 65046/255 = 255.08 → clamped
    // Just below saturation: 200*130/255 = 101.9 → 101
    EXPECT_EQ(ShadeScaleChannel(200, 130), 101);
}

TEST(ShadeMathTest, ScaleChannelNeverOverflowsUINT8Range)
{
    // Worst case: scale 65535 * channel 255 must clamp, never wrap.
    for (UINT16 channel = 1; channel <= 255; channel += 17)
    {
        UINT8 out = ShadeScaleChannel(static_cast<UINT8>(channel), 65535);
        EXPECT_EQ(out, 255);
    }
    EXPECT_EQ(ShadeScaleChannel(0, 65535), 0); // black stays black
}

TEST(ShadeMathTest, ScaleChannelIsMonotonic)
{
    // Brightness ordering must be preserved for gradient-like palettes.
    UINT8 prev = 0;
    for (UINT32 c = 0; c <= 255; ++c)
    {
        UINT8 out = ShadeScaleChannel(static_cast<UINT8>(c), 165);
        EXPECT_GE(out, prev);
        prev = out;
    }
}