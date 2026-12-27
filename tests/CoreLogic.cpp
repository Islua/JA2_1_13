// Core-game logic tests: software rasterizer (sgp/line.cpp) and the
// case-insensitive comparator (sgp/stringicmp.cpp).
//
// line.cpp draws into raw UINT8 screen buffers with no engine dependencies,
// so it is exercised directly here: pixel plotting, line/rectangle raster
// geometry, clipping behavior, and translucency-style color alteration.
// TStringiLess orders strings ignoring case — the game's file/VFS lookups
// depend on it (e.g. "Maps" vs "MAPS" resolving to the same sector data).
#include "line.h"
#include "stringicmp.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

// 16-bit 565 framebuffer helper: line.cpp writes little-endian 565 pixels.
class FrameBuffer
{
public:
	explicit FrameBuffer(int width, int height)
		: m_width(width), m_height(height), m_pixels(width * height * 2, 0)
	{
	}

	UINT8* data() { return m_pixels.data(); }
	int width() const { return m_width; }
	int height() const { return m_height; }

	// Reads back the pixel at (x, y) as 565.
	UINT16 at(int x, int y) const
	{
		const int offset = (y * m_width + x) * 2;
		return static_cast<UINT16>(m_pixels[offset]) |
			(static_cast<UINT16>(m_pixels[offset + 1]) << 8);
	}

private:
	int m_width;
	int m_height;
	std::vector<UINT8> m_pixels;
};

// White 565 (0xF800-ish) as the "drawn" marker color.
constexpr INT16 kMarker = static_cast<INT16>(0xFFFF);

// NOTE: SetClippingRegionAndImageWidth takes the image width in BYTES (the
// row stride), not pixels — line.cpp uses it directly as
// ScreenPtr += YStart*giImageWidth. Passing pixel width here used to draw
// with a half-stride and run off the buffer end.
void SetupFrame(FrameBuffer& fb)
{
	SetClippingRegionAndImageWidth(fb.width() * 2, 0, 0, fb.width(), fb.height());
}

TEST(LineDraw, HorizontalLine)
{
	FrameBuffer fb(32, 32);
	SetupFrame(fb);
	LineDraw(FALSE, 2, 5, 10, 5, kMarker, fb.data());

	for (int x = 2; x <= 10; ++x)
	{
		EXPECT_EQ(fb.at(x, 5), static_cast<UINT16>(0xFFFF)) << "x=" << x;
	}
	EXPECT_EQ(fb.at(1, 5), 0u) << "one past the start must stay blank";
	EXPECT_EQ(fb.at(11, 5), 0u) << "one past the end must stay blank";
}

TEST(LineDraw, VerticalLineSymmetry)
{
	FrameBuffer fb(16, 16);
	SetupFrame(fb);
	LineDraw(FALSE, 7, 1, 7, 12, kMarker, fb.data());
	for (int y = 1; y <= 12; ++y)
	{
		EXPECT_EQ(fb.at(7, y), static_cast<UINT16>(0xFFFF)) << "y=" << y;
	}

	// Diagonal down-right and its mirror must mark mirrored pixel sets
	// around x = 7 (line.cpp normalizes to top-to-bottom, so both endpoints
	// pairs draw the same geometry). Compare only valid mirror indices:
	// 14 - x is negative for x = 15.
	FrameBuffer a(16, 16), b(16, 16);
	SetupFrame(a);
	SetupFrame(b);
	LineDraw(FALSE, 2, 2, 12, 12, kMarker, a.data());
	LineDraw(FALSE, 12, 2, 2, 12, kMarker, b.data());
	for (int y = 0; y < 16; ++y)
	{
		for (int x = 0; x <= 14; ++x)
		{
			EXPECT_EQ((a.at(x, y) != 0), (b.at(14 - x, y) != 0))
				<< "asymmetry at (" << x << "," << y << ")";
		}
		// The mirrored column 15 has no counterpart; neither line reaches it.
		EXPECT_EQ(a.at(15, y), 0u);
		EXPECT_EQ(b.at(15, y), 0u);
	}
}

TEST(LineDraw, ClippingKeepsPixelsInsideRegion)
{
	FrameBuffer fb(32, 32);
	// Clip window: 8x8 at (8,8). A 45-degree line from (-20,-20) to (50,50)
	// clips to the window diagonal (8,8)-(15,15): Clip2D trims the endpoints
	// with float parameter clamping, then the diagonal fast-path draws it.
	// Assert both directions: nothing marks OUTSIDE the window (no leakage /
	// out-of-bounds writes), and the window diagonal IS marked.
	SetClippingRegionAndImageWidth(fb.width() * 2, 8, 8, 8, 8);
	LineDraw(TRUE, -20, -20, 50, 50, kMarker, fb.data());

	bool diagonalInsideWindow = true;
	for (int y = 0; y < fb.height(); ++y)
	{
		for (int x = 0; x < fb.width(); ++x)
		{
			const bool marked = fb.at(x, y) != 0;
			const bool inside = x >= 8 && x < 16 && y >= 8 && y < 16;
			if (marked && !inside)
			{
				ADD_FAILURE() << "pixel leaked outside clip window at (" << x << "," << y << ")";
			}
			if (x == y && inside && !marked)
			{
				diagonalInsideWindow = false;
			}
		}
	}
	EXPECT_TRUE(diagonalInsideWindow) << "clipped diagonal (8,8)-(15,15) should be drawn";
}

TEST(RectangleDraw, OutlineOnly)
{
	FrameBuffer fb(32, 32);
	SetupFrame(fb);
	RectangleDraw(FALSE, 4, 4, 20, 12, kMarker, fb.data());

	// Borders marked; interior untouched.
	EXPECT_NE(fb.at(4, 4), 0u);
	EXPECT_NE(fb.at(20, 12), 0u);
	EXPECT_NE(fb.at(12, 4), 0u);
	EXPECT_NE(fb.at(12, 12), 0u);
	EXPECT_EQ(fb.at(12, 8), 0u) << "interior must stay blank";
	EXPECT_EQ(fb.at(3, 8), 0u) << "outside left border must stay blank";
}

TEST(PixelAlterColour, OrBlendsIntoExistingPixel)
{
	FrameBuffer fb(8, 8);
	SetupFrame(fb);

	// PixelAlterColour ORs the color bits into the destination (Flugente's
	// translucency-style blit), it does not replace: blue | green = both.
	PixelDraw(FALSE, 3, 3, 0x001F, fb.data()); // blue
	EXPECT_EQ(fb.at(3, 3), 0x001Fu);
	PixelAlterColour(FALSE, 3, 3, 0x07E0, fb.data()); // green
	EXPECT_EQ(fb.at(3, 3), 0x07FFu);

	// ORing onto a blank pixel simply paints that color.
	PixelAlterColour(FALSE, 5, 5, 0x07E0, fb.data());
	EXPECT_EQ(fb.at(5, 5), 0x07E0u);

	// Clipped-out pixels are untouched.
	SetClippingRegionAndImageWidth(fb.width() * 2, 0, 0, 4, 4);
	PixelAlterColour(TRUE, 6, 6, kMarker, fb.data());
	EXPECT_EQ(fb.at(6, 6), 0u);
}

TEST(StringiLess, OrdersIgnoringCase)
{
	const TStringiLess less;

	EXPECT_TRUE(less("apple", "Banana"));
	EXPECT_FALSE(less("Banana", "apple"));
	EXPECT_FALSE(less("APPLE", "apple"));   // equal ignoring case
	EXPECT_FALSE(less("apple", "APPLE"));
	EXPECT_TRUE(less("Map", "maple"));      // prefix sorts first
	EXPECT_FALSE(less("maple", "MAP"));
}

TEST(StringiLess, SortsMixedCaseLikeCaseInsensitiveSort)
{
	std::vector<std::string> input = { "zebra", "Alpha", "banana", "CHARLIE", "alpha" };
	std::sort(input.begin(), input.end(), TStringiLess());

	const std::vector<std::string> expected = { "Alpha", "alpha", "banana", "CHARLIE", "zebra" };
	EXPECT_EQ(input, expected);
}

} // namespace