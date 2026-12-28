// Tests for the exit-grid table layer in TileEngine/Exit Grids.cpp:
// table add/replace/recycle-slot bookkeeping, shadow-node flag lookup,
// removal, sector-change attempt and the closest-exit search.
//
// gpWorldLevelData / guiWorldCols / guiWorldRows come from the
// TileDatabaseIndex.cpp TU; render/Tactical globals from IsometricGeometry.cpp.
// The shadow layer is faked with real LEVELNODE chains so the production
// flag writes (LEVELNODE_EXITGRID | LEVELNODE_HIDDEN) stay observable.

// Mirror Exit Grids.cpp's include set for identical declarations.
#include "DEBUG.H"
#include "worlddef.h"
#include "worldman.h"
#include "Exit Grids.h"
#include "Editor Undo.h"
#include "strategicmap.h"
#include "Strategic Movement.h"
#include "message.h"
#include "PATHAI.H"
#include "Animation Control.h"
#include "Sys Globals.h"
#include "SaveLoadMap.h"
#include "Text.h"
#include "BufferMan.h"

#include <gtest/gtest.h>

// Table globals are defined in Exit Grids.cpp but not exposed by its header.
extern BOOLEAN gfLoadingExitGrids;
extern EXITGRID *ExitGridTable;
extern UINT16 gusNumExitGrids;

// --- Stubs for symbols referenced only by untested Exit Grids.cpp paths ---

// Save/SaveExitGrids: no real file I/O in tests.
BOOLEAN FileWrite(HWFILE, const void*, UINT32, UINT32*) { return TRUE; }

// MAPTRANSLATION ctor/dtor/getters live in worlddef.cpp, which is not linked.
MAPTRANSLATION gMapTrn;
MAPTRANSLATION::MAPTRANSLATION() : fTrn(FALSE), iTrnFromRows(0), iTrnFromCols(0),
	iTrnToRows(0), iTrnToCols(0), iResizeTrnFromRows(0), iResizeTrnFromCols(0),
	iResizeTrnToRows(0), iResizeTrnToCols(0) {}
MAPTRANSLATION::~MAPTRANSLATION() {}
void MAPTRANSLATION::GetTrnCnt(INT32& cnt) { cnt = 0; }

// FindGridNoFromSweetSpotCloseToExitGrid: pathing is out of scope.
INT32 FindBestPath(SOLDIERTYPE*, INT32, INT8, INT16, INT8, UINT8) { return NOWHERE; }

#include <deque>
#include <list>
#include <map>
#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// Link stubs. Everything below is referenced by untested code paths of Exit
// Grids.cpp (sector movement, tactical messages, pathing) or by the shadow
// layer this file fakes.
// ---------------------------------------------------------------------------
namespace
{
	struct ExitGridStubState
	{
		std::vector<std::string> Calls;
		BOOLEAN ShadowAllocFail = FALSE;

		void Reset()
		{
			Calls.clear();
			ShadowAllocFail = FALSE;
		}

		int CountCalls(const std::string &prefix) const
		{
			int count = 0;
			for (const std::string &call : Calls)
			{
				if (call.compare(0, prefix.size(), prefix) == 0)
				{
					++count;
				}
			}
			return count;
		}
	};

	ExitGridStubState gExitStub;
}

BOOLEAN gfEditMode = FALSE;
INT16 gWorldSectorX = 2;
INT16 gWorldSectorY = 3;
INT16 gubNPCAPBudget = 0;
UINT8 gubNPCDistLimit = 0;
BOOLEAN gfPlotPathToExitGrid = FALSE;

// Message table placeholder; every MSG_* slot the code reads stays empty.
STR16 s_FakeMessageStrings[8192] = {};
STR16 *pMessageStrings = &s_FakeMessageStrings[0];

// Pool for the faked shadow nodes (test-lifetime only; deque keeps
// element addresses stable so pShadowHead stays valid as the pool grows).
std::deque<LEVELNODE> *gp_ShadowNodePool = nullptr;

BOOLEAN AddShadowToHead(INT32 iMapIndex, UINT16 /*usIndex*/)
{
	gExitStub.Calls.push_back("AddShadow(" + std::to_string(iMapIndex) + ")");
	if (gExitStub.ShadowAllocFail)
	{
		return FALSE;
	}
	gp_ShadowNodePool->emplace_back(LEVELNODE{});
	LEVELNODE &node = gp_ShadowNodePool->back();
	node.pNext = gpWorldLevelData[iMapIndex].pShadowHead;
	node.uiFlags = 0;
	gpWorldLevelData[iMapIndex].pShadowHead = &node;
	return TRUE;
}

BOOLEAN RemoveAllShadowsOfTypeRange(INT32 iMapIndex, UINT32 fStartType, UINT32 fEndType)
{
	gExitStub.Calls.push_back("RemoveShadows(" + std::to_string(iMapIndex) + "," +
		std::to_string(fStartType) + "," + std::to_string(fEndType) + ")");
	// Production removal semantics are out of scope; just detach the chain.
	gpWorldLevelData[iMapIndex].pShadowHead = nullptr;
	return TRUE;
}

void AddExitGridToMapTempFile(INT32 usGridNo, EXITGRID *, INT16, INT16, UINT8)
{
	gExitStub.Calls.push_back("MapTempFile(" + std::to_string(usGridNo) + ")");
}

void MoveAllGroupsInCurrentSectorToSector(UINT8 ubSectorX, UINT8 ubSectorY, UINT8 ubSectorZ)
{
	gExitStub.Calls.push_back("MoveAllGroups(" + std::to_string(ubSectorX) + "," +
		std::to_string(ubSectorY) + "," + std::to_string(ubSectorZ) + ")");
}

BOOLEAN SetCurrentWorldSector(INT16 sMapX, INT16 sMapY, INT8 bMapZ)
{
	gExitStub.Calls.push_back("SetSector(" + std::to_string(sMapX) + "," +
		std::to_string(sMapY) + "," + std::to_string(bMapZ) + ")");
	return TRUE;
}

void ScreenMsg(UINT16, UINT8, const CHAR16 *, ...) {}

INT16 GetDirectionToGridNoFromGridNo(INT32, INT32) { return 0; }

// ---------------------------------------------------------------------------
// Fixture: 16x16 world, fresh exit-grid table, pooled shadow nodes.
// ---------------------------------------------------------------------------
namespace
{
	class ExitGridFixture : public ::testing::Test
	{
	protected:
		void SetUp() override
		{
			guiWorldCols = 16;
			guiWorldRows = 16;
			m_MapData = new MAP_ELEMENT[256]{};
			gpWorldLevelData = m_MapData;
			m_ShadowPool.clear();
			gp_ShadowNodePool = &m_ShadowPool;
			TrashExitGridTable();
			gExitStub.Reset();
			gfLoadingExitGrids = FALSE;
			gfOverrideInsertionWithExitGrid = FALSE;
			gfEditMode = FALSE;
			gbWorldSectorZ = 0;
		}

		void TearDown() override
		{
			TrashExitGridTable();
			gpWorldLevelData = nullptr;
			delete[] m_MapData;
			m_MapData = nullptr;
			gp_ShadowNodePool = nullptr;
			guiWorldCols = 0;
			guiWorldRows = 0;
			gExitStub.Reset();
		}

		// Seed a table entry without touching the shadow layer.
		void SeedExitGrid(INT32 iMapIndex, UINT8 gotoX, UINT8 gotoY, UINT8 gotoZ)
		{
			EXITGRID grid;
			grid.iMapIndex = iMapIndex;
			grid.usGridNo = 100;
			grid.ubGotoSectorX = gotoX;
			grid.ubGotoSectorY = gotoY;
			grid.ubGotoSectorZ = gotoZ;
			AddExitGridToWorld(iMapIndex, &grid);
		}

		MAP_ELEMENT *m_MapData = nullptr;
		std::deque<LEVELNODE> m_ShadowPool;
	};
}

// ---------------------------------------------------------------------------
// Table bookkeeping
// ---------------------------------------------------------------------------

TEST_F(ExitGridFixture, GetExitGridReportsMissingAndPresent)
{
	EXITGRID grid;
	EXPECT_FALSE(GetExitGrid(40, &grid));

	SeedExitGrid(40, 5, 6, 7);
	EXPECT_TRUE(GetExitGrid(40, &grid));
	EXPECT_EQ(grid.ubGotoSectorX, 5);
	EXPECT_EQ(grid.ubGotoSectorY, 6);
	EXPECT_EQ(grid.ubGotoSectorZ, 7);
}

TEST_F(ExitGridFixture, AddExitGridToWorldAppendsAndSetsMapIndex)
{
	EXITGRID grid;
	grid.iMapIndex = NOWHERE; // must be overwritten
	grid.usGridNo = 55;
	AddExitGridToWorld(60, &grid);

	EXPECT_EQ(grid.iMapIndex, 60); // the input struct gets stamped too
	EXITGRID stored;
	ASSERT_TRUE(GetExitGrid(60, &stored));
	EXPECT_EQ(stored.usGridNo, 55);
	EXPECT_EQ(gusNumExitGrids, 1);
}

TEST_F(ExitGridFixture, AddExitGridRecyclesRemovedSlot)
{
	SeedExitGrid(50, 1, 1, 0);
	RemoveExitGridFromWorld(50);

	// The freed slot carries NOWHERE; the next add must reuse it instead of
	// growing the table.
	SeedExitGrid(60, 2, 2, 0);
	EXITGRID grid;
	EXPECT_TRUE(GetExitGrid(60, &grid));
	EXPECT_EQ(gusNumExitGrids, 1);
}

TEST_F(ExitGridFixture, AddExitGridToWorldOverwritesExistingMapEntry)
{
	SeedExitGrid(70, 1, 1, 0);
	SeedExitGrid(70, 9, 9, 9); // same map: replace, do not append

	EXITGRID grid;
	ASSERT_TRUE(GetExitGrid(70, &grid));
	EXPECT_EQ(grid.ubGotoSectorX, 9);
	EXPECT_EQ(gusNumExitGrids, 1);
}

// ---------------------------------------------------------------------------
// Shadow-node flag lookup
// ---------------------------------------------------------------------------

TEST_F(ExitGridFixture, ExitGridAtGridNoScansShadowChain)
{
	// No shadow layer at all.
	EXPECT_FALSE(ExitGridAtGridNo(80));

	// Plain shadow: node without the exit-grid flag.
	AddShadowToHead(80, MOCKFLOOR1);
	EXPECT_FALSE(ExitGridAtGridNo(80));

	// Planting the flag flips the answer and hands back the same node.
	LEVELNODE *pNode = gpWorldLevelData[80].pShadowHead;
	ASSERT_NE(pNode, nullptr);
	pNode->uiFlags |= LEVELNODE_EXITGRID;
	EXPECT_TRUE(ExitGridAtGridNo(80));
	LEVELNODE *pFound = nullptr;
	ASSERT_TRUE(GetExitGridLevelNode(80, &pFound));
	EXPECT_EQ(pFound, pNode);
}

TEST_F(ExitGridFixture, AddExitGridToWorldCreatesFlaggedShadow)
{
	SeedExitGrid(81, 1, 1, 0);

	// Production created the shadow node and set EXITGRID|HIDDEN on it.
	LEVELNODE *pNode = nullptr;
	ASSERT_TRUE(GetExitGridLevelNode(81, &pNode));
	EXPECT_TRUE(pNode->uiFlags & LEVELNODE_EXITGRID);
	EXPECT_TRUE(pNode->uiFlags & LEVELNODE_HIDDEN);
	EXPECT_EQ(gExitStub.CountCalls("MapTempFile(81)"), 1); // save hook fired
}

TEST_F(ExitGridFixture, AddExitGridSkipsTempFileWhileLoading)
{
	gfLoadingExitGrids = TRUE; // map rebuild in progress
	SeedExitGrid(82, 1, 1, 0);
	EXPECT_EQ(gExitStub.CountCalls("MapTempFile"), 0);
}

TEST_F(ExitGridFixture, RemoveExitGridDetachesShadowAndMarksSlot)
{
	SeedExitGrid(83, 1, 1, 0);
	gExitStub.Reset();

	RemoveExitGridFromWorld(83);
	EXPECT_EQ(gExitStub.CountCalls("RemoveShadows(83,"), 1);
	// Shadow chain detached and table slot marked unused.
	EXPECT_FALSE(ExitGridAtGridNo(83));
	EXITGRID grid;
	EXPECT_FALSE(GetExitGrid(83, &grid));

	// Unknown map: nothing happens.
	gExitStub.Reset();
	RemoveExitGridFromWorld(84);
	EXPECT_EQ(gExitStub.Calls.size(), 0u);
}

// ---------------------------------------------------------------------------
// TrashExitGridTable
// ---------------------------------------------------------------------------

TEST_F(ExitGridFixture, TrashResetsTable)
{
	SeedExitGrid(90, 1, 1, 0);
	TrashExitGridTable();

	EXITGRID grid;
	EXPECT_FALSE(GetExitGrid(90, &grid));
 EXPECT_EQ(ExitGridTable, nullptr);
	EXPECT_EQ(gusNumExitGrids, 0);
}

// ---------------------------------------------------------------------------
// AttemptToChangeFloorLevel
// ---------------------------------------------------------------------------

TEST_F(ExitGridFixture, FloorChangeRefusesAtWorldEdges)
{
	gbWorldSectorZ = 0;
	AttemptToChangeFloorLevel(-1); // can't go up from ground level
	EXPECT_EQ(gExitStub.Calls.size(), 0u);

	gbWorldSectorZ = 3;
	AttemptToChangeFloorLevel(1); // can't go down from basement
	EXPECT_EQ(gExitStub.Calls.size(), 0u);

	// Anything outside +/-1 is ignored silently.
	gbWorldSectorZ = 1;
	AttemptToChangeFloorLevel(5);
	EXPECT_EQ(gExitStub.Calls.size(), 0u);
}

TEST_F(ExitGridFixture, FloorChangeMovesGroupsToMatchingExitGrid)
{
	gbWorldSectorZ = 1;
	SeedExitGrid(30, 2, 3, 0); // exit grid leading to Z=0

	AttemptToChangeFloorLevel(-1);

	// Target level 0: sectors moved, level entered, override cleared.
 EXPECT_EQ(gExitStub.CountCalls("MoveAllGroups(2,3,0)"), 1);
	EXPECT_EQ(gExitStub.CountCalls("SetSector(2,3,0)"), 1);
	EXPECT_FALSE(gfOverrideInsertionWithExitGrid);
}

// ---------------------------------------------------------------------------
// FindClosestExitGrid (the soldier pointer is dead weight in the body)
// ---------------------------------------------------------------------------

TEST_F(ExitGridFixture, FindClosestExitGridPrefersNearGrid)
{
	// Row 6 of the 16-wide grid: 96..111.
	SeedExitGrid(105, 1, 1, 0); // 5 cells east of 100
	SeedExitGrid(101, 1, 1, 0); // 1 cell east  -> nearest

	EXPECT_EQ(FindClosestExitGrid(nullptr, 100, 2), 101);
}

TEST_F(ExitGridFixture, FindClosestExitGridReturnsNowhereWhenEmpty)
{
	EXPECT_EQ(FindClosestExitGrid(nullptr, 100, 2), NOWHERE);
}

// ---------------------------------------------------------------------------
// EXITGRID value semantics
// ---------------------------------------------------------------------------

TEST(ExitGridValueTest, DefaultsAndOldFormatAssignment)
{
	EXITGRID grid;
	EXPECT_EQ(grid.iMapIndex, -1);
	EXPECT_EQ(grid.usGridNo, 0);
	EXPECT_EQ(grid.ubGotoSectorX, 1);
	EXPECT_EQ(grid.ubGotoSectorY, 1);
	EXPECT_EQ(grid.ubGotoSectorZ, 0);

	_OLD_EXITGRID old;
	old.sMapIndex = 12;
	old.usGridNo = 34;
	old.ubGotoSectorX = 5;
	old.ubGotoSectorY = 6;
	old.ubGotoSectorZ = 7;

	grid = old;
	EXPECT_EQ(grid.iMapIndex, 12);
	EXPECT_EQ(grid.usGridNo, 34);
	EXPECT_EQ(grid.ubGotoSectorX, 5);
	EXPECT_EQ(grid.ubGotoSectorY, 6);
	EXPECT_EQ(grid.ubGotoSectorZ, 7);
}

TEST(ExitGridValueTest, EqualComparesGridNoAndSector)
{
	EXITGRID a;
	EXITGRID b;
	EXPECT_TRUE(a.Equal(b));
	b.ubGotoSectorZ = 2;
	EXPECT_FALSE(a.Equal(b));
}

// ---------------------------------------------------------------------------
// Shadow-node interaction (batch 7)
// ---------------------------------------------------------------------------

TEST_F(ExitGridFixture, GetExitGridLevelNodeFindsFlaggedNode)
{
	SeedExitGrid(50, 1, 1, 0);

	LEVELNODE *pNode = nullptr;
	ASSERT_TRUE(GetExitGridLevelNode(50, &pNode));
	ASSERT_NE(pNode, nullptr);
	EXPECT_TRUE(pNode->uiFlags & LEVELNODE_EXITGRID);
	EXPECT_TRUE(pNode->uiFlags & LEVELNODE_HIDDEN);
}

TEST_F(ExitGridFixture, GetExitGridLevelNodeScansPastPlainNodes)
{
	// One unflagged shadow from unrelated traffic, then the exit grid.
	m_ShadowPool.emplace_back(LEVELNODE{});
	LEVELNODE &plain = m_ShadowPool.back();
	plain.uiFlags = 0;
	plain.pNext = gpWorldLevelData[51].pShadowHead;
	gpWorldLevelData[51].pShadowHead = &plain;

	SeedExitGrid(51, 1, 1, 0); // prepends its own flagged shadow
	// The production AddShadowToHead also puts the new node at the head, and
	// the previous one becomes pNext.
	SeedExitGrid(51, 2, 2, 0); // second add: existing flagged shadow found, none added

	LEVELNODE *pNode = nullptr;
	ASSERT_TRUE(GetExitGridLevelNode(51, &pNode));
	EXPECT_EQ(pNode->uiFlags & (LEVELNODE_EXITGRID | LEVELNODE_HIDDEN),
		LEVELNODE_EXITGRID | LEVELNODE_HIDDEN);
}

TEST_F(ExitGridFixture, GetExitGridLevelNodeMissingChainIsFalse)
{
	LEVELNODE *pNode = reinterpret_cast<LEVELNODE *>(0x1);
	EXPECT_FALSE(GetExitGridLevelNode(52, &pNode));
}

TEST_F(ExitGridFixture, HiddenOnlyShadowIsNotAnExitGrid)
{
	// A plain shadow carrying HIDDEN (e.g. a parked node) must not be
	// mistaken for an exit grid by the flag scan.
	m_ShadowPool.emplace_back(LEVELNODE{});
	LEVELNODE &node = m_ShadowPool.back();
	node.uiFlags = LEVELNODE_HIDDEN;
	gpWorldLevelData[53].pShadowHead = &node;
	EXPECT_FALSE(ExitGridAtGridNo(53));
}

TEST_F(ExitGridFixture, SecondAddOnMapSkipsShadowAndTempFile)
{
	SeedExitGrid(60, 1, 1, 0);
	int addsBefore = gExitStub.CountCalls("AddShadow(");
	int tempsBefore = gExitStub.CountCalls("MapTempFile(");

	SeedExitGrid(60, 2, 2, 0); // same map index again
	// Overwrite path: the existing flagged shadow is found, so neither the
	// shadow pool nor the temp-file record fires (both live inside the
	// shadow-creation branch).
	EXPECT_EQ(gExitStub.CountCalls("AddShadow("), addsBefore);
	EXPECT_EQ(gExitStub.CountCalls("MapTempFile("), tempsBefore);

	EXITGRID grid;
	ASSERT_TRUE(GetExitGrid(60, &grid));
	EXPECT_EQ(grid.ubGotoSectorX, 2); // overwritten value wins
}

TEST_F(ExitGridFixture, EditorModeSkipsTempFileOnly)
{
	gfEditMode = TRUE;
	SeedExitGrid(61, 1, 1, 0);
	EXPECT_EQ(gExitStub.CountCalls("MapTempFile("), 0);
	// Shadow and table bookkeeping still happen in edit mode.
	EXPECT_EQ(gExitStub.CountCalls("AddShadow("), 1);
	EXITGRID grid;
	EXPECT_TRUE(GetExitGrid(61, &grid));
}

TEST_F(ExitGridFixture, AddStampsMapIndexIntoCallerStruct)
{
	EXITGRID grid;
	grid.iMapIndex = -99; // must be corrected by the production function
	grid.usGridNo = 200;
	AddExitGridToWorld(70, &grid);
	EXPECT_EQ(grid.iMapIndex, 70);

	EXITGRID stored;
	ASSERT_TRUE(GetExitGrid(70, &stored));
	EXPECT_EQ(stored.iMapIndex, 70);
	EXPECT_EQ(stored.usGridNo, 200);
}

TEST_F(ExitGridFixture, FloorChangeWithoutMatchingTargetDoesNotMove)
{
	// Table entry exists but its gotoZ does not match the requested level:
	// sector Z 1 + (+1) looks for gotoZ 2, the entry offers 3.
	SeedExitGrid(80, 1, 1, 3);
	gbWorldSectorZ = 1;
	AttemptToChangeFloorLevel(+1);
	EXPECT_EQ(gExitStub.CountCalls("MoveAllGroups("), 0);
	EXPECT_EQ(gExitStub.CountCalls("SetSector("), 0);
}