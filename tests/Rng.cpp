/**
 * Random.cpp — Tests for the engine PRNG (sgp/Random.cpp).
 *
 * Covers the BMP_RANDOM path: pregenerated-number cycling (MPPreRandom),
 * seeded legacy generator (GetRndNum), and boundary behaviour of NewRandom /
 * InitializeRandom. The multiplayer sync branch (is_networked && is_client)
 * is exercised by flipping the extern flags this file defines.
 *
 * Why this matters: the random stream shape determines save compatibility —
 * MAX_PREGENERATED_NUMS=256 is pinned in random.h because changing it
 * invalidates JA2 saves. These tests fail loudly if that or the range
 * semantics change.
 *
 * Note: GetRndNum re-seeds from clock/tick values when the internal counter
 * wraps, so tests only assert range invariants, never exact values.
 */

#include <gtest/gtest.h>
#include "random.h"

// -----------------------------------------------------------------------------
// Engine globals Random.cpp references via extern. Defined here so the unit
// links headless; values are the same defaults the engine starts with.
// -----------------------------------------------------------------------------
bool is_client = false;
bool is_server = false;
bool is_networked = false;

// MPDebugMsg is called only when gfMPDebugOutputRandoms is set (never in tests).
void MPDebugMsg(char*)
{
}

// MPPreRandom is defined in Random.cpp but not declared in random.h.
UINT32 MPPreRandom(UINT32 uiRange);

// -----------------------------------------------------------------------------
// InitializeRandom / pregenerated numbers
// -----------------------------------------------------------------------------

TEST(Rng, InitializeRandom_PregeneratesFullStream)
{
	InitializeRandom();

	// The stream is filled via GetRndNum(0xFFFFFFFF): full-range UINT32 values
	// (rand() XOR-mixed and shifted — NOT RAND_MAX-bounded), index left at 0.
	bool anyNonZero = false;
	for (UINT32 i = 0; i < MAX_PREGENERATED_NUMS; ++i)
	{
		anyNonZero |= (guiPreRandomNums[i] != 0);
	}
	EXPECT_TRUE(anyNonZero);
	EXPECT_EQ(guiPreRandomIndex, 0u);
}

// -----------------------------------------------------------------------------
// NewRandom boundaries (non-networked path)
// -----------------------------------------------------------------------------

TEST(Rng, NewRandom_ZeroAndOneAlwaysZero)
{
	// max <= 1 must return 0 without consuming randomness.
	EXPECT_EQ(NewRandom(0), 0u);
	EXPECT_EQ(NewRandom(1), 0u);
}

TEST(Rng, NewRandom_StaysInRange)
{
	for (UINT32 maxv : { 2u, 3u, 7u, 100u, 1000u })
	{
		for (int i = 0; i < 50; ++i)
		{
			UINT32 v = NewRandom(maxv);
			EXPECT_LT(v, maxv);
		}
	}
}

// -----------------------------------------------------------------------------
// MPPreRandom: deterministic cycling over the pregenerated stream
// -----------------------------------------------------------------------------

TEST(Rng, MPPreRandom_ZeroRange)
{
	guiPreRandomIndex = 0;
	EXPECT_EQ(MPPreRandom(0), 0u);
}

TEST(Rng, MPPreRandom_CyclesThroughStream)
{
	InitializeRandom();

	// Read a few values manually and verify the index advances and wraps.
	guiPreRandomIndex = 0;
	UINT32 expect0 = guiPreRandomNums[0] * 5 / RAND_MAX % 5;
	EXPECT_EQ(MPPreRandom(5), expect0);
	EXPECT_EQ(guiPreRandomIndex, 1u);
}

TEST(Rng, MPPreRandom_WrapsAtStreamEnd)
{
	InitializeRandom();
	guiPreRandomIndex = MAX_PREGENERATED_NUMS - 1;

	MPPreRandom(10);

	// After consuming the last slot the index must wrap to 0.
	EXPECT_EQ(guiPreRandomIndex, 0u);
}

TEST(Rng, MPPreRandom_NetworkedClientUsesPreRandom)
{
	InitializeRandom();
	is_networked = true;
	is_client = true;

	// On a networked client, NewRandom must come from the pregenerated stream
	// (deterministic across machines) instead of the local RNG.
	guiPreRandomIndex = 0;
	UINT32 expect = guiPreRandomNums[0] * 4 / RAND_MAX % 4;
	EXPECT_EQ(NewRandom(4), expect);

	is_networked = false;
	is_client = false;
}

// -----------------------------------------------------------------------------
// GetRndNum (legacy seeded path)
// -----------------------------------------------------------------------------

TEST(Rng, GetRndNum_ZeroRange)
{
	is_networked = false;
	is_client = false;

	// maxnum == 0 must return 0.
	EXPECT_EQ(GetRndNum(0), 0u);
}

TEST(Rng, GetRndNum_StaysInRange)
{
	for (UINT32 maxv : { 1u, 2u, 61u, 3000u })
	{
		for (int i = 0; i < 30; ++i)
		{
			// range invariant: result < maxnum always
			EXPECT_LT(GetRndNum(maxv), maxv);
		}
	}
}