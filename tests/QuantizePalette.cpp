// Tests for Utils/Quantize.cpp (octree color quantizer) and
// Utils/Quantize Wrap.cpp (palette mapping wrapper).
//
// Both units are pure algorithms on heap-allocated data — no DirectDraw or
// GDI. Byte-order convention pinned here (it involves two canceling swaps):
//   - ProcessImage reads source pixels as BGR: byte0→"b", byte1→g, byte2→r
//   - GetColorTable casts SGPPaletteEntry* to RGBQUAD*, so in memory the
//     entry ends up as peRed = mean(source byte0), peGreen = byte1,
//     peBlue = byte2.
//   - MapPalette compares pixel byte0 against peRed.
// Net effect: an image written as (a,b,c) triplets yields a palette whose
// SGPPaletteEntry fields hold the per-byte means in order, and pixels map
// to the nearest entry under that per-byte comparison.

#include <gtest/gtest.h>

#include <windows.h>
#include <vector>

#include "types.h"
#include "Quantize.h"
#include "himage.h"
#include "Quantize Wrap.h"

// ---------------------------------------------------------------------------
// CQuantizer: construction, counting and reduction
// ---------------------------------------------------------------------------

TEST(QuantizerTest, EmptyImageHasNoColors)
{
    CQuantizer q(255, 6);
    EXPECT_TRUE(q.ProcessImage(nullptr, 0, 0));
    EXPECT_EQ(q.GetColorCount(), 0u);
}

TEST(QuantizerTest, SolidColorYieldsSinglePaletteEntry)
{
    // One color repeating: one leaf, palette entry = the color itself.
    const int kW = 4, kH = 3;
    std::vector<UINT8> src(static_cast<size_t>(kW) * kH * 3, 0);
    for (int p = 0; p < kW * kH; ++p)
    {
        src[p * 3 + 0] = 10;
        src[p * 3 + 1] = 20;
        src[p * 3 + 2] = 30;
    }

    CQuantizer q(255, 6);
    ASSERT_TRUE(q.ProcessImage(src.data(), kW, kH));
    EXPECT_EQ(q.GetColorCount(), 1u);

    RGBQUAD table[256];
    memset(table, 0, sizeof(table));
    q.GetColorTable(table);
    // Tree stores byte-indexed means; RGBQUAD view has rgbRed = mean of
    // source byte0 (see file header note).
    EXPECT_EQ(table[0].rgbBlue, 10);
    EXPECT_EQ(table[0].rgbGreen, 20);
    EXPECT_EQ(table[0].rgbRed, 30);
    EXPECT_EQ(table[0].rgbReserved, 0);
}

TEST(QuantizerTest, LeafCountNeverExceedsMaxColors)
{
    // 64 distinct colors squeezed into an 8-color budget.
    std::vector<UINT8> src;
    for (int i = 0; i < 64; ++i)
    {
        src.push_back(static_cast<UINT8>(i * 3));
        src.push_back(static_cast<UINT8>(255 - i * 3));
        src.push_back(static_cast<UINT8>((i * 7) & 0xFF));
    }

    CQuantizer q(8, 6);
    ASSERT_TRUE(q.ProcessImage(src.data(), 64, 1));
    EXPECT_LE(q.GetColorCount(), 8u);
    EXPECT_GT(q.GetColorCount(), 0u);
}

TEST(QuantizerTest, MaxColorsOneMergesEverythingIntoOneMeanColor)
{
    // Two very different colors, budget of 1: reduction must fold both into
    // a single leaf whose mean is the average of all pixels.
    std::vector<UINT8> src = {
        0,   0,   0,   // black-ish
        255, 255, 255, // white-ish
    };

    CQuantizer q(1, 6);
    ASSERT_TRUE(q.ProcessImage(src.data(), 2, 1));
    EXPECT_EQ(q.GetColorCount(), 1u);

    RGBQUAD table[256];
    memset(table, 0, sizeof(table));
    q.GetColorTable(table);
    EXPECT_EQ(table[0].rgbBlue, 127); // (0 + 255) / 2
    EXPECT_EQ(table[0].rgbGreen, 127);
    EXPECT_EQ(table[0].rgbRed, 127);
}

// ---------------------------------------------------------------------------
// MapPalette: nearest-color mapping
// ---------------------------------------------------------------------------

class MapPaletteTest : public ::testing::Test
{
protected:
    // Pixel bytes are compared against peRed/peGreen/peBlue by index order,
    // so build palette entries directly with those meanings.
    static SGPPaletteEntry MakeEntry(UINT8 r, UINT8 g, UINT8 b)
    {
        SGPPaletteEntry e;
        e.peRed = r;
        e.peGreen = g;
        e.peBlue = b;
        e.peFlags = 0;
        return e;
    }
};

TEST_F(MapPaletteTest, ExactMatchSelectsThatIndex)
{
    SGPPaletteEntry pal[4];
    pal[0] = MakeEntry(255, 0, 0);
    pal[1] = MakeEntry(0, 255, 0);
    pal[2] = MakeEntry(0, 0, 255);

    UINT8 src[6] = {255, 0, 0, 0, 0, 255};
    UINT8 dest[3];
    MapPalette(dest, src, 2, 1, 3, pal);

    EXPECT_EQ(dest[0], 0);
    EXPECT_EQ(dest[1], 2);
}

TEST_F(MapPaletteTest, NearestColorWinsOverEarlierIndex)
{
    // Palette: pure red then dark orange. A near-red pixel must map to
    // index 0 despite index 1 coming later; a pixel midway toward orange
    // must pick index... (200,0,0) is closer to red (dist^2 = 55^2) than
    // to orange (100^2 + ...).
    SGPPaletteEntry pal[2];
    pal[0] = MakeEntry(255, 0, 0);
    pal[1] = MakeEntry(100, 60, 0);

    UINT8 src[3] = {200, 0, 0};
    UINT8 dest[1];
    MapPalette(dest, src, 1, 1, 2, pal);
    EXPECT_EQ(dest[0], 0);

    UINT8 src2[3] = {150, 0, 0}; // closer to (100,60,0): d^2 = 50^2+60^2 = 6100 < 105^2
    MapPalette(dest, src2, 1, 1, 2, pal);
    EXPECT_EQ(dest[0], 1);
}

TEST_F(MapPaletteTest, TieKeepsLowestIndex)
{
    // Equidistant palette entries: strict '<' comparison must keep index 0.
    SGPPaletteEntry pal[2];
    pal[0] = MakeEntry(0, 0, 0);
    pal[1] = MakeEntry(255, 255, 255);

    UINT8 src[3] = {127, 128, 127}; // ~halfway; ties impossible exactly here,
    UINT8 dest[1];                  // so use a true tie below instead.
    pal[1] = MakeEntry(200, 0, 0);  // pixel 100: dist 100^2 to both
    UINT8 srcTie[3] = {100, 0, 0};
    MapPalette(dest, srcTie, 1, 1, 2, pal);
    EXPECT_EQ(dest[0], 0);
    (void)src;
}

TEST_F(MapPaletteTest, EarlyExactMatchStillScansNoFurther)
{
    // With an exact match the loop breaks; later equal-distance entries must
    // not override. pal[0] exact for pixel; pal[1] identical color.
    SGPPaletteEntry pal[2];
    pal[0] = MakeEntry(12, 34, 56);
    pal[1] = MakeEntry(12, 34, 56);

    UINT8 src[3] = {12, 34, 56};
    UINT8 dest[1];
    MapPalette(dest, src, 1, 1, 2, pal);
    EXPECT_EQ(dest[0], 0);
}

TEST_F(MapPaletteTest, EmptyPaletteWritesZeroIndices)
{
    UINT8 src[3] = {1, 2, 3};
    UINT8 dest[3] = {0xAA, 0xBB, 0xCC};
    SGPPaletteEntry pal[1] = {MakeEntry(0, 0, 0)};
    MapPalette(dest, src, 1, 1, 0, pal);
    EXPECT_EQ(dest[0], 0); // no candidate beats the initial max distance
}

TEST_F(MapPaletteTest, ZeroSizedImageWritesNothing)
{
    UINT8 src[3] = {0, 0, 0};
    UINT8 dest[3] = {0xAA, 0xBB, 0xCC};
    SGPPaletteEntry pal[1] = {MakeEntry(0, 0, 0)};
    MapPalette(dest, src, 0, 0, 1, pal);
    EXPECT_EQ(dest[0], 0xAA);
    EXPECT_EQ(dest[1], 0xBB);
    EXPECT_EQ(dest[2], 0xCC);
}

// ---------------------------------------------------------------------------
// QuantizeImage: end-to-end through the byte-order convention
// ---------------------------------------------------------------------------

TEST(QuantizeImageTest, SolidImageAllMapsToOneIndex)
{
    const int kW = 5, kH = 2;
    std::vector<UINT8> src(static_cast<size_t>(kW) * kH * 3, 77);
    UINT8 dest[static_cast<size_t>(kW) * kH];
    SGPPaletteEntry pal[256];

    ASSERT_TRUE(QuantizeImage(dest, src.data(), kW, kH, pal));
    for (int i = 0; i < kW * kH; ++i)
    {
        EXPECT_EQ(dest[i], 0);
    }
    // Palette entry mirrors the source bytes in order.
    EXPECT_EQ(pal[0].peRed, 77);
    EXPECT_EQ(pal[0].peGreen, 77);
    EXPECT_EQ(pal[0].peBlue, 77);
}

TEST(QuantizeImageTest, TwoDistinctColorsMapToTheirRespectiveEntries)
{
    // BGR-ish triplets far apart; each pixel region must map consistently.
    UINT8 src[6] = {200, 10, 10, 10, 10, 200};
    UINT8 dest[2];
    SGPPaletteEntry pal[256];

    ASSERT_TRUE(QuantizeImage(dest, src, 2, 1, pal));

    // Two clusters survive the quantizer budget; each maps exactly.
    EXPECT_NE(dest[0], dest[1]);

    // The entry chosen for the first pixel must be nearest to {200,10,10}.
    const SGPPaletteEntry &chosen = pal[dest[0]];
    EXPECT_NEAR(chosen.peRed, 200, 30);
    EXPECT_NEAR(chosen.peGreen, 10, 30);
    EXPECT_NEAR(chosen.peBlue, 10, 30);

    const SGPPaletteEntry &other = pal[dest[1]];
    EXPECT_NEAR(other.peRed, 10, 30);
}