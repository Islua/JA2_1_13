// Tests for TileEngine/Render Z.cpp — the Z-level computations that order
// the world render pass: map-cell -> isometric world-Y conversion plus the
// per-layer level functions (land, object, roof, on-roof, topmost, shadow).
//
// Headless: renderworld.h/worlddef.h are type-and-define headers only. The
// screen globals the math reads (gCenterWorldX/Y, gsTLY, gsCY) are plain
// non-const symbols already defined by IsometricGeometry.cpp in this binary;
// the fixture pins them per test and restores the previous values.
// ---------------------------------------------------------------------------

#include <gtest/gtest.h>

#include "types.h"
#include "worlddef.h"
#include "renderworld.h"
#include "Render Z.h"

namespace
{
	// Fixture-owned screen geometry. Small values keep every intermediate
	// (cell*scale, worldY*Z_SUBLAYERS) well inside INT16 range.
	constexpr INT16 kCenterX = 5;
	constexpr INT16 kCenterY = 7;
	constexpr INT16 kTopLeftY = 50;  // gsTLY
	constexpr INT16 kScreenCenterY = 100; // gsCY

	// World-Y of map cell (3, 4) with the fixture geometry above:
	// (3*10 - 5) + (4*10 - 7) + gsCY - gsTLY = 25 + 33 + 50 = 108.
	constexpr INT16 kWorldY34 = 108;
}

class RenderZFixture : public ::testing::Test
{
protected:
	void SetUp() override
	{
		savedCenterX = gCenterWorldX;
		savedCenterY = gCenterWorldY;
		savedTLY = gsTLY;
		savedCY = gsCY;
		gCenterWorldX = kCenterX;
		gCenterWorldY = kCenterY;
		gsTLY = kTopLeftY;
		gsCY = kScreenCenterY;
	}

	void TearDown() override
	{
		gCenterWorldX = savedCenterX;
		gCenterWorldY = savedCenterY;
		gsTLY = savedTLY;
		gsCY = savedCY;
	}

private:
	INT16 savedCenterX = 0;
	INT16 savedCenterY = 0;
	INT16 savedTLY = 0;
	INT16 savedCY = 0;
};

// ---------------------------------------------------------------------------
// GetMapXYWorldY / GetMapXYWorldYFromCellCoords
// ---------------------------------------------------------------------------

TEST_F(RenderZFixture, GetMapXYWorldYConvertsCellsToOffsetScreenY)
{
	// x/y are world cells; each contributes distance-from-map-center times
	// the 10px cell size, and the sum is shifted onto the render screen.
	EXPECT_EQ(GetMapXYWorldY(3, 4), kWorldY34);
	// Origin cell differs from the center by (-kCenterX, -kCenterY):
	// (-5) + (-7) + 50 = 38.
	EXPECT_EQ(GetMapXYWorldY(0, 0), 38);
	// A cell whose pixel position matches the center contributes only the
	// screen shift: kCenterX*10 - gCenterWorldX == 0 is not reachable with
	// these fixtures; instead pin the symmetric identity f(x,y) == f(y,x)
	// for equal cell sizes.
	EXPECT_EQ(GetMapXYWorldY(12, 9), GetMapXYWorldY(9, 12));
}

TEST_F(RenderZFixture, GetMapXYWorldYHandlesNegativeCells)
{
	// Cells left/above the center subtract from the distances; the result
	// may go negative (off-screen above the view) without wrapping.
	EXPECT_EQ(GetMapXYWorldY(-10, -10), (-105) + (-107) + 50);
}

TEST_F(RenderZFixture, FromCellCoordsSkipsTheCellScaling)
{
	// The FromCellCoords variant takes pixel-scale cell coordinates and must
	// not multiply by CELL_X/Y_SIZE: just the center-relative sum + shift.
	EXPECT_EQ(GetMapXYWorldYFromCellCoords(3, 4), (3 - kCenterX) + (4 - kCenterY) + 50);
	EXPECT_EQ(GetMapXYWorldYFromCellCoords(0, 0), (-kCenterX) + (-kCenterY) + 50);
}

// ---------------------------------------------------------------------------
// Layer level functions
// ---------------------------------------------------------------------------

TEST_F(RenderZFixture, LandZLevelIsConstant)
{
	// Land is the bottom layer regardless of position; sMapX/Y stay unused.
	EXPECT_EQ(LandZLevel(3, 4), LAND_Z_LEVEL);
	EXPECT_EQ(LandZLevel(-100, 700), LAND_Z_LEVEL);
}

TEST_F(RenderZFixture, ObjectZLevelPlainObjectSitsAtObjectLevel)
{
	INT16 sWorldY = -1;
	// TileElem/pNode are unused by the function; nullptr proves it.
	EXPECT_EQ(ObjectZLevel(nullptr, nullptr, 0, 3, 4, sWorldY), OBJECT_Z_LEVEL);
	EXPECT_EQ(sWorldY, kWorldY34); // world-Y is still reported to the caller
}

TEST_F(RenderZFixture, ObjectZLevelCliffhangCollapsesToLandLevel)
{
	INT16 sWorldY = -1;
	// Cliffhanging tiles render like land so overhangs layer correctly.
	EXPECT_EQ(ObjectZLevel(nullptr, nullptr, CLIFFHANG_TILE, 3, 4, sWorldY), LAND_Z_LEVEL);
	EXPECT_EQ(sWorldY, kWorldY34);
}

TEST_F(RenderZFixture, ObjectZLevelUseZHeightScalesWorldYIntoSublayers)
{
	INT16 sWorldY = -1;
	// Pinned current behavior: the USEZHEIGHT branch scales the screen-shifted
	// world-Y into sublayers but adds LAND_Z_LEVEL (0), not OBJECT_Z_LEVEL —
	// so height-scaled objects share the land base layer. Flag it if that
	// turn out to be unintended; until then the arithmetic must stay stable.
	EXPECT_EQ(ObjectZLevel(nullptr, nullptr, OBJECTLAYER_USEZHEIGHT, 3, 4, sWorldY),
		(kWorldY34 * Z_SUBLAYERS) + LAND_Z_LEVEL);
	EXPECT_EQ(sWorldY, kWorldY34);
}

TEST_F(RenderZFixture, RoofZLevelLiftsByWallHeight)
{
	INT16 sWorldY = -1;
	// Roofs sit WALL_HEIGHT above the ground plane, in the sublayer space.
	EXPECT_EQ(RoofZLevel(3, 4, sWorldY),
		((kWorldY34 + WALL_HEIGHT) * Z_SUBLAYERS) + ROOF_Z_LEVEL);
	EXPECT_EQ(sWorldY, kWorldY34 + WALL_HEIGHT);
}

TEST_F(RenderZFixture, OnRoofZLevelNormalLiftIsWallHeight)
{
	INT16 sWorldY = -1;
	EXPECT_EQ(OnRoofZLevel(3, 4, sWorldY, 0),
		((kWorldY34 + WALL_HEIGHT) * Z_SUBLAYERS) + ONROOF_Z_LEVEL);
}

TEST_F(RenderZFixture, OnRoofZLevelRottingCorpseDoubleLiftIsPinned)
{
	INT16 sWorldY = -1;
	// Pinned current behavior: ROTTINGCORPSE is checked twice in a row, so a
	// rotting corpse lifts by (WALL_HEIGHT + 40) twice instead of once. The
	// duplicated branch (likely a copy-paste slip) is load-bearing for the
	// corpse render order and must not silently change.
	INT16 expectedWorldY = kWorldY34 + 2 * (WALL_HEIGHT + 40);
	EXPECT_EQ(OnRoofZLevel(3, 4, sWorldY, LEVELNODE_ROTTINGCORPSE),
		(expectedWorldY * Z_SUBLAYERS) + ONROOF_Z_LEVEL);
	EXPECT_EQ(sWorldY, expectedWorldY);
}

TEST_F(RenderZFixture, TopmostZLevelIsConstant)
{
	INT16 sWorldY = -1;
	EXPECT_EQ(TopmostZLevel(3, 4, sWorldY), TOPMOST_Z_LEVEL);
	EXPECT_EQ(sWorldY, kWorldY34);
}

TEST_F(RenderZFixture, ShadowZLevelShiftsDownAndClampsAtZero)
{
	INT16 sWorldY = -1;
	// Shadows trail 80px behind the caster in sublayer space.
	EXPECT_EQ(ShadowZLevel(3, 4, sWorldY),
		((kWorldY34 - 80) * Z_SUBLAYERS) + SHADOW_Z_LEVEL);
	// Cells near/above the top of the view would compute a negative level;
	// the __max clamp keeps them at 0 instead of wrapping or underflowing.
	EXPECT_EQ(ShadowZLevel(-50, -50, sWorldY), 0);
}

// ---------------------------------------------------------------------------
// 4K-range pin: the farthest cells of a 160x160 map must keep the base
// cell->world-Y conversion inside INT16 at full-map render extents (4K plan,
// P2 audit — the fixture's small values deliberately do NOT cover this).
// ---------------------------------------------------------------------------
TEST_F(RenderZFixture, WorldYAtMaxMapCellStaysInsideINT16)
{
	// Far corner (159,159) vs fixture centre (5,7):
	// (159*10 - 5) + (159*10 - 7) + gsCY - gsTLY = 1585 + 1583 + 50 = 3218.
	EXPECT_EQ(GetMapXYWorldY(159, 159), 3218);
	// Origin corner: (-5) + (-7) + 50 = 38 (matches the small-case identity).
	EXPECT_EQ(GetMapXYWorldY(0, 0), 38);
}