// Tests for sgp/line.cpp — software line/pixel/rectangle drawing into a
// 16-bit RGB565-style screen buffer.
//
// The unit is pure pointer math over a byte buffer; tests allocate their own
// canvas and drive it through SetClippingRegionAndImageWidth / LineDraw /
// PixelDraw / RectangleDraw. The clip-state globals are defined by line.cpp.

#include <gtest/gtest.h>

#include <vector>
#include <cstring>

#include "line.h"

// Clip/state globals (defined in line.cpp).
extern int giImageWidth;
extern int giClipXMin;
extern int giClipXMax;
extern int giClipYMin;
extern int giClipYMax;

namespace
{
    constexpr int kPixW = 16;             // canvas width in pixels
    constexpr int kPixH = 16;             // canvas height in pixels
    const UINT16 kColor = 0xA5F3;         // low byte 0xF3 → +0, high 0xA5 → +1

    // Owns a zeroed 16-bit-per-pixel canvas at 8bpp stride.
    class Canvas
    {
    public:
        Canvas() : mPixels(std::vector<UINT8>(kPixW * kPixH * 2, 0))
        {
            SetClippingRegionAndImageWidth(kPixW * 2, 0, 0, kPixW, kPixH);
        }

        UINT8 *Data() { return mPixels.data(); }

        // 16-bit little-endian pixel read.
        UINT16 Pixel(int x, int y) const
        {
            const UINT8 *p = &mPixels[y * kPixW * 2 + x * 2];
            return static_cast<UINT16>(p[0] | (p[1] << 8));
        }

        int CountNonZero() const
        {
            int count = 0;
            for (int i = 0; i < kPixW * kPixH; ++i)
            {
                count += (Pixel(i % kPixW, i / kPixW) != 0) ? 1 : 0;
            }
            return count;
        }

        // Bounding box of all non-zero pixels; returns false if none set.
        bool BBox(int &xMin, int &yMin, int &xMax, int &yMax) const
        {
            bool any = false;
            xMin = yMin = kPixW;
            xMax = yMax = -1;
            for (int y = 0; y < kPixH; ++y)
            {
                for (int x = 0; x < kPixW; ++x)
                {
                    if (Pixel(x, y) == 0)
                    {
                        continue;
                    }
                    any = true;
                    // Parenthesized: windows.h defines min/max macros.
                    xMin = (std::min)(xMin, x);
                    yMin = (std::min)(yMin, y);
                    xMax = (std::max)(xMax, x);
                    yMax = (std::max)(yMax, y);
                }
            }
            return any;
        }

    private:
        std::vector<UINT8> mPixels;
    };
}

TEST(LineSetup, ImageWidthAndClipRegionStored)
{
    SetClippingRegionAndImageWidth(640 * 2, 10, 20, 300, 100);
    EXPECT_EQ(giImageWidth, 1280);
    EXPECT_EQ(giClipXMin, 10);
    EXPECT_EQ(giClipXMax, 309); // start + width - 1
    EXPECT_EQ(giClipYMin, 20);
    EXPECT_EQ(giClipYMax, 119);
}

TEST(LineDraw, PixelWritesSplitHighLowBytes)
{
    Canvas c;
    PixelDraw(FALSE, 3, 4, kColor, c.Data());
    EXPECT_EQ(c.Pixel(3, 4), kColor);
    EXPECT_EQ(c.CountNonZero(), 1);
}

TEST(LineDraw, PixelRespectsClipBox)
{
    Canvas c;
    // (15,15) is the in-bounds corner, (16,0) just outside → clipped.
    PixelDraw(TRUE, kPixW - 1, kPixH - 1, kColor, c.Data());
    PixelDraw(TRUE, kPixW, 0, kColor, c.Data());
    PixelDraw(TRUE, 0, -1, kColor, c.Data());
    EXPECT_EQ(c.CountNonZero(), 1);
}

TEST(LineDraw, PixelAlterColourOrsIntoExisting)
{
    Canvas c;
    PixelDraw(FALSE, 2, 2, kColor, c.Data());
    // OR 0x5A05 into 0xA5F3 → 0xFF.. per channel byte-wise OR.
    PixelAlterColour(FALSE, 2, 2, 0x5A05, c.Data());
    EXPECT_EQ(c.Pixel(2, 2), static_cast<UINT16>(0xA5F3 | 0x5A05));

    // Altering an untouched pixel behaves like a draw.
    PixelAlterColour(FALSE, 3, 3, kColor, c.Data());
    EXPECT_EQ(c.Pixel(3, 3), kColor);
}

TEST(LineDraw, HorizontalLineCoversBothEndpoints)
{
    Canvas c;
    LineDraw(FALSE, 2, 5, 9, 5, kColor, c.Data());
    EXPECT_EQ(c.CountNonZero(), 8); // inclusive span
    for (int x = 2; x <= 9; ++x)
    {
        EXPECT_EQ(c.Pixel(x, 5), kColor);
    }
}

TEST(LineDraw, HorizontalLineDirectionIndependent)
{
    Canvas leftToRight, rightToLeft;
    LineDraw(FALSE, 1, 3, 10, 3, kColor, leftToRight.Data());
    LineDraw(FALSE, 10, 3, 1, 3, kColor, rightToLeft.Data());
    ASSERT_EQ(leftToRight.CountNonZero(), rightToLeft.CountNonZero());
    for (int x = 0; x < kPixW; ++x)
    {
        EXPECT_EQ(leftToRight.Pixel(x, 3), rightToLeft.Pixel(x, 3));
    }
}

TEST(LineDraw, VerticalLineCoversBothEndpoints)
{
    Canvas c;
    LineDraw(FALSE, 7, 1, 7, 12, kColor, c.Data());
    EXPECT_EQ(c.CountNonZero(), 12);
    for (int y = 1; y <= 12; ++y)
    {
        EXPECT_EQ(c.Pixel(7, y), kColor);
    }
}

TEST(LineDraw, DiagonalLineStepsOnePerAxis)
{
    Canvas c;
    LineDraw(FALSE, 2, 2, 10, 10, kColor, c.Data());
    EXPECT_EQ(c.CountNonZero(), 9); // XDelta == YDelta fast path
    for (int i = 0; i <= 8; ++i)
    {
        EXPECT_EQ(c.Pixel(2 + i, 2 + i), kColor);
    }
}

TEST(LineDraw, UpwardDiagonalEndpointSwap)
{
    // YStart > YEnd exercises the endpoint-swap preamble: the result must
    // equal the same line drawn upward.
    Canvas down, up;
    LineDraw(FALSE, 10, 10, 2, 2, kColor, down.Data());
    LineDraw(FALSE, 2, 2, 10, 10, kColor, up.Data());
    for (int y = 0; y < kPixH; ++y)
    {
        for (int x = 0; x < kPixW; ++x)
        {
            EXPECT_EQ(down.Pixel(x, y), up.Pixel(x, y));
        }
    }
}

TEST(LineDraw, ShallowXMajorLineStaysInBoundingBox)
{
    Canvas c;
    // 13 wide vs 3 tall: run-length algorithm, no endpoint may drop out.
    LineDraw(FALSE, 1, 4, 13, 6, kColor, c.Data());
    EXPECT_EQ(c.Pixel(1, 4), kColor);   // start
    EXPECT_EQ(c.Pixel(13, 6), kColor);  // end
    int xMin, yMin, xMax, yMax;
    ASSERT_TRUE(c.BBox(xMin, yMin, xMax, yMax));
    EXPECT_GE(xMin, 1);
    EXPECT_LE(xMax, 13);
    EXPECT_GE(yMin, 4);
    EXPECT_LE(yMax, 6);
}

TEST(LineDraw, SteepYMajorLineStaysInBoundingBox)
{
    Canvas c;
    LineDraw(FALSE, 4, 1, 6, 13, kColor, c.Data());
    EXPECT_EQ(c.Pixel(4, 1), kColor);
    EXPECT_EQ(c.Pixel(6, 13), kColor);
    int xMin, yMin, xMax, yMax;
    ASSERT_TRUE(c.BBox(xMin, yMin, xMax, yMax));
    EXPECT_GE(xMin, 4);
    EXPECT_LE(xMax, 6);
    EXPECT_GE(yMin, 1);
    EXPECT_LE(yMax, 13);
}

TEST(LineDraw, FullyClippedLineDrawsNothing)
{
    Canvas c;
    // Entirely right of the 16-wide clip region, clipped path must bail.
    LineDraw(TRUE, 20, 3, 30, 7, kColor, c.Data());
    EXPECT_EQ(c.CountNonZero(), 0);
}

TEST(LineDraw, PartialClipTrimsHorizontalLine)
{
    Canvas c;
    // Row 3 leaves the region at x = 15: only x 5..15 may be touched.
    LineDraw(TRUE, 5, 3, 40, 3, kColor, c.Data());
    EXPECT_EQ(c.Pixel(5, 3), kColor);
    EXPECT_EQ(c.Pixel(kPixW - 1, 3), kColor);
    for (int y = 0; y < kPixH; ++y)
    {
        EXPECT_EQ(c.Pixel(0, y), 0) << "untouched columns must stay clear";
    }
    int xMin, yMin, xMax, yMax;
    ASSERT_TRUE(c.BBox(xMin, yMin, xMax, yMax));
    EXPECT_EQ(yMin, 3);
    EXPECT_EQ(yMax, 3);
    EXPECT_EQ(xMax, kPixW - 1);
}

TEST(LineDraw, RectangleDrawsOutlineOnly)
{
    Canvas c;
    RectangleDraw(FALSE, 2, 2, 6, 5, kColor, c.Data());
    // Top and bottom edges.
    for (int x = 2; x <= 6; ++x)
    {
        EXPECT_EQ(c.Pixel(x, 2), kColor);
        EXPECT_EQ(c.Pixel(x, 5), kColor);
    }
    // Side edges.
    for (int y = 2; y <= 5; ++y)
    {
        EXPECT_EQ(c.Pixel(2, y), kColor);
        EXPECT_EQ(c.Pixel(6, y), kColor);
    }
    // Interior untouched.
    EXPECT_EQ(c.Pixel(4, 3), 0);
    EXPECT_EQ(c.Pixel(4, 4), 0);
    // Outline pixel count for a 5x4 rect: 2*5 + 2*4 - 4 corners.
    EXPECT_EQ(c.CountNonZero(), 2 * 5 + 2 * 4 - 4);
}

TEST(LineDraw, RectangleRectOverloadMatchesCoordinates)
{
    Canvas byPoints, byRect;
    SGPRect rect = {2, 3, 8, 9}; // iLeft, iTop, iRight, iBottom
    RectangleDraw(FALSE, 2, 3, 8, 9, kColor, byPoints.Data());
    RectangleDraw(FALSE, rect, kColor, byRect.Data());
    for (int y = 0; y < kPixH; ++y)
    {
        for (int x = 0; x < kPixW; ++x)
        {
            EXPECT_EQ(byPoints.Pixel(x, y), byRect.Pixel(x, y));
        }
    }
}

//=============================================================================
// Clip math internals — Clipt / ClipPoint / Clip2D are non-static in line.cpp
// (though absent from line.h), so the tests declare them here. They carry the
// whole clipped-LineDraw behaviour and are worth pinning directly.
//=============================================================================

BOOL Clipt(FLOAT denom, FLOAT num, FLOAT *tE, FLOAT *tL);
BOOL ClipPoint(int x, int y);
BOOL Clip2D(int *ix0, int *iy0, int *ix1, int *iy1);

namespace
{
    // Fixture with a deliberate non-origin, sub-canvas clip region:
    // pitch 64 (32px), region x in [4,11], y in [2,9]. Restores defaults
    // afterwards so other suites keep the 16x16 origin region.
    class RegionFixture : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            SetClippingRegionAndImageWidth(64, 4, 2, 8, 8);
        }
        void TearDown() override
        {
            SetClippingRegionAndImageWidth(kPixW * 2, 0, 0, kPixW, kPixH);
        }
    };
}

TEST_F(RegionFixture, ClipPointRespectsAllFourEdges)
{
    EXPECT_TRUE(ClipPoint(4, 2));   // top-left corner
    EXPECT_TRUE(ClipPoint(11, 9));  // bottom-right corner
    EXPECT_TRUE(ClipPoint(7, 5));   // interior
    EXPECT_FALSE(ClipPoint(3, 5));  // one left
    EXPECT_FALSE(ClipPoint(12, 5)); // one right
    EXPECT_FALSE(ClipPoint(5, 1));  // one above
    EXPECT_FALSE(ClipPoint(5, 10)); // one below
}

TEST_F(RegionFixture, CliptPositiveDenominatorUpdatesEntryBound)
{
    FLOAT tE = 0.0f, tL = 1.0f;
    // t = 1/2 = 0.5: inside (0,1) => accept, tE moves to 0.5.
    EXPECT_TRUE(Clipt(2.0f, 1.0f, &tE, &tL));
    EXPECT_FLOAT_EQ(tE, 0.5f);
    // t = 3/2 = 1.5 > tL => reject, bounds untouched by this call.
    FLOAT tE2 = 0.0f, tL2 = 1.0f;
    EXPECT_FALSE(Clipt(2.0f, 3.0f, &tE2, &tL2));
    EXPECT_FLOAT_EQ(tE2, 0.0f);
}

TEST_F(RegionFixture, CliptNegativeDenominatorUpdatesExitBound)
{
    // denom < 0 mirrors the positive branch against the exit bound.
    FLOAT tE = 0.0f, tL = 1.0f;
    EXPECT_TRUE(Clipt(-2.0f, -1.0f, &tE, &tL)); // t = 0.5 < tL => tL = 0.5
    EXPECT_FLOAT_EQ(tL, 0.5f);
    FLOAT tE2 = 0.0f, tL2 = 1.0f;
    EXPECT_FALSE(Clipt(-2.0f, 1.0f, &tE2, &tL2)); // t = -0.5 < tE => reject
}

TEST_F(RegionFixture, CliptZeroDenominatorIsParallelTest)
{
    // denom == 0: a positive offset means the line runs parallel OUTSIDE
    // the boundary (reject); zero or negative means inside (accept).
    FLOAT tE = 0.0f, tL = 1.0f;
    EXPECT_FALSE(Clipt(0.0f, 5.0f, &tE, &tL));
    EXPECT_TRUE(Clipt(0.0f, 0.0f, &tE, &tL));
    EXPECT_TRUE(Clipt(0.0f, -3.0f, &tE, &tL));
}

TEST_F(RegionFixture, Clip2DEntirelyInsideKeepsEndpoints)
{
    int x0 = 5, y0 = 3, x1 = 10, y1 = 8;
    EXPECT_TRUE(Clip2D(&x0, &y0, &x1, &y1));
    EXPECT_EQ(x0, 5);
    EXPECT_EQ(y0, 3);
    EXPECT_EQ(x1, 10);
    EXPECT_EQ(y1, 8);
}

TEST_F(RegionFixture, Clip2DPointInsideVisiblePointOutsideInvisible)
{
    int px = 6, py = 6;
    EXPECT_TRUE(Clip2D(&px, &py, &px, &py));
    // Zero-length line fully outside: first branch rejects via ClipPoint.
    int ox = 20, oy = 20;
    EXPECT_FALSE(Clip2D(&ox, &oy, &ox, &oy));
}

TEST_F(RegionFixture, Clip2DClipsBothEndsOfDiagonalThroughRegion)
{
    // (0,0) -> (20,20) crosses the corner region; visible segment must be
    // clamped into [4,11] x [2,9] at both ends.
    int x0 = 0, y0 = 0, x1 = 20, y1 = 20;
    EXPECT_TRUE(Clip2D(&x0, &y0, &x1, &y1));
    EXPECT_GE(x0, 4);
    EXPECT_GE(y0, 2);
    EXPECT_LE(x1, 11);
    EXPECT_LE(y1, 9);
    // Diagonal slope preserved after integer truncation.
    EXPECT_GE((x1 - x0), 1);
    EXPECT_EQ((x1 - x0), (y1 - y0));
}

TEST_F(RegionFixture, Clip2DVerticalLineClipsToEndsInsideRegion)
{
    // Vertical at x=10 from y=-5 to y=20: entry t=(2-(-5))/25, exit
    // t=(-5-9)/(-25); result must land exactly on the region ends.
    int x0 = 10, y0 = -5, x1 = 10, y1 = 20;
    EXPECT_TRUE(Clip2D(&x0, &y0, &x1, &y1));
    EXPECT_EQ(x0, 10);
    EXPECT_EQ(y0, 2);
    EXPECT_EQ(x1, 10);
    EXPECT_EQ(y1, 9);
}

TEST_F(RegionFixture, Clip2DLineMissesRegionEntirelyEndpointsUnclamped)
{
    // Fully right of the region: Clipt rejects at the first X bound and the
    // endpoints are written back unchanged.
    int x0 = 12, y0 = 3, x1 = 15, y1 = 8;
    EXPECT_FALSE(Clip2D(&x0, &y0, &x1, &y1));
    EXPECT_EQ(x0, 12);
    EXPECT_EQ(x1, 15);
}

//=============================================================================
// 4K-range pins (4K plan): these routines carry every UI primitive's
// coordinates at 3840x2160 before the P1/P3 canvas migration lands. The
// clip-only checks run against a full 4K clip region without touching a
// buffer; two raster checks drive a real 16.6 MB 4K canvas the size the
// engine allocates at SCREEN_WIDTH x SCREEN_HEIGHT.
//=============================================================================

namespace
{
    constexpr int k4KWidth  = 3840;
    constexpr int k4KHeight = 2160;
    constexpr int k4KPitch  = k4KWidth * 2; // bytes per row @ 16 bpp

    // Installs the full-4K clip region; restores the 16x16 test default.
    class Clip4KFixture : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            SetClippingRegionAndImageWidth(k4KPitch, 0, 0, k4KWidth, k4KHeight);
        }
        void TearDown() override
        {
            SetClippingRegionAndImageWidth(kPixW * 2, 0, 0, kPixW, kPixH);
        }
    };

    // Owns a zeroed 3840x2160x2 framebuffer (~16.6 MB).
    class Canvas4K
    {
    public:
        Canvas4K() : mPixels(std::vector<UINT8>(static_cast<size_t>(k4KPitch) * k4KHeight, 0))
        {
            SetClippingRegionAndImageWidth(k4KPitch, 0, 0, k4KWidth, k4KHeight);
        }
        ~Canvas4K()
        {
            SetClippingRegionAndImageWidth(kPixW * 2, 0, 0, kPixW, kPixH);
        }

        UINT8 *Data() { return mPixels.data(); }

        UINT16 Pixel(int x, int y) const
        {
            const UINT8 *p = &mPixels[static_cast<size_t>(y) * k4KPitch + x * 2];
            return static_cast<UINT16>(p[0] | (p[1] << 8));
        }

    private:
        std::vector<UINT8> mPixels;
    };
}

TEST_F(Clip4KFixture, ImageWidthAndClipStoredAt4K)
{
    EXPECT_EQ(giImageWidth, k4KPitch); // 7680 must survive INT storage
    EXPECT_EQ(giClipXMax, k4KWidth - 1);
    EXPECT_EQ(giClipYMax, k4KHeight - 1);
}

TEST_F(Clip4KFixture, ClipPointEdgesAreInclusiveAt4K)
{
    EXPECT_TRUE(ClipPoint(0, 0));
    EXPECT_TRUE(ClipPoint(k4KWidth - 1, k4KHeight - 1));
    EXPECT_FALSE(ClipPoint(k4KWidth, 0));
    EXPECT_FALSE(ClipPoint(0, k4KHeight));
}

TEST_F(Clip4KFixture, Clip2DKeepsFullViewportDiagonalUnclamped)
{
    int x0 = 0, y0 = 0, x1 = k4KWidth - 1, y1 = k4KHeight - 1;
    EXPECT_TRUE(Clip2D(&x0, &y0, &x1, &y1));
    EXPECT_EQ(x0, 0);
    EXPECT_EQ(y0, 0);
    EXPECT_EQ(x1, k4KWidth - 1);
    EXPECT_EQ(y1, k4KHeight - 1);
}

TEST_F(Clip4KFixture, Clip2DClipsOversizedDiagonalToViewportEnds)
{
    // Overshoot beyond both corners: the visible segment must clamp inside
    // the 4K region.
    int x0 = -100, y0 = -100, x1 = k4KWidth + 100, y1 = k4KHeight + 100;
    EXPECT_TRUE(Clip2D(&x0, &y0, &x1, &y1));
    EXPECT_GE(x0, 0);
    EXPECT_GE(y0, 0);
    EXPECT_LE(x1, k4KWidth - 1);
    EXPECT_LE(y1, k4KHeight - 1);
}

TEST_F(Clip4KFixture, Clip2DPreservesSlopeOn45DegreeOvershoot)
{
    // A true 45-degree line (dx == dy) clipped at the region edges keeps
    // dx == dy: one FLOAT intersection range feeds both axes.
    int x0 = -500, y0 = -500, x1 = 2700, y1 = 2700;
    EXPECT_TRUE(Clip2D(&x0, &y0, &x1, &y1));
    EXPECT_EQ(x0, y0);
    EXPECT_EQ(x1, y1);
    EXPECT_EQ((x1 - x0), (y1 - y0));
}

TEST_F(Clip4KFixture, CliptHandles4KScaleDeltas)
{
    // t = 1920/3840 = 0.5 at full-viewport scale.
    FLOAT tE = 0.0f, tL = 1.0f;
    EXPECT_TRUE(Clipt(k4KWidth, 1920, &tE, &tL));
    EXPECT_FLOAT_EQ(tE, 0.5f);
}

TEST(LineDraw4K, FullViewportHorizontalLineCoversEveryPixel)
{
    Canvas4K c;
    LineDraw(TRUE, 0, 1080, k4KWidth - 1, 1080, kColor, c.Data());
    EXPECT_EQ(c.Pixel(0, 1080), kColor);
    EXPECT_EQ(c.Pixel(1920, 1080), kColor);
    EXPECT_EQ(c.Pixel(k4KWidth - 1, 1080), kColor);
    // Adjacent rows must stay clear.
    EXPECT_EQ(c.Pixel(1920, 1079), 0);
    EXPECT_EQ(c.Pixel(1920, 1081), 0);
}

TEST(LineDraw4K, FullViewportRectangleOutlineHitsAllFourCorners)
{
    Canvas4K c;
    RectangleDraw(TRUE, 0, 0, k4KWidth - 1, k4KHeight - 1, kColor, c.Data());
    EXPECT_EQ(c.Pixel(0, 0), kColor);
    EXPECT_EQ(c.Pixel(k4KWidth - 1, 0), kColor);
    EXPECT_EQ(c.Pixel(0, k4KHeight - 1), kColor);
    EXPECT_EQ(c.Pixel(k4KWidth - 1, k4KHeight - 1), kColor);
    // Interior untouched.
    EXPECT_EQ(c.Pixel(1920, 1080), 0);
}

TEST(LineDrawNoClip, UnclippedDrawAgreesWithClippedForInsideLines)
{
    // The fClip==FALSE contract: same raster, no region check. In-region
    // coordinates must produce identical pixels either way.
    Canvas clipped, raw;
    LineDraw(TRUE, 2, 2, 13, 9, kColor, clipped.Data());
    LineDraw(FALSE, 2, 2, 13, 9, kColor, raw.Data());
    for (int y = 0; y < kPixH; ++y)
    {
        for (int x = 0; x < kPixW; ++x)
        {
            EXPECT_EQ(raw.Pixel(x, y), clipped.Pixel(x, y));
        }
    }
    PixelDraw(TRUE, 7, 4, kColor, clipped.Data());
    PixelDraw(FALSE, 7, 4, kColor, raw.Data());
    EXPECT_EQ(raw.Pixel(7, 4), clipped.Pixel(7, 4));
}