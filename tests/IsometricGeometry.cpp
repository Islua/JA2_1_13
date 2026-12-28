// Tests for the pure grid-geometry layer in TileEngine/Isometric Utils.cpp:
// direction tables, gridno <-> XY conversion, distance metrics
// (Pythagorean/Manhattan/quadrant), turn counting and edge detection.
//
// The unit also contains soldier/pathing/mouse routines; the link stubs
// below satisfy their externals so the file links headless. Geometry tests
// run on a synthetic 16x16 world (guiWorldCols/Rows shared with the
// TileDatabaseIndex.cpp translation unit); the movement-cost array behind
// gubWorldMovementCosts is a static fake sized well past WORLD_MAX.

// Mirror Isometric Utils.cpp's own include set so the stub definitions below
// see exactly the same declarations the production TU compiled against.
#include "DEBUG.H"
#include "renderworld.h"
#include "Interface.h"
#include "worldman.h"
#include "Structure Wrap.h"
#include "Sys Globals.h"
#include "Overhead.h"
#include "random.h"
#include "PATHAI.H"
#include "Map Information.h"
#include "Meanwhile.h"
#include "strategicmap.h"

#include "worlddef.h"
#include "types.h"          // sgp basics incl. SGPRect
#include "Overhead Types.h" // WorldDirections enum (NORTH..NUM_WORLD_DIRECTIONS)
#include "Isometric Utils.h"

#include <gtest/gtest.h>

#include <cstring>

// ---------------------------------------------------------------------------
// Link stubs for the soldier-/mouse-/world-message routines that Isometric
// Utils.cpp carries but these tests do not exercise. gpWorldLevelData /
// guiWorldCols / guiWorldRows come from the TileDatabaseIndex.cpp TU.
// ---------------------------------------------------------------------------
namespace
{
	// Backs gubWorldMovementCosts (a pointer to [grid][MAXDIR][2] rows).
	constexpr INT32 kFakeGridSize = 1024;
	UINT8 s_FakeMovementCosts[kFakeGridSize][MAXDIR][2] = {};
}

// World / render state read by the untested routines.
UINT8 (*gubWorldMovementCosts)[MAXDIR][2] = nullptr;
MAP_ELEMENT *gpWorldLevelDataAutoResolve = nullptr;
SOLDIERTYPE *MercPtrs[TOTAL_SOLDIERS] = {};
MOUSE_REGION gViewportRegion = {};
TacticalStatusType gTacticalStatus = {};
MAPCREATE_STRUCT gMapInformation = {};
MAPCREATE_STRUCT gMapInformationAutoResolve = {};
UINT32 guiGameCycleCounter = 0;
INT8 gbWorldSectorZ = 0;
INT16 gsVIEWPORT_START_X = 0;
INT16 gsVIEWPORT_START_Y = 0;
INT16 gsVIEWPORT_END_X = 0;
INT16 gsVIEWPORT_END_Y = 0;
INT16 gsRenderCenterX = 0;
INT16 gsRenderCenterY = 0;
// Tactical roof/ground level read by GetMouseWorldCoords (Isometric Utils.cpp;
// real home: Tactical/Interface.cpp). Ground level keeps the mouse math
// exercising its default path.
INT16 gsInterfaceLevel = 0;
INT16 gCenterWorldX = 0;
INT16 gCenterWorldY = 0;
INT16 gsTLX = 0;
INT16 gsTLY = 0;
INT16 gsTRX = 0;
INT16 gsBLY = 0;
INT16 gsCX = 0;
INT16 gsCY = 0;

// Function stubs (declarations from worldman.h / Overhead.h / PATHAI.H etc.).
BOOLEAN AreInMeanwhile() { return FALSE; }
BOOLEAN FindBestPath(SOLDIERTYPE *, INT32, INT32, INT32, INT32, INT32) { return FALSE; }
STRUCTURE *FindStructure(INT32, UINT32) { return nullptr; }
BOOLEAN IsHeigherLevel(INT32) { return FALSE; }
BOOLEAN IsLegionLevel(INT32) { return FALSE; }
BOOLEAN IsJumpableFencePresentAtGridNo(INT32) { return FALSE; }
BOOLEAN IsJumpableWindowPresentAtGridNo(INT32, INT8, UINT8) { return FALSE; }
BOOLEAN IsLegionWallPresentAtGridno(INT32) { return FALSE; }
BOOLEAN NewOKDestination(SOLDIERTYPE *, INT32, BOOLEAN, INT8) { return FALSE; }

// ---------------------------------------------------------------------------
// Fixture: 16x16 grid, zeroed movement costs.
// ---------------------------------------------------------------------------
namespace
{
	class IsometricGeometryFixture : public ::testing::Test
	{
	protected:
		void SetUp() override
		{
			guiWorldCols = 16;
			guiWorldRows = 16;
			memset(s_FakeMovementCosts, 0, sizeof(s_FakeMovementCosts));
			gubWorldMovementCosts = &s_FakeMovementCosts[0];
		}

		void TearDown() override
		{
			gubWorldMovementCosts = nullptr;
			guiWorldCols = 0;
			guiWorldRows = 0;
		}
	};
}

// Direction enum sanity used across the tests below.
static_assert(NORTH == 0 && NORTHEAST == 1 && EAST == 2 && SOUTH == 4 && WEST == 6 && NUM_WORLD_DIRECTIONS == 8,
	"world direction numbering changed");

// ---------------------------------------------------------------------------
// Direction helpers
// ---------------------------------------------------------------------------

TEST_F(IsometricGeometryFixture, DirectionIfTurnedClockwiseWraps)
{
	EXPECT_EQ(DirectionIfTurnedClockwise(NORTH, 0), NORTH);
	EXPECT_EQ(DirectionIfTurnedClockwise(NORTH, 1), NORTHEAST);
	EXPECT_EQ(DirectionIfTurnedClockwise(NORTHWEST, 1), NORTH); // wrap
	EXPECT_EQ(DirectionIfTurnedClockwise(EAST, 7), NORTHEAST);  // 2+7 = 9 % 8
	EXPECT_EQ(DirectionIfTurnedClockwise(EAST, 8), EAST);       // full circle
}

TEST_F(IsometricGeometryFixture, DirectionIncrementerWidthIndependentSteps)
{
	// NOTE: DirIncrementer is statically initialized at load time from
	// WORLD_COLS (== the guiWorldCols definition in TileDatabaseIndex.cpp,
	// which is 0 in this binary), so the row-step table entries are pinned
	// at that zero width and never see the fixture's 16. Only the E/W
	// entries are width independent.
	EXPECT_EQ(DirectionInc(EAST), 1);
	EXPECT_EQ(DirectionInc(WEST), -1);
	// Row steps degenerate to their constant parts at width 0.
	EXPECT_EQ(DirectionInc(NORTH), 0);
	EXPECT_EQ(DirectionInc(SOUTH), 0);
	EXPECT_EQ(DirectionInc(NORTHEAST), 1); // 1 + rowstep(0)
	EXPECT_EQ(DirectionInc(SOUTHWEST), -1); // rowstep(0) - 1
}

TEST_F(IsometricGeometryFixture, DirectionIncInvalidFallsBackToNorth)
{
	// Anything above NORTHWEST is treated as NORTH (whatever its increment).
	EXPECT_EQ(DirectionInc(static_cast<UINT8>(9)), DirectionInc(NORTH));
	EXPECT_EQ(DirectionInc(static_cast<UINT8>(200)), DirectionInc(NORTH));
}

TEST_F(IsometricGeometryFixture, ConvertDirectionToVectorInXYMatchesTable)
{
	INT16 sX = 0, sY = 0;
	ConvertDirectionToVectorInXY(NORTH, &sX, &sY);
	EXPECT_EQ(sX, 0);
	EXPECT_EQ(sY, -1);
	ConvertDirectionToVectorInXY(EAST, &sX, &sY);
	EXPECT_EQ(sX, 1);
	EXPECT_EQ(sY, 0);
	ConvertDirectionToVectorInXY(WEST, &sX, &sY);
	EXPECT_EQ(sX, -1);
	EXPECT_EQ(sY, 0);
	ConvertDirectionToVectorInXY(SOUTH, &sX, &sY);
	EXPECT_EQ(sX, 0);
	EXPECT_EQ(sY, 1);
}

// ---------------------------------------------------------------------------
// Gridno <-> XY conversion
// ---------------------------------------------------------------------------

TEST_F(IsometricGeometryFixture, ConvertGridNoSplitsRowAndColumn)
{
	INT16 sX = -1, sY = -1;
	ConvertGridNoToXY(17, &sX, &sY); // row 1, col 1
	EXPECT_EQ(sX, 1);
	EXPECT_EQ(sY, 1);

	ConvertGridNoToXY(0, &sX, &sY);
	EXPECT_EQ(sX, 0);
	EXPECT_EQ(sY, 0);
}

TEST_F(IsometricGeometryFixture, ConvertGridNoToCellScalesByCellSize)
{
	INT16 sX = 0, sY = 0;
	ConvertGridNoToCellXY(17, &sX, &sY); // CELL_X/Y_SIZE == 10
	EXPECT_EQ(sX, 10);
	EXPECT_EQ(sY, 10);
}

TEST_F(IsometricGeometryFixture, ConvertGridNoToCenterCellOffsetsByHalf)
{
	INT16 sX = 0, sY = 0;
	ConvertGridNoToCenterCellXY(17, &sX, &sY);
	EXPECT_EQ(sX, 10 + 5);
	EXPECT_EQ(sY, 10 + 5);
}

TEST_F(IsometricGeometryFixture, MapXMapYAgreeWithConversion)
{
	EXPECT_EQ(MapX(33), 1); // row 2, col 1
	EXPECT_EQ(MapY(33), 2);
	EXPECT_EQ(MapX(15), 15);
	EXPECT_EQ(MapY(15), 0);
}

// ---------------------------------------------------------------------------
// Distance metrics
// ---------------------------------------------------------------------------

TEST_F(IsometricGeometryFixture, PythSpacesAwayRoundsDownEuclidean)
{
	EXPECT_EQ(PythSpacesAway(0, 0), 0);
	EXPECT_EQ(PythSpacesAway(0, 3), 3);  // single column offset
	EXPECT_EQ(PythSpacesAway(0, 17), 1); // diagonal: sqrt(2) truncates
	EXPECT_EQ(PythSpacesAway(3, 0), 3);  // symmetric
}

TEST_F(IsometricGeometryFixture, PythSpacesAwaySquaredSkipsSqrt)
{
	EXPECT_EQ(PythSpacesAwaySquared(0, 0), 0);
	EXPECT_EQ(PythSpacesAwaySquared(0, 17), 2); // 1 row + 1 col
	EXPECT_EQ(PythSpacesAwaySquared(0, 3), 9);
}

TEST_F(IsometricGeometryFixture, ManhattanAndCardinalMetrics)
{
	// Chebyshev (max) and Manhattan (sum) on a 1-row-1-col offset.
	EXPECT_EQ(SpacesAway(0, 17), 1);
	EXPECT_EQ(CardinalSpacesAway(0, 17), 2);
	EXPECT_EQ(SpacesAway(0, 5), 5);
	EXPECT_EQ(CardinalSpacesAway(0, 5), 5);
}

TEST_F(IsometricGeometryFixture, RangeInCellCoordsIsGridRangeTimesCellSize)
{
	// One column apart: distance 1 cell, scaled by CELL_X_SIZE.
	EXPECT_EQ(GetRangeInCellCoordsFromGridNoDiff(0, 1), 10);
	// Diagonal neighbour: sqrt(2) -> 1, then *CELL_X_SIZE.
	EXPECT_EQ(GetRangeInCellCoordsFromGridNoDiff(0, 17), 10);
	EXPECT_EQ(GetRangeInCellCoordsFromGridNoDiff(5, 5), 0);
}

// ---------------------------------------------------------------------------
// Turn counting
// ---------------------------------------------------------------------------

TEST_F(IsometricGeometryFixture, QuickestDirectionPicksShorterWay)
{
	EXPECT_EQ(QuickestDirection(EAST, EAST), 0);
	EXPECT_EQ(QuickestDirection(NORTH, SOUTH), 1); // opposite: arbitrary but fixed
	EXPECT_EQ(QuickestDirection(NORTH, EAST), 1);  // clockwise side wins
	EXPECT_EQ(QuickestDirection(NORTH, WEST), -1); // counter-clockwise side wins
	EXPECT_EQ(QuickestDirection(EAST, NORTH), -1);
}

TEST_F(IsometricGeometryFixture, ExtQuickestDirectionMirrorsOn32Ring)
{
	EXPECT_EQ(ExtQuickestDirection(5, 5), 0);
	EXPECT_EQ(ExtQuickestDirection(0, 16), 1); // exactly opposite on the 32-ring
	EXPECT_EQ(ExtQuickestDirection(0, 1), 1);
	EXPECT_EQ(ExtQuickestDirection(1, 0), -1);
}

TEST_F(IsometricGeometryFixture, FindNumTurnsBetweenDirs)
{
	EXPECT_EQ(FindNumTurnsBetweenDirs(NORTH, NORTH), 0);
	EXPECT_EQ(FindNumTurnsBetweenDirs(NORTH, EAST), 1);
	EXPECT_EQ(FindNumTurnsBetweenDirs(WEST, NORTH), 1); // via NORTHWEST
	// Opposite pair: the fixed +1 hop walks NE, E, SE before hitting SOUTH.
	EXPECT_EQ(FindNumTurnsBetweenDirs(NORTH, SOUTH), 3);
}

// ---------------------------------------------------------------------------
// Bounds and edge checks
// ---------------------------------------------------------------------------

TEST_F(IsometricGeometryFixture, OutOfBoundsInteriorIgnoresProposed)
{
	// Quirk: an interior origin short-circuits to FALSE before the proposed
	// grid is examined at all — even a wildly negative destination.
	EXPECT_FALSE(OutOfBounds(20, -100));
	EXPECT_FALSE(OutOfBounds(20, 21));
}

TEST_F(IsometricGeometryFixture, OutOfBoundsFlagsColumnAndRowWrap)
{
	// Moving off the left column to the right one (and back) is blocked.
	EXPECT_TRUE(OutOfBounds(0, 15));  // col 0 -> col 15
	EXPECT_TRUE(OutOfBounds(15, 16)); // col 15 -> col 0
	EXPECT_FALSE(OutOfBounds(1, 0));  // stays inside the row
	// Bottom row: any step past the end is out.
	EXPECT_TRUE(OutOfBounds(250, 300));
	EXPECT_FALSE(OutOfBounds(250, 255));
}

TEST_F(IsometricGeometryFixture, NewGridNoClampsAtBorders)
{
	EXPECT_EQ(NewGridNo(20, 1), 21);  // interior step
	EXPECT_EQ(NewGridNo(0, -1), 0);   // left-edge wrap refused
	EXPECT_EQ(NewGridNo(15, 1), 15);  // right-edge wrap refused
	EXPECT_EQ(NewGridNo(255, 1), 255); // bottom row refused
	EXPECT_EQ(NewGridNo(16, -16), 0); // straight up one row
}

TEST_F(IsometricGeometryFixture, GridNoOnEdgeOfMapReportsOffMapDirection)
{
	INT8 bDir = -1;
	// Interior grid: no direction is off-map.
	EXPECT_FALSE(GridNoOnEdgeOfMap(100, &bDir));

	// Flag the south-east neighbour. The index must go through DirectionInc
	// itself: the increment table is CRT-static (see above), not the
	// fixture's world width.
	s_FakeMovementCosts[100 + DirectionInc(SOUTHEAST)][SOUTHEAST][0] = TRAVELCOST_OFF_MAP;
	EXPECT_TRUE(GridNoOnEdgeOfMap(100, &bDir));
	EXPECT_EQ(bDir, SOUTHEAST);
}

// ---------------------------------------------------------------------------
// Screen-rect helpers
// ---------------------------------------------------------------------------

TEST(IsometricRectTest, PointInRectInclusiveBounds)
{
	SGPRect rect = { 0 };
	rect.iLeft = 10;
	rect.iTop = 20;
	rect.iRight = 30;
	rect.iBottom = 40;

	EXPECT_TRUE(IsPointInScreenRect(10, 20, &rect)); // corner inclusive
	EXPECT_TRUE(IsPointInScreenRect(30, 40, &rect));
	EXPECT_FALSE(IsPointInScreenRect(9, 20, &rect));
	EXPECT_FALSE(IsPointInScreenRect(10, 41, &rect));
}

TEST(IsometricRectTest, RelativeVariantReportsOffsetFromTopLeft)
{
	SGPRect rect = { 0 };
	rect.iLeft = 10;
	rect.iTop = 20;
	rect.iRight = 30;
	rect.iBottom = 40;

	INT16 sXRel = 0, sYRel = 0;
	ASSERT_TRUE(IsPointInScreenRectWithRelative(15, 25, &rect, &sXRel, &sYRel));
	// X relative is LEFT - pos (negative inside), Y is pos - TOP.
	EXPECT_EQ(sXRel, 10 - 15);
	EXPECT_EQ(sYRel, 25 - 20);

	sXRel = 0;
	sYRel = 0;
	EXPECT_FALSE(IsPointInScreenRectWithRelative(35, 25, &rect, &sXRel, &sYRel));
}

// ---------------------------------------------------------------------------
// Screen/cell coordinate system. A dedicated fixture pins the render globals
// the conversions read and restores them afterwards.
// ---------------------------------------------------------------------------
namespace
{
	// All render globals converted between world cells and screen pixels.
	constexpr int kScreenGlobalCount = 14;

	struct ScreenGlobals
	{
		INT16 *Value; // pointer to the underlying global
		INT16 Saved;
	};

	INT16 *const s_ScreenGlobalAddrs[kScreenGlobalCount] = {
		&gsVIEWPORT_START_X, &gsVIEWPORT_END_X, &gsVIEWPORT_START_Y, &gsVIEWPORT_END_Y,
		&gsRenderCenterX, &gsRenderCenterY, &gCenterWorldX, &gCenterWorldY,
		&gsTLX, &gsTLY, &gsTRX, &gsBLY, &gsCX, &gsCY };

	void SetScreenGlobal(int index, INT16 value) { *s_ScreenGlobalAddrs[index] = value; }

	// Free functions so derived fixtures can wrap them: gtest statics are
	// NOT inherited, a derived SetUp override would hide them.
	INT16 s_SavedGlobals[kScreenGlobalCount] = {};
	INT32 s_OldCols = 0;
	INT32 s_OldRows = 0;

	void SaveScreenGlobals()
	{
		for (int i = 0; i < kScreenGlobalCount; ++i)
		{
			s_SavedGlobals[i] = *s_ScreenGlobalAddrs[i];
		}
		s_OldCols = guiWorldCols;
		s_OldRows = guiWorldRows;
	}

	void RestoreScreenGlobals()
	{
		for (int i = 0; i < kScreenGlobalCount; ++i)
		{
			*s_ScreenGlobalAddrs[i] = s_SavedGlobals[i];
		}
		guiWorldCols = s_OldCols;
		guiWorldRows = s_OldRows;
	}

	class IsometricScreenFixture : public ::testing::Test
	{
	protected:
		static void SetUpTestSuite() { SaveScreenGlobals(); }
		static void TearDownTestSuite() { RestoreScreenGlobals(); }

		void SetUp() override
		{
			// 800x600 viewport; render origin offset (10,20); world centre
			// at pixel (80,80) for the 16x16-cell fixture world.
			SetScreenGlobal(0, 0);     // gsVIEWPORT_START_X
			SetScreenGlobal(1, 800);   // gsVIEWPORT_END_X
			SetScreenGlobal(2, 0);     // gsVIEWPORT_START_Y
			SetScreenGlobal(3, 600);   // gsVIEWPORT_END_Y
			SetScreenGlobal(4, 10);    // gsRenderCenterX
			SetScreenGlobal(5, 20);    // gsRenderCenterY
			SetScreenGlobal(6, 80);    // gCenterWorldX
			SetScreenGlobal(7, 80);    // gCenterWorldY
			SetScreenGlobal(8, 0);     // gsTLX
			SetScreenGlobal(9, 0);     // gsTLY
			SetScreenGlobal(10, 800);  // gsTRX
			SetScreenGlobal(11, 600);  // gsBLY
			SetScreenGlobal(12, 400);  // gsCX
			SetScreenGlobal(13, 300);  // gsCY

			gViewportRegion = MOUSE_REGION{};
			guiGameCycleCounter = 0;
			guiForceRefreshMousePositionCalculation = 0;
			gMapInformation = MAPCREATE_STRUCT{};

			// The screen/mouse conversions divide by WORLD_COORD_* (built from
			// guiWorldCols/Rows) and bounds-check against them, so they must
			// be non-zero. Suite-level save/restore below.
			guiWorldCols = 16;
			guiWorldRows = 16;
		}

	};
}

TEST_F(IsometricScreenFixture, CellToScreenDoublingFormula)
{
	INT16 sScreenX = 0, sScreenY = 0;
	// Pure formula: screenX = 2x - 2y, screenY = x + y (world pixels).
	FromCellToScreenCoordinates(3, 1, &sScreenX, &sScreenY);
	EXPECT_EQ(sScreenX, 4);
	EXPECT_EQ(sScreenY, 4);

	FromCellToScreenCoordinates(0, 0, &sScreenX, &sScreenY);
	EXPECT_EQ(sScreenX, 0);
	EXPECT_EQ(sScreenY, 0);

	FromCellToScreenCoordinates(-2, 5, &sScreenX, &sScreenY);
	EXPECT_EQ(sScreenX, -2 * 2 - 2 * 5);
	EXPECT_EQ(sScreenY, -2 + 5);
}

TEST_F(IsometricScreenFixture, ScreenToCellRoundTripsOnEvenCoordinates)
{
	// Both directions agree on non-negative even pairs: screen coords are
	// exact corners and the +2 bias truncates back to the same cell.
	for (INT16 x = 0; x <= 6; x += 2)
	{
		for (INT16 y = 0; y <= 6; y += 2)
		{
			INT16 sScreenX = 0, sScreenY = 0;
			FromCellToScreenCoordinates(x, y, &sScreenX, &sScreenY);

			INT16 rtX = 0, rtY = 0;
			FromScreenToCellCoordinates(sScreenX, sScreenY, &rtX, &rtY);
			EXPECT_EQ(rtX, x) << "cell x=" << x;
			EXPECT_EQ(rtY, y) << "cell y=" << y;
		}
	}

	// Quirk: for negative cell corners the +2 bias combined with C++ trunc
	// (not floor) division shifts the result by +1 in the affected axis.
	INT16 sScreenX = 0, sScreenY = 0;
	FromCellToScreenCoordinates(-4, 0, &sScreenX, &sScreenY); // (-8, -4)
	INT16 rtX = 0, rtY = 0;
	FromScreenToCellCoordinates(sScreenX, sScreenY, &rtX, &rtY);
	EXPECT_EQ(rtX, -3); // (-8-8+2)/4 = -3.5 truncs to -3, not -4
	EXPECT_EQ(rtY, 0);  // (-8+8+2)/4 = 0.5 truncs to 0
}

TEST_F(IsometricScreenFixture, ScreenToCellBiasesTowardNearestCell)
{
	// The +2 term is a nearest-cell rounding bias: a screen point half a
	// cell short of the next corner still resolves to the lower cell.
	INT16 rtX = 0, rtY = 0;
	FromScreenToCellCoordinates(1, 1, &rtX, &rtY); // (1+2+2)/4 = 1 (trunc), (2-1+2)/4 = 0
	EXPECT_EQ(rtX, 1);
	EXPECT_EQ(rtY, 0);

	// Negative screen coords truncate toward zero, not floor.
	FromScreenToCellCoordinates(-6, 0, &rtX, &rtY); // x = (-6+0+2)/4 = -1 (trunc)
	EXPECT_EQ(rtX, -1);
	EXPECT_EQ(rtY, 2); // y = (0+6+2)/4 = 2
}

TEST_F(IsometricScreenFixture, FloatConversionsAreExactInverses)
{
	FLOAT dScreenX = 0, dScreenY = 0;
	FloatFromCellToScreenCoordinates(1.5f, 2.25f, &dScreenX, &dScreenY);
	EXPECT_FLOAT_EQ(dScreenX, 2 * 1.5f - 2 * 2.25f);
	EXPECT_FLOAT_EQ(dScreenY, 1.5f + 2.25f);

	FLOAT dCellX = 0, dCellY = 0;
	FloatFromScreenToCellCoordinates(dScreenX, dScreenY, &dCellX, &dCellY);
	EXPECT_FLOAT_EQ(dCellX, 1.5f);
	EXPECT_FLOAT_EQ(dCellY, 2.25f);

	// No +2 rounding bias in the float variant.
	FloatFromScreenToCellCoordinates(1, 1, &dCellX, &dCellY);
	EXPECT_FLOAT_EQ(dCellX, 0.75f);
	EXPECT_FLOAT_EQ(dCellY, 0.25f);
}

TEST_F(IsometricScreenFixture, AbsoluteScreenXYUsesScreenCentre)
{
	// Distance to world centre in world pixels, then the isometric
	// re-shape, then shift by (screen centre - top-left).
	INT16 sScreenX = 0, sScreenY = 0;
	GetWorldXYAbsoluteScreenXY(9, 9, &sScreenX, &sScreenY);
	// distX = 90 - 80 = 10, distY = 10; screenC = (2*10-2*10, 10+10) = (0, 20)
	EXPECT_EQ(sScreenX, 0 + 400 - 0);
	EXPECT_EQ(sScreenY, 20 + 300 - 0);

	// The world centre itself projects exactly onto the screen centre.
	GetWorldXYAbsoluteScreenXY(8, 8, &sScreenX, &sScreenY);
	EXPECT_EQ(sScreenX, 400);
	EXPECT_EQ(sScreenY, 300);
}

TEST_F(IsometricScreenFixture, AbsoluteScreenXYInversesToPixelScaleCells)
{
	// Quirk: the inverse adds gCenterWorldX (a pixel offset) to a cell-scale
	// result, so the round trip returns cell*CELL_X_SIZE, not the cell.
	INT16 sScreenX = 0, sScreenY = 0;
	INT32 sCellX = 0, sCellY = 0;
	GetWorldXYAbsoluteScreenXY(3, 6, &sScreenX, &sScreenY);
	GetFromAbsoluteScreenXYWorldXY(&sCellX, &sCellY, sScreenX, sScreenY);
	EXPECT_EQ(sCellX, 3 * CELL_X_SIZE);
	EXPECT_EQ(sCellY, 6 * CELL_Y_SIZE);
}

TEST_F(IsometricScreenFixture, ScreenCoordsAnchorAtRenderCentre)
{
	// The viewport-centre offset feeds the cell conversion, whose result is
	// re-anchored at the render centre. Note: no +10 vertical bias here (the
	// mouse path in GetMouseWorldCoords adds one; this one does not).
	INT16 sWorldX = 0, sWorldY = 0;
	GetScreenXYWorldCoords(400, 300, &sWorldX, &sWorldY); // dead centre of the viewport
	// Offsets (0,0) -> FromScreenToCell -> (+2/4, +2/4) truncates to (0,0).
	EXPECT_EQ(sWorldX, 10); // gsRenderCenterX
	EXPECT_EQ(sWorldY, 20); // gsRenderCenterY

	// Screen cell coords simply divide world pixels by cell size.
	INT16 sCellX = 0, sCellY = 0;
	GetScreenXYWorldCell(400, 300, &sCellX, &sCellY);
	EXPECT_EQ(sCellX, 1); // 10 / 10
	EXPECT_EQ(sCellY, 2); // 20 / 10

	// GridNo: 16-wide world, cell (1,2) -> row 2, col 1.
	INT32 sMapPos = 0;
	GetScreenXYGridNo(400, 300, &sMapPos);
	EXPECT_EQ(sMapPos, 2 * 16 + 1);
}

TEST_F(IsometricScreenFixture, ScreenGridNoOutsideWorldFlagsInvalid)
{
	// MAPROWCOLTOPOS returns 0xFFFFFFFF for out-of-range rows/cols. Screen
	// (600,300) offsets (200,0) -> FromScreenToCell (50,-49) -> + render
	// centre -> world (60,-29) -> cell col 6, row -2: negative row is
	// rejected.
	INT32 sMapPos = 0;
	GetScreenXYGridNo(600, 300, &sMapPos);
	EXPECT_EQ(sMapPos, (INT32)0xFFFFFFFF);
}

TEST_F(IsometricScreenFixture, MouseWorldCoordsRequireActiveRegion)
{
	INT16 sX = 0, sY = 0;
	// No MSYS_MOUSE_IN_AREA flag: zeroed and refused.
	EXPECT_FALSE(GetMouseWorldCoords(&sX, &sY));
	EXPECT_EQ(sX, 0);
	EXPECT_EQ(sY, 0);
}

TEST_F(IsometricScreenFixture, MouseWorldCoordsApplyRenderOffsetAndBounds)
{
	gViewportRegion.uiFlags = MSYS_MOUSE_IN_AREA;

	// Mouse at viewport centre: offsets (0, 0 + 10) [+10 vertical bias].
	gViewportRegion.MouseXPos = 400;
	gViewportRegion.MouseYPos = 300;
	INT16 sX = 0, sY = 0;
	ASSERT_TRUE(GetMouseWorldCoords(&sX, &sY));
	// FromScreenToCell(0, 10) = ((0+20+2)/4, (20-0+2)/4) = (5, 5); + render centre (10, 20).
	EXPECT_EQ(sX, 15);
	EXPECT_EQ(sY, 25);

	// Way outside the world pixel range: refused and zeroed.
	gViewportRegion.MouseXPos = -1000;
	gViewportRegion.MouseYPos = -1000;
	EXPECT_FALSE(GetMouseWorldCoords(&sX, &sY));
}

TEST_F(IsometricScreenFixture, MouseXYDividesByCellSize)
{
	gViewportRegion.uiFlags = MSYS_MOUSE_IN_AREA;
	gViewportRegion.MouseXPos = 400;
	gViewportRegion.MouseYPos = 300;

	INT16 sCellX = 0, sCellY = 0;
	ASSERT_TRUE(GetMouseXY(&sCellX, &sCellY));
	// World (15, 25) -> cell (1, 2).
	EXPECT_EQ(sCellX, 1);
	EXPECT_EQ(sCellY, 2);

	// Remainder variant additionally reports intra-cell pixel offsets.
	INT16 sWorldX = 0, sWorldY = 0;
	ASSERT_TRUE(GetMouseXYWithRemainder(&sCellX, &sCellY, &sWorldX, &sWorldY));
	EXPECT_EQ(sCellX, 1);
	EXPECT_EQ(sCellY, 2);
	EXPECT_EQ(sWorldX, 5); // 15 - 1*10
	EXPECT_EQ(sWorldY, 5); // 25 - 2*10
}

TEST_F(IsometricScreenFixture, MouseWorldCoordsInCenterAddsHalfCell)
{
	gViewportRegion.uiFlags = MSYS_MOUSE_IN_AREA;
	gViewportRegion.MouseXPos = 400;
	gViewportRegion.MouseYPos = 300;

	INT16 sX = 0, sY = 0;
	ASSERT_TRUE(GetMouseWorldCoordsInCenter(&sX, &sY));
	// Cell (1,2) * 10 + 10/2.
	EXPECT_EQ(sX, 15);
	EXPECT_EQ(sY, 25);
}

TEST_F(IsometricScreenFixture, MouseMapPosCachesPerGameCycle)
{
	gViewportRegion.uiFlags = MSYS_MOUSE_IN_AREA;
	gViewportRegion.MouseXPos = 400;
	gViewportRegion.MouseYPos = 300;
	guiGameCycleCounter = 1;

	INT32 sMapPos = 0;
	ASSERT_TRUE(GetMouseMapPos(&sMapPos));
	EXPECT_EQ(sMapPos, 2 * 16 + 1); // cell (1,2)

	// Same frame + position: the cached value must come back even if the
	// mouse moved (that is the whole point of the per-frame cache).
	gViewportRegion.MouseXPos = 600;
	gViewportRegion.MouseYPos = 500;
	ASSERT_TRUE(GetMouseMapPos(&sMapPos));
	EXPECT_EQ(sMapPos, 2 * 16 + 1); // still the stale cached value

	// A new frame forces recomputation.
	guiGameCycleCounter = 2;
	gViewportRegion.MouseXPos = 500;
	gViewportRegion.MouseYPos = 400;
	ASSERT_TRUE(GetMouseMapPos(&sMapPos));
	// Offsets (100, 110) -> FromScreenToCell (80, 30) -> world (90, 50) ->
	// cell (9, 5).
	EXPECT_EQ(sMapPos, 5 * 16 + 9);
}

TEST_F(IsometricScreenFixture, MapPosOutsideWorldAfterMouseMove)
{
	gViewportRegion.uiFlags = MSYS_MOUSE_IN_AREA;
	gViewportRegion.MouseXPos = 790;
	gViewportRegion.MouseYPos = 590;
	guiGameCycleCounter = 10;

	// Screen (790,590) offsets (390,300) -> FromScreenToCell (248,53) ->
	// world start (258,73) exceeds the 160px world width, so GetMouseXY
	// fails and the map position is zeroed.
	INT32 sMapPos = 0;
	EXPECT_FALSE(GetMouseMapPos(&sMapPos));
	EXPECT_EQ(sMapPos, 0);
}

// GridNoOnVisibleWorldTile reads world heights, so the visibility tests need
// a real level-data block; AreInMeanwhile() above is stubbed to FALSE.
namespace
{
	class IsometricVisibilityFixture : public IsometricScreenFixture
	{
	protected:
		void SetUp() override
		{
			IsometricScreenFixture::SetUp();
			memset(m_MapData, 0, sizeof(m_MapData));
			gpWorldLevelData = m_MapData;
			gMapInformation.sCenterGridNo = 8 * 16 + 8;
			m_MapData[8 * 16 + 8].sHeight = 5; // world-centre height
			gbWorldSectorZ = 0;
		}

		void TearDown() override
		{
			gpWorldLevelData = nullptr;
			gbWorldSectorZ = 0;
		}

	protected:
		MAP_ELEMENT m_MapData[256];
	};
}

TEST_F(IsometricVisibilityFixture, SectorZNonZeroBypassesHeightCheck)
{
	// On upper levels every in-viewport tile counts, whatever its height.
	m_MapData[100].sHeight = 99;
	gbWorldSectorZ = 1;
	EXPECT_TRUE(GridNoOnVisibleWorldTile(100));
}

TEST_F(IsometricVisibilityFixture, HeightMustMatchWorldCentre)
{
	// (9,9) -> centred on screen, well inside the visible rect; centre
	// height is 5.
	m_MapData[9 * 16 + 9].sHeight = 5;
	EXPECT_TRUE(GridNoOnVisibleWorldTile(9 * 16 + 9));

	m_MapData[9 * 16 + 9].sHeight = 6;
	EXPECT_FALSE(GridNoOnVisibleWorldTile(9 * 16 + 9));
}

TEST_F(IsometricVisibilityFixture, OutsideViewportIsNeverVisible)
{
	// Cell (0,15) = gridno 240 projects to absolute screen (100,290) with the
	// default rect, which is visible. Shrink the right/bottom bounds instead
	// so the visible x-window narrows to [30, gsTRX-gsTLX-30] = [30,70].
	SetScreenGlobal(10, 100); // gsTRX
	SetScreenGlobal(11, 200); // gsBLY

	m_MapData[240].sHeight = 5; // height matches the centre
	EXPECT_FALSE(GridNoOnVisibleWorldTile(240));
}

// ---------------------------------------------------------------------------
// 4K-range pins (4K plan, P2/P5 safety net). The viewport globals are INT16
// and the tile projection multiplies by 2, so full-map (160 cells = 1600
// world px) screen coordinates reach ±3200 — inside INT16, but only just.
// These tests pin that headroom BEFORE any zoom scaling (stopper S3) lands,
// so a zoom/4K refactor that overflows the intermediates fails here first.
// ---------------------------------------------------------------------------
namespace
{
	// 3840x2160 viewport with a symmetric top-left corner.
	void Set4KViewport(INT16 renderCenterX, INT16 renderCenterY)
	{
		SetScreenGlobal(0, 0);       // gsVIEWPORT_START_X
		SetScreenGlobal(1, 3840);    // gsVIEWPORT_END_X
		SetScreenGlobal(2, 0);       // gsVIEWPORT_START_Y
		SetScreenGlobal(3, 2160);    // gsVIEWPORT_END_Y
		SetScreenGlobal(4, renderCenterX); // gsRenderCenterX
		SetScreenGlobal(5, renderCenterY); // gsRenderCenterY
		SetScreenGlobal(8, 0);       // gsTLX
		SetScreenGlobal(9, 0);       // gsTLY
		SetScreenGlobal(10, 3840);   // gsTRX
		SetScreenGlobal(11, 2160);   // gsBLY
		SetScreenGlobal(12, 1920);   // gsCX
		SetScreenGlobal(13, 1080);   // gsCY
	}
}

TEST_F(IsometricScreenFixture, Viewport4KCenterMapsToRenderCenter)
{
	Set4KViewport(777, 333);

	INT16 sWorldX = 0, sWorldY = 0;
	// Offsets (1920 - 3840/2, 1080 - 2160/2) = (0, 0) -> cell (0, 0).
	GetScreenXYWorldCoords(1920, 1080, &sWorldX, &sWorldY);
	EXPECT_EQ(sWorldX, 777);
	EXPECT_EQ(sWorldY, 333);
}

TEST_F(IsometricScreenFixture, MouseWorldCoordsAt4KViewportCenterAndCorner)
{
	// 160x160 map -> 1600x1600 world-pixel bounds.
	guiWorldCols = 160;
	guiWorldRows = 160;
	Set4KViewport(800, 800);
	gViewportRegion.uiFlags = MSYS_MOUSE_IN_AREA;

	// Centre: offsets (0, +10) -> cell (5, 5) -> world (805, 805), inside.
	gViewportRegion.MouseXPos = 1920;
	gViewportRegion.MouseYPos = 1080;
	INT16 sX = 0, sY = 0;
	ASSERT_TRUE(GetMouseWorldCoords(&sX, &sY));
	EXPECT_EQ(sX, 805);
	EXPECT_EQ(sY, 805);

	// Far corner: offsets (1920, 1090) -> cell (1025, 65) -> world
	// (1825, 865); X exceeds the 1600px world -> refused.
	gViewportRegion.MouseXPos = 3840;
	gViewportRegion.MouseYPos = 2160;
	EXPECT_FALSE(GetMouseWorldCoords(&sX, &sY));
}

TEST_F(IsometricScreenFixture, FullMapProjectionRoundTripsInsideINT16)
{
	// World-pixel extremes of a 160-cell map project to screen ±3200 via the
	// 2x-isometric formula; the +2 bias round-trips exactly at these
	// magnitudes (integer trunc of x.5 toward zero for non-negative x).
	const struct { INT16 x; INT16 y; } cCorners[] =
	{
		{ 1600, 0 }, { 0, 1600 }, { 1600, 1600 }, { 800, 800 }, { 1, 1 },
	};
	for (const auto& c : cCorners)
	{
		INT16 sScreenX = 0, sScreenY = 0;
		FromCellToScreenCoordinates(c.x, c.y, &sScreenX, &sScreenY);
		INT16 rtX = 0, rtY = 0;
		FromScreenToCellCoordinates(sScreenX, sScreenY, &rtX, &rtY);
		EXPECT_EQ(rtX, c.x) << "corner " << c.x << "," << c.y;
		EXPECT_EQ(rtY, c.y) << "corner " << c.x << "," << c.y;
	}

	// Mid-range sweep: (4x+2)/4 truncs to x for every non-negative x, so the
	// round trip must be exact across the whole range.
	for (INT16 x = 0; x <= 400; x += 10)
	{
		for (INT16 y = 0; y <= 400; y += 10)
		{
			INT16 sScreenX = 0, sScreenY = 0;
			FromCellToScreenCoordinates(x, y, &sScreenX, &sScreenY);
			INT16 rtX = 0, rtY = 0;
			FromScreenToCellCoordinates(sScreenX, sScreenY, &rtX, &rtY);
			ASSERT_EQ(rtX, x) << "x=" << x;
			ASSERT_EQ(rtY, y) << "y=" << y;
		}
	}
}

TEST_F(IsometricScreenFixture, CenterCellProjectsTo4KScreenCenter)
{
	Set4KViewport(800, 800);
	gCenterWorldX = 800;
	gCenterWorldY = 800;
	guiWorldCols = 160;
	guiWorldRows = 160;

	// Cell (80,80) = world pixel (800,800) = world centre: zero distance ->
	// lands exactly on (gsCX - gsTLX, gsCY - gsTLY).
	INT16 sx = 0, sy = 0;
	GetWorldXYAbsoluteScreenXY(80, 80, &sx, &sy);
	EXPECT_EQ(sx, 1920);
	EXPECT_EQ(sy, 1080);
}

TEST_F(IsometricScreenFixture, ScreenCoordsToGridNoAt4KCenter)
{
	Set4KViewport(800, 800);
	gCenterWorldX = 800;
	gCenterWorldY = 800;
	guiWorldCols = 160;
	guiWorldRows = 160;

	// Viewport centre -> cell (80,80) -> row 80, col 80 of the 160-wide map.
	INT32 sMapPos = 0;
	GetScreenXYGridNo(1920, 1080, &sMapPos);
	EXPECT_EQ(sMapPos, 80 * 160 + 80);
}