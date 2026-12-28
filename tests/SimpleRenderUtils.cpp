// Tests for TileEngine/Simple Render Utils.cpp: the map-dirty / screen-center
// helpers that translate a map index into redraw or render-center state.
//
// The real render backend is not linked: SetRenderFlags/GetRenderFlags/
// ClearRenderFlags and gRenderFlags are stubbed here so the flags each helper
// requests stay observable. gpWorldLevelData / guiWorldCols come from the
// TileDatabaseIndex.cpp TU; globals from IsometricGeometry.cpp.

#include "DEBUG.H"
#include "types.h"
#include "renderworld.h"
#include "worlddef.h"
#include "Isometric Utils.h"
#include "Simple Render Utils.h"
#include "lighting.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// Render-flag stub: records every flag word handed to the backend and keeps
// a plain accumulator so Get/Clear behave like the real semantics.
// ---------------------------------------------------------------------------
namespace
{
	struct RenderFlagStubState
	{
		std::vector<UINT32> Calls;
		UINT32 Current = 0;

		void Reset()
		{
			Calls.clear();
			Current = 0;
		}
	};

	RenderFlagStubState gRenderStub;
}

void SetRenderFlags(UINT32 uiFlags)
{
	gRenderStub.Calls.push_back(uiFlags);
	gRenderStub.Current |= uiFlags;
}

UINT32 GetRenderFlags(void) { return gRenderStub.Current; }

void ClearRenderFlags(UINT32 uiFlags) { gRenderStub.Current &= ~uiFlags; }

UINT32 gRenderFlags = 0;

// Light-sprite pool for the fog-of-war light switch (FogOfWar.cpp TU shares
// this instance; the real one lives in the unlinked lighting backend).
LIGHT_SPRITE LightSprites[MAX_LIGHT_SPRITES] = {};

// ---------------------------------------------------------------------------
// Fixture: 16x16 world with a small real level-data block.
// ---------------------------------------------------------------------------
namespace
{
	class SimpleRenderFixture : public ::testing::Test
	{
	protected:
		void SetUp() override
		{
			guiWorldCols = 16;
			guiWorldRows = 16;
			memset(m_MapData, 0, sizeof(m_MapData));
			gpWorldLevelData = m_MapData;
			gRenderStub.Reset();
			s_OldRenderX = gsRenderCenterX;
			s_OldRenderY = gsRenderCenterY;
		}

		void TearDown() override
		{
			gsRenderCenterX = s_OldRenderX;
			gsRenderCenterY = s_OldRenderY;
			gpWorldLevelData = nullptr;
			guiWorldCols = 0;
			guiWorldRows = 0;
			gRenderStub.Reset();
		}

	protected:
		MAP_ELEMENT m_MapData[256];
		static inline INT16 s_OldRenderX = 0;
		static inline INT16 s_OldRenderY = 0;
	};
}

TEST_F(SimpleRenderFixture, MarkMapIndexDirtySetsElementRedraw)
{
	MarkMapIndexDirty(200);
	EXPECT_TRUE(m_MapData[200].uiFlags & MAPELEMENT_REDRAW);
	// Other elements untouched.
	EXPECT_FALSE(m_MapData[199].uiFlags & MAPELEMENT_REDRAW);

	// The backend is told a partial redraw is pending.
	ASSERT_EQ(gRenderStub.Calls.size(), 1u);
	EXPECT_EQ(gRenderStub.Calls[0], RENDER_FLAG_MARKED);
}

TEST_F(SimpleRenderFixture, MarkMapIndexDirtyAccumulatesFlags)
{
	m_MapData[5].uiFlags = MAPELEMENT_REDRAW | 0x100; // pre-existing foreign flag
	MarkMapIndexDirty(5);
	EXPECT_EQ(m_MapData[5].uiFlags & (MAPELEMENT_REDRAW | 0x100), MAPELEMENT_REDRAW | 0x100);
	MarkMapIndexDirty(5); // idempotent OR
	EXPECT_TRUE(m_MapData[5].uiFlags & MAPELEMENT_REDRAW);
}

TEST_F(SimpleRenderFixture, MarkWorldDirtyRequestsFullRedraw)
{
	MarkWorldDirty();
	ASSERT_EQ(gRenderStub.Calls.size(), 1u);
	EXPECT_EQ(gRenderStub.Calls[0], RENDER_FLAG_FULL);
	EXPECT_TRUE(GetRenderFlags() & RENDER_FLAG_FULL);

	// Clearing leaves the accumulator consistent.
	ClearRenderFlags(RENDER_FLAG_FULL);
	EXPECT_FALSE(GetRenderFlags() & RENDER_FLAG_FULL);
}

TEST_F(SimpleRenderFixture, CenterScreenAtMapIndexComputesCellOrigin)
{
	// Map index 200 -> row 12, col 8 -> cell origin (80, 120).
	CenterScreenAtMapIndex(200);
	EXPECT_EQ(gsRenderCenterX, 8 * CELL_X_SIZE);
	EXPECT_EQ(gsRenderCenterY, 12 * CELL_Y_SIZE);

	ASSERT_EQ(gRenderStub.Calls.size(), 1u);
	EXPECT_EQ(gRenderStub.Calls[0], RENDER_FLAG_FULL);
}

TEST_F(SimpleRenderFixture, CenterScreenAtMapIndexCornerIndices)
{
	CenterScreenAtMapIndex(0);
	EXPECT_EQ(gsRenderCenterX, 0);
	EXPECT_EQ(gsRenderCenterY, 0);

	CenterScreenAtMapIndex(255); // bottom-right of the 16x16 world
	EXPECT_EQ(gsRenderCenterX, 15 * CELL_X_SIZE);
	EXPECT_EQ(gsRenderCenterY, 15 * CELL_Y_SIZE);
}

TEST_F(SimpleRenderFixture, CenterScreenDoesNotTouchLevelData)
{
	// Pure render-origin math: no element flags may change.
	CenterScreenAtMapIndex(77);
	bool anyFlag = false;
	for (int i = 0; i < 256; ++i)
	{
		if (m_MapData[i].uiFlags != 0)
		{
			anyFlag = true;
			break;
		}
	}
	EXPECT_FALSE(anyFlag);
}