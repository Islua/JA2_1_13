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