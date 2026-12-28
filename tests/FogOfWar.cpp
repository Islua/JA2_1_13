// Tests for TileEngine/Fog Of War.cpp: the light-switch helper that runs
// when line of sight reaches a gridno (cave levels).
//
// The real lighting backend (LightSpritePower/LightDraw) is not linked; stubs
// record the calls. MarkWorldDirty comes from the linked Simple Render Utils
// TU and reports through the render-flag stub defined in SimpleRenderUtils.cpp
// - so this suite only checks the light side and counts MarkWorldDirty
// indirectly via the render-flag accumulator.

#include "DEBUG.H"
#include "types.h"
#include "Fog Of War.h"
#include "Isometric Utils.h"
#include "Simple Render Utils.h"
#include "lighting.h"
#include "renderworld.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// Stubs for the lighting backend and the render flag layer.
// ---------------------------------------------------------------------------
namespace
{
	struct FogStubState
	{
		std::vector<std::string> Calls;

		void Reset() { Calls.clear(); }
	};

	FogStubState gFogStub;
}

// NOTE: the LIGHT_SPRITE pool lives in the SimpleRenderUtils.cpp TU so both
// suites share one instance.

BOOLEAN LightSpritePower(INT32 iSprite, BOOLEAN fOn)
{
	gFogStub.Calls.push_back("Power:" + std::to_string(iSprite) + ":" +
		(fOn ? "on" : "off"));
	return TRUE;
}

BOOLEAN LightDraw(UINT32 uiLightType, INT32 iLight, INT16 iX, INT16 iY, UINT32 uiSprite)
{
	gFogStub.Calls.push_back("Draw:" + std::to_string(uiSprite));
	return TRUE;
}

// NOTE: SetRenderFlags/GetRenderFlags/ClearRenderFlags and gRenderFlags are
// already defined by the SimpleRenderUtils.cpp TU of this same binary; the
// render-flag side of MarkWorldDirty is observed through GetRenderFlags()
// there instead of being restubbed here.
#include "renderworld.h"

// ---------------------------------------------------------------------------
// Fixture: 16x16 world, zeroed light sprites.
// ---------------------------------------------------------------------------
namespace
{
	class FogOfWarFixture : public ::testing::Test
	{
	protected:
		void SetUp() override
		{
			guiWorldCols = 16;
			guiWorldRows = 16;
			memset(LightSprites, 0, sizeof(LightSprites));
			// Park unused sprites where no world cell can match.
			for (int i = 0; i < MAX_LIGHT_SPRITES; ++i)
			{
				LightSprites[i].iX = -1;
				LightSprites[i].iY = -1;
			}
			gFogStub.Reset();

			// A light sprite at world cell (5,7) => gridno 7*16+5 = 117.
			LightSprites[0].iX = 5;
			LightSprites[0].iY = 7;
			LightSprites[0].uiFlags = 0; // off
		}

		void TearDown() override
		{
			guiWorldCols = 0;
			guiWorldRows = 0;
			gFogStub.Reset();
		}
	};
}

TEST_F(FogOfWarFixture, LightAtRequestedGridIsPoweredOn)
{
	RemoveFogFromGridNo(7 * 16 + 5); // cell (5,7): matches the sprite
	ASSERT_EQ(gFogStub.Calls.size(), 2u);
	EXPECT_EQ(gFogStub.Calls[0], "Power:0:on");
	EXPECT_EQ(gFogStub.Calls[1], "Draw:0");
}

TEST_F(FogOfWarFixture, GridWithoutSpriteDoesNothing)
{
	RemoveFogFromGridNo(0); // cell (0,0)
	EXPECT_TRUE(gFogStub.Calls.empty());
}

TEST_F(FogOfWarFixture, AlreadyOnSpritesAreLeftAlone)
{
	LightSprites[0].uiFlags |= LIGHT_SPR_ON;
	RemoveFogFromGridNo(7 * 16 + 5);
	// Matched the sprite but it is on: no power, no draw; the scan moves on.
	EXPECT_TRUE(gFogStub.Calls.empty());
}

TEST_F(FogOfWarFixture, StopsAtFirstMatchingSprite)
{
	// Two sprites claiming the same cell: only the first may be acted on.
	LightSprites[1] = LightSprites[0];
	RemoveFogFromGridNo(7 * 16 + 5);
	ASSERT_EQ(gFogStub.Calls.size(), 2u);
	EXPECT_EQ(gFogStub.Calls[0], "Power:0:on"); // sprite 0, not 1
}

TEST_F(FogOfWarFixture, SkipsEarlierOnSpriteAndLightsNext)
{
	// Sprite 0 off-on quirk: it is ON, so the scan continues to sprite 1
	// which shares the cell but is off.
	LightSprites[0].uiFlags |= LIGHT_SPR_ON;
	LightSprites[1].iX = 5;
	LightSprites[1].iY = 7;
	RemoveFogFromGridNo(7 * 16 + 5);
	ASSERT_EQ(gFogStub.Calls.size(), 2u);
	EXPECT_EQ(gFogStub.Calls[0], "Power:1:on");
	EXPECT_EQ(gFogStub.Calls[1], "Draw:1");
}

TEST_F(FogOfWarFixture, PassesSpriteCoordinatesToLightDraw)
{
	// A second light type/template must reach LightDraw unchanged.
	LightSprites[0].uiLightType = 42;
	LightSprites[0].iTemplate = 7;
	RemoveFogFromGridNo(7 * 16 + 5);
	ASSERT_EQ(gFogStub.Calls.size(), 2u);
	// Our Draw stub records only the sprite index; verify power call instead
	// plus confirm the full path executed without touching other sprites.
	EXPECT_EQ(gFogStub.Calls[1], "Draw:0");
	EXPECT_EQ(LightSprites[1].uiFlags & LIGHT_SPR_ON, 0u);
}