// Tests for the tile database accessor math in TileEngine/tiledef.cpp:
// type/flag/region lookups and the 1-based sub-index <-> tile-index
// conversions the whole world editor and PATHAI stack on top of.
//
// A synthetic mini database is installed into the real globals
// (gTileDatabase / gTileTypeStartIndex); no tileset XML or video runtime
// is involved, so CreateTileDatabase stays out of the picture.

// Also covers the SetLandIndex land-layer decision family: with the
// world-layer stubs turned into stateful fakes, the routing decisions
// (delete / add-to-head / replace / insert-above) become observable.

#include <gtest/gtest.h>

#include <cstring>
#include <deque>
#include <list>
#include <map>
#include <string>
#include <vector>

#include "tiledef.h"
#include "worlddef.h"  // required before worldman.h (LEVELNODE et al.)
#include "worldman.h"

// ---------------------------------------------------------------------------
// Globals the accessors read. gTileDatabase and gTileTypeStartIndex are
// defined by tiledef.cpp itself; the three below normally live in TileDat.cpp
// (not linked here), so the test binary provides them.
// ---------------------------------------------------------------------------
INT32 giNumberOfTiles = 0;
INT32 giNumberOfTileTypes = 0;
UINT8 gTileTypeLogicalHeight[NUMBEROFTILETYPES] = {};

// ---------------------------------------------------------------------------
// Land-layer fakes: tiledef.cpp's SetLandIndex family calls into the world
// layer (worldman.cpp), which stays out of the headless tests. The stubs
// below keep stateful per-map-index land lists plus a call log, so the
// routing decisions made inside SetLandIndex become observable to the tests.
// ---------------------------------------------------------------------------
namespace
{
	struct LandLayerFake
	{
		std::map<INT32, std::list<UINT16>> Layers;
		std::vector<std::string> Calls;

		void Reset()
		{
			Layers.clear();
			Calls.clear();
		}

		// Number of recorded calls whose description starts with 'prefix'.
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

	LandLayerFake gLandFake;
}

namespace
{
	// Shared helper: find the tile index stored in the fake layer whose
	// database type matches fType. Returns false when absent.
	bool FakeLayerTypeExists(INT32 iMapIndex, UINT32 fType, UINT16 *pusLandIndex)
	{
		auto it = gLandFake.Layers.find(iMapIndex);
		if (it == gLandFake.Layers.end())
		{
			return false;
		}
		for (UINT16 usIndex : it->second)
		{
			UINT32 uiType = 0;
			if (GetTileType(usIndex, &uiType) && uiType == fType)
			{
				*pusLandIndex = usIndex;
				return true;
			}
		}
		return false;
	}
}

BOOLEAN RemoveLand(INT32 iMapIndex, UINT16 usIndex)
{
	gLandFake.Calls.push_back("Remove(" + std::to_string(iMapIndex) + "," + std::to_string(usIndex) + ")");

	auto it = gLandFake.Layers.find(iMapIndex);
	if (it != gLandFake.Layers.end())
	{
		it->second.remove(usIndex); // remove() drops EVERY occurrence
	}
	return TRUE;
}

BOOLEAN AddLandToHead(INT32 iMapIndex, UINT16 usIndex)
{
	gLandFake.Calls.push_back("AddHead(" + std::to_string(iMapIndex) + "," + std::to_string(usIndex) + ")");
	gLandFake.Layers[iMapIndex].push_front(usIndex);
	return TRUE;
}

BOOLEAN TypeExistsInLandLayer(INT32 iMapIndex, UINT32 fType, UINT16 *pusLandIndex)
{
	return FakeLayerTypeExists(iMapIndex, fType, pusLandIndex);
}

BOOLEAN TypeRangeExistsInLandLayer(INT32 iMapIndex, UINT32 fStartType, UINT32 fEndType, UINT16 *pusLandIndex)
{
	// Range probe: any layer tile whose type falls inside the closed range.
	auto it = gLandFake.Layers.find(iMapIndex);
	if (it == gLandFake.Layers.end())
	{
		return FALSE;
	}
	for (UINT16 usIndex : it->second)
	{
		UINT32 uiType = 0;
		if (GetTileType(usIndex, &uiType) && uiType >= fStartType && uiType <= fEndType)
		{
			if (pusLandIndex != nullptr)
			{
				*pusLandIndex = usIndex;
			}
			return TRUE;
		}
	}
	return FALSE;
}

BOOLEAN ReplaceLandIndex(INT32 iMapIndex, UINT16 usOldIndex, UINT16 usNewIndex)
{
	gLandFake.Calls.push_back("Replace(" + std::to_string(iMapIndex) + "," +
		std::to_string(usOldIndex) + "," + std::to_string(usNewIndex) + ")");

	auto it = gLandFake.Layers.find(iMapIndex);
	if (it != gLandFake.Layers.end())
	{
		for (UINT16 &usEntry : it->second)
		{
			if (usEntry == usOldIndex)
			{
				usEntry = usNewIndex;
				break;
			}
		}
	}
	return TRUE;
}

BOOLEAN InsertLandIndexAtLevel(INT32 iMapIndex, UINT16 usIndex, UINT8 ubLevel)
{
	gLandFake.Calls.push_back("Insert(" + std::to_string(iMapIndex) + "," +
		std::to_string(usIndex) + "," + std::to_string(static_cast<int>(ubLevel)) + ")");

	// Level counts nodes from the head; clamp beyond the end (the real
	// worldman guards the insert position; the fake just appends).
	std::list<UINT16> &layer = gLandFake.Layers[iMapIndex];
	auto pos = layer.begin();
	std::advance(pos, static_cast<size_t>(ubLevel) > layer.size() ? layer.size() : static_cast<size_t>(ubLevel));
	layer.insert(pos, usIndex);
	return TRUE;
}

void SetSpecificDatabaseValues(UINT16, UINT16, TILE_ELEMENT *, BOOLEAN, INT32) {}

UINT16 gNumTilesPerType[NUMBEROFTILETYPES] = {};
INT32 guiWorldCols = 0;
INT32 guiWorldRows = 0;
MAP_ELEMENT *gpWorldLevelData = nullptr;
UINT32 gSurfaceMemUsage = 0;
TILE_IMAGERY *gTileSurfaceArray[NUMBEROFTILETYPES] = {};

extern "C" UINT32 guiMemTotal = 0;

namespace
{
	// Synthetic layout: 2 types, tiles [2..4] belong to type 0 starting at
	// index 2, tiles [5..7] to type 1 starting at index 5. Type IDs must be
	// 0/1: gTileTypeStartIndex is indexed by the type value itself.
	constexpr UINT16 kStartType0 = 2;
	constexpr UINT16 kStartType1 = 5;
	constexpr UINT32 kType0 = 0;
	constexpr UINT32 kType1 = 1;

	class TileDatabaseFixture : public ::testing::Test
	{
	protected:
		void SetUp() override
		{
			giNumberOfTiles = 8;
			giNumberOfTileTypes = 2;
			// Zero the whole start table: GetTileType hands raw fType values
			// back to the caller, which indexes this table unsafely.
			memset(gTileTypeStartIndex, 0, sizeof(gTileTypeStartIndex));
			gTileTypeStartIndex[0] = kStartType0;
			gTileTypeStartIndex[1] = kStartType1;
			memset(gTileDatabase, 0, sizeof(TILE_ELEMENT) * 8);
			gTileDatabase[2].fType = kType0;
			gTileDatabase[3].fType = kType0;
			gTileDatabase[4].fType = kType0;
			gTileDatabase[5].fType = kType1;
			gTileDatabase[6].fType = kType1;
			gTileDatabase[7].fType = kType1;
			gTileDatabase[3].uiFlags = 0xBEEF;
			gTileDatabase[3].usRegionIndex = 77;
			gTileTypeLogicalHeight[0] = 4;
			gTileTypeLogicalHeight[1] = 9;
		}

		void TearDown() override
		{
			giNumberOfTiles = 0;
			giNumberOfTileTypes = 0;
		}
	};
}

// ---------------------------------------------------------------------------
// GetTileType / GetTileFlags / GetTileRegionIndex
// ---------------------------------------------------------------------------

TEST_F(TileDatabaseFixture, GetTileTypeReturnsStoredType)
{
	UINT32 uiType = 0;
	EXPECT_TRUE(GetTileType(3, &uiType));
	EXPECT_EQ(uiType, kType0);
	EXPECT_TRUE(GetTileType(5, &uiType));
	EXPECT_EQ(uiType, kType1);
}

TEST_F(TileDatabaseFixture, GetTileTypeRejectsNoTileAndOverflow)
{
	UINT32 uiType = 0;
	EXPECT_FALSE(GetTileType(NO_TILE, &uiType));
	EXPECT_EQ(uiType, 0xffffffffu); // sentinel set before the bounds check
	EXPECT_FALSE(GetTileType(8, &uiType)); // giNumberOfTiles == 8
}

TEST_F(TileDatabaseFixture, GetTileFlagsReturnsStoredFlags)
{
	UINT32 uiFlags = 0;
	EXPECT_TRUE(GetTileFlags(3, &uiFlags));
	EXPECT_EQ(uiFlags, 0xBEEFu);
	EXPECT_FALSE(GetTileFlags(NO_TILE, &uiFlags));
}

TEST_F(TileDatabaseFixture, GetTileRegionIndexReturnsRegion)
{
	UINT16 usRegion = 0;
	EXPECT_TRUE(GetTileRegionIndex(3, usRegion));
	EXPECT_EQ(usRegion, 77);
	EXPECT_FALSE(GetTileRegionIndex(NO_TILE, usRegion));
}

// ---------------------------------------------------------------------------
// Sub-index conversions (database is 0-based, type indices are 1-based)
// ---------------------------------------------------------------------------

TEST_F(TileDatabaseFixture, GetSubIndexFromValidTileIsOneBased)
{
	// Type 0 spans indices 2..4 => sub indices 1..3.
	UINT16 usSub = 0;
	EXPECT_TRUE(GetSubIndexFromTileIndex(2, &usSub));
	EXPECT_EQ(usSub, 1);
	EXPECT_TRUE(GetSubIndexFromTileIndex(4, &usSub));
	EXPECT_EQ(usSub, 3);
}

TEST_F(TileDatabaseFixture, GetSubIndexFromInvalidTileSentinelsAndFails)
{
	// Index 1 stores fType=0 but lies before the type's start; the function
	// trusts the stored type and just computes (would underflow the UINT16).
	// Only NO_TILE/overflow are rejected with the sentinel.
	UINT16 usSub = 0xFFFF;
	EXPECT_FALSE(GetSubIndexFromTileIndex(NO_TILE, &usSub));
	EXPECT_EQ(usSub, 0xFFFFu);
	EXPECT_FALSE(GetSubIndexFromTileIndex(99, &usSub));
	EXPECT_EQ(usSub, 0xFFFFu);
}

TEST_F(TileDatabaseFixture, GetTypeSubIndexFromTileIndexAppliesStartOffset)
{
	// index = start + sub - 1  =>  sub = index - start + 1
	UINT16 usSub = 0;
	EXPECT_TRUE(GetTypeSubIndexFromTileIndex(1, 7, &usSub));
	EXPECT_EQ(usSub, 7 - kStartType1 + 1);
}

TEST_F(TileDatabaseFixture, GetTypeSubIndexClampsInvalidType)
{
	UINT16 usSub = 0;
	EXPECT_FALSE(GetTypeSubIndexFromTileIndex(2, 7, &usSub)); // == NumberOfTileTypes
	EXPECT_EQ(usSub, 0xFFFFu);
}

TEST_F(TileDatabaseFixture, GetTypeSubIndexCharTruncatesToByte)
{
	// The UINT8 overload truncates the raw arithmetic result; pin that the
	// callers relying on the byte-wide variant get the low byte only.
	// Raw value here: 0x102 - start(2) + 1 = 257 -> truncated to 1.
	UINT8 ubSub = 0xEE;
	ASSERT_TRUE(GetTypeSubIndexFromTileIndexChar(0, 0x102, &ubSub));
	EXPECT_EQ(ubSub, 1);
}

TEST_F(TileDatabaseFixture, GetTypeSubIndexCharSentinelsOnInvalidType)
{
	UINT8 ubSub = 0xEE;
	EXPECT_FALSE(GetTypeSubIndexFromTileIndexChar(5, 0, &ubSub));
	EXPECT_EQ(ubSub, 0xFF);
}

TEST_F(TileDatabaseFixture, GetTileIndexFromTypeSubIndexInvertsOffset)
{
	// index = start + sub - 1
	UINT16 usIndex = 0;
	EXPECT_TRUE(GetTileIndexFromTypeSubIndex(1, 3, &usIndex));
	EXPECT_EQ(usIndex, kStartType1 + 3 - 1);

	// No lower-bound validation: sub 0 silently yields start-1 (pin the
	// quirk — world editor code relies on guarding sub itself).
	EXPECT_TRUE(GetTileIndexFromTypeSubIndex(0, 0, &usIndex));
	EXPECT_EQ(usIndex, kStartType0 - 1);
}

TEST_F(TileDatabaseFixture, GetTileIndexFromTypeSubIndexClampsInvalidType)
{
	UINT16 usIndex = 0;
	EXPECT_FALSE(GetTileIndexFromTypeSubIndex(2, 1, &usIndex));
	EXPECT_EQ(usIndex, 0xFFFFu);
}

// ---------------------------------------------------------------------------
// Logical height comparison (movement-cost style checks)
// ---------------------------------------------------------------------------

TEST_F(TileDatabaseFixture, LogicalHeightLookupAndStrictGreater)
{
	UINT8 ubHeight = 0;
	EXPECT_TRUE(GetTileTypeLogicalHeight(0, &ubHeight));
	EXPECT_EQ(ubHeight, 4);

	// LandTypeHeigher is strict: equal heights are NOT higher.
	EXPECT_TRUE(LandTypeHeigher(1, 0));  // 9 > 4
	EXPECT_FALSE(LandTypeHeigher(0, 1)); // 4 > 9 is false
	EXPECT_FALSE(LandTypeHeigher(1, 1)); // 9 > 9 is false
}

// ---------------------------------------------------------------------------
// Land-layer fixtures: synthetic world maps built on a 16x16 grid plus the
// stateful land-layer fake. Tile heights: type 0 = 4 (low), type 1 = 9 (high).
// Map index layout with kCols=16: row = index/16, col = index%16.
// ---------------------------------------------------------------------------
namespace
{
	class LandLayerFixture : public TileDatabaseFixture
	{
	protected:
		void SetUp() override
		{
			TileDatabaseFixture::SetUp();
			gLandFake.Reset();
			guiWorldCols = kCols;
			guiWorldRows = kRows;
			m_MapData = new MAP_ELEMENT[kCols * kRows]{};
			gpWorldLevelData = m_MapData;
		}

		void TearDown() override
		{
			gpWorldLevelData = nullptr;
			delete[] m_MapData;
			m_MapData = nullptr;
			guiWorldCols = 0;
			guiWorldRows = 0;
			gLandFake.Reset();
			TileDatabaseFixture::TearDown();
		}

		// Build one LEVELNODE chain for a single map index; nodes are pooled
		// in a deque (deque insertion never invalidates references).
		void AddLandChain(INT32 iMapIndex, std::initializer_list<UINT16> indices)
		{
			AddChain(m_MapData[iMapIndex], 0, indices); // pLandHead == pLevelNodes[0]
		}

		// Same, but linked into the structure layer (pStructHead ==
		// pLevelNodes[3], per worlddef.h).
		void AddStructChain(INT32 iMapIndex, std::initializer_list<UINT16> indices)
		{
			AddChain(m_MapData[iMapIndex], 3, indices);
		}

	private:
		// Append nodes to the chain rooted at slot `layer` of map index's
		// pLevelNodes[] array (land = 0, structs = 3; pStructHead is the
		// macro pLevelNodes[3]). Tail position is derived from the stored
		// head, so land and struct chains never clobber each other.
		void AddChain(MAP_ELEMENT &mapElem, UINT32 layer, std::initializer_list<UINT16> indices)
		{
			LEVELNODE **ppTail = &mapElem.pLevelNodes[layer];
			while (*ppTail != nullptr)
			{
				ppTail = &(*ppTail)->pNext;
			}
			for (UINT16 usIndex : indices)
			{
				m_ChainNodes.emplace_back();
				LEVELNODE &node = m_ChainNodes.back();
				node.usIndex = usIndex;
				node.pNext = nullptr;
				*ppTail = &node;
				ppTail = &node.pNext;
			}
		}

	public:

		static constexpr INT32 kCols = 16;
		static constexpr INT32 kRows = 16;

		MAP_ELEMENT *m_MapData = nullptr;
		std::deque<LEVELNODE> m_ChainNodes;
	};
}

// ---------------------------------------------------------------------------
// GetTypeLandLevel / GetLandLevelDepth / GetLandHeadType
// ---------------------------------------------------------------------------

TEST_F(LandLayerFixture, GetTypeLandLevelFindsTypeAtPosition)
{
	AddLandChain(100, { 3, 5, 2 }); // type0@0, type1@1, type0@2

	UINT8 ubLevel = 0xFF;
	EXPECT_TRUE(GetTypeLandLevel(100, kType0, &ubLevel));
	EXPECT_EQ(ubLevel, 0);
	EXPECT_TRUE(GetTypeLandLevel(100, kType1, &ubLevel));
	EXPECT_EQ(ubLevel, 1);

	// A type the chain never stores is reported missing.
	EXPECT_FALSE(GetTypeLandLevel(100, 2, &ubLevel));
}

TEST_F(LandLayerFixture, GetTypeLandLevelSkipsNoTileNodesAndEmptyChains)
{
	// NO_TILE nodes are skipped but still consume a level.
	AddLandChain(101, { NO_TILE, 3 });
	UINT8 ubLevel = 0xFF;
	EXPECT_TRUE(GetTypeLandLevel(101, kType0, &ubLevel));
	EXPECT_EQ(ubLevel, 1);

	// Empty chain: FALSE, out-param untouched.
	ubLevel = 0xAB;
	EXPECT_FALSE(GetTypeLandLevel(102, kType0, &ubLevel));
	EXPECT_EQ(ubLevel, 0xAB);
}

TEST_F(LandLayerFixture, GetLandLevelDepthCountsNodes)
{
	AddLandChain(103, { 3, 5, 2 });
	EXPECT_EQ(GetLandLevelDepth(103), 3);
	EXPECT_EQ(GetLandLevelDepth(104), 0); // empty chain
}

TEST_F(LandLayerFixture, GetLandHeadTypeReturnsHeadTileType)
{
	AddLandChain(105, { 5, 3 });
	UINT32 uiType = 0;
	EXPECT_TRUE(GetLandHeadType(105, &uiType));
	EXPECT_EQ(uiType, kType1); // head node holds tile 5 (type 1)
}

// ---------------------------------------------------------------------------
// AnyHeigherLand
// ---------------------------------------------------------------------------

TEST_F(LandLayerFixture, AnyHeigherLandHeadTypeShortCircuits)
{
	// Src type 0 (height 4) sits at the head. Even though a type-1 tile
	// (height 9) is stacked above it, the head rule forces FALSE.
	AddLandChain(200, { 3, 5 });

	UINT8 ubLastLevel = 0;
	EXPECT_FALSE(AnyHeigherLand(200, kType0, &ubLastLevel));
}

TEST_F(LandLayerFixture, AnyHeigherLandReportsLastHigherLevel)
{
	// Levels: type1(h9), type0(h4), type1(h9). Src type0 must NOT sit at the
	// head (that would short-circuit), so the head is type1. Higher tiles at
	// levels 0 and 2; the function reports the LAST match without breaking.
	AddLandChain(201, { 5, 3, 5 });

	UINT8 ubLastLevel = 0;
	EXPECT_TRUE(AnyHeigherLand(201, kType0, &ubLastLevel));
	EXPECT_EQ(ubLastLevel, 2);
}

TEST_F(LandLayerFixture, AnyHeigherLandFalseWithoutHigherTiles)
{
	// No tile exceeds the src height (4).
	AddLandChain(202, { 3, 3 });
	UINT8 ubLastLevel = 0;
	EXPECT_FALSE(AnyHeigherLand(202, kType0, &ubLastLevel));

	// Empty chain: no level scan happens at all; out-param untouched.
	ubLastLevel = 0xAB;
	EXPECT_FALSE(AnyHeigherLand(203, kType0, &ubLastLevel));
	EXPECT_EQ(ubLastLevel, 0xAB);
}

// ---------------------------------------------------------------------------
// AnyLowerLand
// ---------------------------------------------------------------------------

TEST_F(LandLayerFixture, AnyLowerLandReportsFirstLowerLevel)
{
	// Levels: type1(h9), type0(h4). Src type1 => level 1 (h4) is lower.
	AddLandChain(44, { 5, 3 });

	UINT8 ubLastLevel = 0;
	EXPECT_TRUE(AnyLowerLand(44, kType1, &ubLastLevel));
	EXPECT_EQ(ubLastLevel, 1);

	// Src type0: nothing lower than h4 exists.
	EXPECT_FALSE(AnyLowerLand(45, kType0, &ubLastLevel));
}

TEST_F(LandLayerFixture, AnyLowerLandFullTileStopsSearch)
{
	// Tile 5 is flagged ubFullTile: the walk must STOP at it rather than
	// descending to the lower type-0 tile below (full tiles hide content).
	gTileDatabase[5].ubFullTile = 1;
	AddLandChain(46, { 5, 3 });

	UINT8 ubLastLevel = 0;
	EXPECT_FALSE(AnyLowerLand(46, kType0, &ubLastLevel));
}

// ---------------------------------------------------------------------------
// SetLandIndex routing (observed through the fake's call log)
// ---------------------------------------------------------------------------

TEST_F(LandLayerFixture, SetLandIndexDeleteRemovesLayerEntry)
{
	AddLandChain(220, { 5, 3 });
	gLandFake.Layers[220] = { 5, 3 };

	EXPECT_TRUE(SetLandIndex(220, 3, kType0, TRUE));
	EXPECT_EQ(gLandFake.Calls.size(), 1u);
	EXPECT_EQ(gLandFake.Calls[0], "Remove(220,3)");
	std::list<UINT16> expected = { 5 };
	EXPECT_EQ(gLandFake.Layers[220], expected);
}

TEST_F(LandLayerFixture, SetLandIndexAddsNewTypeToHeadWhenNothingHigher)
{
	// Empty chain => no higher type; type absent => plain append at head.
	EXPECT_TRUE(SetLandIndex(221, 6, kType1, FALSE));
	EXPECT_EQ(gLandFake.Calls.size(), 1u);
	EXPECT_EQ(gLandFake.Calls[0], "AddHead(221,6)");
	std::list<UINT16> expected = { 6 };
	EXPECT_EQ(gLandFake.Layers[221], expected);
}

TEST_F(LandLayerFixture, SetLandIndexReplacesExistingWhenNoHigher)
{
	// Chain: type0@0, type1@1. Src type0 exists at head (0) => no higher,
	// type exists => replace the stored index in place.
	AddLandChain(222, { 3, 5 });
	gLandFake.Layers[222] = { 3, 5 };

	EXPECT_TRUE(SetLandIndex(222, 6, kType0, FALSE));
	EXPECT_EQ(gLandFake.CountCalls("Replace(222,3,6)"), 1);
	EXPECT_EQ(gLandFake.Calls.size(), 1u);
	std::list<UINT16> expected = { 6, 5 };
	EXPECT_EQ(gLandFake.Layers[222], expected);
}

TEST_F(LandLayerFixture, SetLandIndexInsertsAboveAbsentTypeWhenHigher)
{
	// Chain: type1@0 only. Src type0 (h4) < h9 => higher exists; type0 is
	// absent => insert at level lastHigher+1 = 1, i.e. above the tall tile.
	AddLandChain(223, { 5 });
	gLandFake.Layers[223] = { 5 };

	EXPECT_TRUE(SetLandIndex(223, 6, kType0, FALSE));
	EXPECT_EQ(gLandFake.CountCalls("Insert(223,6,1)"), 1);
	EXPECT_EQ(gLandFake.Calls.size(), 1u);
	std::list<UINT16> expected = { 5, 6 };
	EXPECT_EQ(gLandFake.Layers[223], expected);
}

TEST_F(LandLayerFixture, SetLandIndexReplacesExistingAboveWhenHigher)
{
	// Chain: type1@0, type0@1. Src type0 exists but not at head => higher
	// reported (level 0); type exists => replace, keep stacking order.
	AddLandChain(224, { 5, 3 });
	gLandFake.Layers[224] = { 5, 3 };

	EXPECT_TRUE(SetLandIndex(224, 6, kType0, FALSE));
	EXPECT_EQ(gLandFake.CountCalls("Replace(224,3,6)"), 1);
	EXPECT_EQ(gLandFake.Calls.size(), 1u);
	std::list<UINT16> expected = { 5, 6 };
	EXPECT_EQ(gLandFake.Layers[224], expected);
}

// ---------------------------------------------------------------------------
// SetLandIndexWithRadius
// Centre map 16 on the 16-wide grid = row 1, col 0 (touching the left edge).
// ---------------------------------------------------------------------------

TEST_F(LandLayerFixture, RadiusFiltersWrappedColumnCells)
{
	// Radius 1 around map 16. Row -1 (indices 0,1) is fully inside; col 0
	// blocks cnt2 = -1 on rows 0 and 1 (15 and 31 must NOT receive calls).
	EXPECT_TRUE(SetLandIndexWithRadius(16, 6, kType1, 1, FALSE));

	EXPECT_EQ(gLandFake.CountCalls("AddHead(0,6)"), 1);
	EXPECT_EQ(gLandFake.CountCalls("AddHead(1,6)"), 1);
	EXPECT_EQ(gLandFake.CountCalls("AddHead(16,6)"), 1);
	EXPECT_EQ(gLandFake.CountCalls("AddHead(17,6)"), 1);
	EXPECT_EQ(gLandFake.CountCalls("AddHead(32,6)"), 1);
	EXPECT_EQ(gLandFake.CountCalls("AddHead(33,6)"), 1);
	EXPECT_EQ(gLandFake.CountCalls("AddHead(15,"), 0);
	EXPECT_EQ(gLandFake.CountCalls("AddHead(31,"), 0);
	EXPECT_EQ(gLandFake.Calls.size(), 6u); // 3x3 minus two left-column wraps
}

TEST_F(LandLayerFixture, RadiusReplaceModeCoversFullSquare)
{
	// Interior map 200 (col 8 of row 12): radius 2 must reach all 25 cells
	// with no world-edge filtering in play.
	EXPECT_TRUE(SetLandIndexWithRadius(200, 6, kType1, 2, TRUE));
	EXPECT_EQ(gLandFake.CountCalls("AddHead"), 25);
}

TEST_F(LandLayerFixture, RadiusStickyPasteDefeatsBlockAfterFirstPaste)
{
	// fDoPaste latches TRUE forever after the first eligible cell. Map 16
	// already holds type0, which under fresh per-cell semantics would block
	// it — but cell 0 pasted first, so the sticky flag lets 16 through.
	AddLandChain(16, { 3 });        // real chain: head check in AnyHeigherLand
	gLandFake.Layers[16] = { 3 };   // fake layer: TypeExists probe source

	EXPECT_TRUE(SetLandIndexWithRadius(16, 6, kType0, 1, FALSE));

	// Map 0 pastes as a new head...
	EXPECT_EQ(gLandFake.CountCalls("AddHead(0,6)"), 1);
	// ...and stuck map 16 gets a Replace instead of being skipped.
	EXPECT_EQ(gLandFake.CountCalls("Replace(16,3,6)"), 1);
}

TEST_F(LandLayerFixture, RadiusNonFloorBlockedByExistingFloorTile)
{
	// Non-floor paste types are additionally refused on maps that already
	// carry floor-class tiles. Map 0 (first visited) holds a SECONDWALL-class
	// tile => range exists => skip; the empty neighbours still paste.
	gTileDatabase[4].fType = SECONDFLOOR; // within FIRSTFLOOR..LASTFLOOR
	AddLandChain(0, { 4 });
	gLandFake.Layers[0] = { 4 };

	EXPECT_TRUE(SetLandIndexWithRadius(16, 6, kType1, 1, FALSE));

	EXPECT_EQ(gLandFake.CountCalls("AddHead(0,"), 0); // blocked by floor range
	EXPECT_EQ(gLandFake.Calls.size(), 5u);          // 6 cells minus map 0
}

TEST_F(LandLayerFixture, RadiusFloorTypeBypassesFloorRangeCheck)
{
	// Pasting a floor-class type skips the range probe entirely: map 0 holds
	// a LASTFLOOR-class tile (range WOULD block a non-floor type) yet still
	// receives the paste because uiNewType itself is a floor type.
	gTileDatabase[4].fType = LASTFLOOR;
	AddLandChain(0, { 4 });
	gLandFake.Layers[0] = { 4 };

	EXPECT_TRUE(SetLandIndexWithRadius(16, 6, FIRSTFLOOR, 1, FALSE));

	EXPECT_EQ(gLandFake.CountCalls("AddHead(0,6)"), 1);
	EXPECT_EQ(gLandFake.Calls.size(), 6u); // every cell pastes
}

// ---------------------------------------------------------------------------
// Wall-orientation family: GetWallOrientation / ContainsWallOrientation /
// CalculateWallOrientationsAtGridNo. Tile database indices with orientations
// installed by the tests; struct-layer chains built via AddStructChain.
// ---------------------------------------------------------------------------
namespace
{
	// Description: stamp usWallOrientation onto database tiles so the struct
	//   chains can carry orientations.
	// Inputs:      usIndex - tile index; ubOrientation - WallOrientationDefines value.
	// Outputs:     none (side effect on gTileDatabase).
	void SetTileOrientation(UINT16 usIndex, UINT16 ubOrientation)
	{
		gTileDatabase[usIndex].usWallOrientation = ubOrientation;
	}
}

TEST_F(TileDatabaseFixture, GetWallOrientationReturnsStoredOrientation)
{
	SetTileOrientation(3, INSIDE_TOP_LEFT);
	UINT16 usOrientation = 0xFFFF;
	EXPECT_TRUE(GetWallOrientation(3, &usOrientation));
	EXPECT_EQ(usOrientation, INSIDE_TOP_LEFT);
}

TEST_F(TileDatabaseFixture, GetWallOrientationRejectsSentinelAndOverflow)
{
	// NO_TILE and out-of-database indices fail with the 0xffff sentinel.
	UINT16 usOrientation = 0x1234;
	EXPECT_FALSE(GetWallOrientation(NO_TILE, &usOrientation));
	EXPECT_EQ(usOrientation, 0xFFFF);
	EXPECT_FALSE(GetWallOrientation(8, &usOrientation));
	EXPECT_EQ(usOrientation, 0xFFFF);
}

TEST_F(LandLayerFixture, ContainsWallOrientationScansStructChainAndReportsLevel)
{
	// The uiType argument is *not* used to filter: the scan matches the
	// orientation on any struct-layer node. Pinned here because callers rely
	// on the type-agnostic behaviour.
	SetTileOrientation(2, OUTSIDE_TOP_LEFT);
	SetTileOrientation(3, INSIDE_TOP_RIGHT);
	SetTileOrientation(5, INSIDE_BOTTOM_CORNER);
	AddStructChain(200, { 2, 3, 5 });

	UINT8 ubLevel = 0xFF;
	EXPECT_TRUE(ContainsWallOrientation(200, kType0, INSIDE_TOP_RIGHT, &ubLevel));
	EXPECT_EQ(ubLevel, 1); // second node in the chain

	EXPECT_FALSE(ContainsWallOrientation(200, kType1, OUTSIDE_BOTTOM_CORNER, &ubLevel));

	// Empty struct chain never matches.
	ubLevel = 0xFF;
	EXPECT_FALSE(ContainsWallOrientation(201, kType0, INSIDE_TOP_RIGHT, &ubLevel));
}

TEST_F(LandLayerFixture, CalculateWallOrientationsEmptyChainIsNoOrientation)
{
	EXPECT_EQ(CalculateWallOrientationsAtGridNo(210), NO_ORIENTATION);
}

TEST_F(LandLayerFixture, CalculateWallOrientationsSingleWallReturnsItsOrientation)
{
	SetTileOrientation(2, OUTSIDE_TOP_LEFT);
	AddStructChain(211, { 2 });
	EXPECT_EQ(CalculateWallOrientationsAtGridNo(211), OUTSIDE_TOP_LEFT);
	// A lone counterpart wall is still just that orientation.
	SetTileOrientation(3, INSIDE_TOP_RIGHT);
	AddStructChain(212, { 3 });
	EXPECT_EQ(CalculateWallOrientationsAtGridNo(212), INSIDE_TOP_RIGHT);
}

TEST_F(LandLayerFixture, CalculateWallOrientationsDetectsInsideBottomCorner)
{
	// Exterior/interior bottom-corner pairs: first wall sets the reference,
	// its top-corner counterpart upgrades the result. Order-independent.
	SetTileOrientation(2, INSIDE_TOP_LEFT);
	SetTileOrientation(3, INSIDE_TOP_RIGHT);
	AddStructChain(213, { 2, 3 });
	EXPECT_EQ(CalculateWallOrientationsAtGridNo(213), INSIDE_BOTTOM_CORNER);

	AddStructChain(214, { 3, 2 });
	EXPECT_EQ(CalculateWallOrientationsAtGridNo(214), INSIDE_BOTTOM_CORNER);
}

TEST_F(LandLayerFixture, CalculateWallOrientationsDetectsOutsideBottomCorner)
{
	SetTileOrientation(2, OUTSIDE_TOP_LEFT);
	SetTileOrientation(3, OUTSIDE_TOP_RIGHT);
	AddStructChain(215, { 2, 3 });
	EXPECT_EQ(CalculateWallOrientationsAtGridNo(215), OUTSIDE_BOTTOM_CORNER);
}

TEST_F(LandLayerFixture, CalculateWallOrientationsKeepsFirstForMismatchedPairs)
{
	// Non-counterpart second walls do not upgrade; the first orientation
	// simply wins.
	SetTileOrientation(2, INSIDE_TOP_LEFT);
	SetTileOrientation(3, OUTSIDE_TOP_RIGHT);
	AddStructChain(216, { 2, 3 });
	EXPECT_EQ(CalculateWallOrientationsAtGridNo(216), INSIDE_TOP_LEFT);

	// Inside first, outside counterpart is NOT a match (only same-class
	// tops pair up).
	SetTileOrientation(5, OUTSIDE_TOP_LEFT);
	AddStructChain(217, { 2, 5 });
	EXPECT_EQ(CalculateWallOrientationsAtGridNo(217), INSIDE_TOP_LEFT);
}