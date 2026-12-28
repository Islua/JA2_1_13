// Tests for sgp/BufferMan.cpp - the bounds-checked read path for save-game
// buffers (LoadSavedGame routes every record through LoadDataFromBuffer).
// Corrupted or truncated saves must fail cleanly (gfBufferLoadFailed) instead
// of reading out of bounds; these tests pin the guard behavior down to the
// byte, including cases where sizes are computed from save-file content
// (count * sizeof) and could go negative or overflow 32 bits.
#include <gtest/gtest.h>

#include "BufferMan.h"

#include <cstring>
#include <vector>

// The globals LoadDataFromBuffer's 4-arg overload uses; the game defines them
// in SaveLoadGame.cpp, which is not part of the test binary.
BOOLEAN gfBufferLoadFailed = FALSE;
CHAR8*  gpLoadBufferStart = NULL;
INT32   giLoadBufferSize  = 0;

namespace
{
	// Fixture: a fresh 64-byte buffer installed as the global load buffer.
	class LoadBuffer : public ::testing::Test
	{
	protected:
		void SetUp() override
		{
			m_buffer.assign(64, static_cast<CHAR8>(0xAB));
			gpLoadBufferStart = m_buffer.data();
			giLoadBufferSize = static_cast<INT32>(m_buffer.size());
			gfBufferLoadFailed = FALSE;
		}
		void TearDown() override
		{
			gpLoadBufferStart = NULL;
			giLoadBufferSize = 0;
			gfBufferLoadFailed = FALSE;
		}
		std::vector<CHAR8> m_buffer;
	};
}

TEST_F(LoadBuffer, ReadsWithinBoundsAndAdvancesCursor)
{
	CHAR8 dst[16];
	std::memset(gpLoadBufferStart + 8, 0x11, 16); // pattern in the buffer itself
	CHAR8* cursor = gpLoadBufferStart + 8; // mid-buffer read

	EXPECT_TRUE(LoadDataFromBuffer(dst, cursor, 16, "block"));
	EXPECT_EQ(gfBufferLoadFailed, FALSE);
	// cursor advanced by exactly the read size
	EXPECT_EQ(cursor, gpLoadBufferStart + 8 + 16);
	for (int i = 0; i < 16; ++i) EXPECT_EQ(dst[i], static_cast<CHAR8>(0x11));
}

TEST_F(LoadBuffer, ZeroSizeIsHarmless)
{
	CHAR8* cursor = gpLoadBufferStart;
	EXPECT_TRUE(LoadDataFromBuffer(nullptr, cursor, 0, "empty"));
	EXPECT_EQ(cursor, gpLoadBufferStart);
	EXPECT_EQ(gfBufferLoadFailed, FALSE);
}

TEST_F(LoadBuffer, ReadPastEndFailsWithoutTouchingMemory)
{
	CHAR8 dst[32];
	std::memset(dst, 0, sizeof(dst));
	CHAR8* cursor = gpLoadBufferStart + 50; // only 14 bytes left

	EXPECT_FALSE(LoadDataFromBuffer(dst, cursor, 32, "overflow"));
	EXPECT_EQ(gfBufferLoadFailed, TRUE);
	// failed reads must not advance the cursor or write the destination
	EXPECT_EQ(cursor, gpLoadBufferStart + 50);
	EXPECT_EQ(dst[0], 0);
}

TEST_F(LoadBuffer, ExactEndReadSucceeds)
{
	CHAR8 dst[14];
	CHAR8* cursor = gpLoadBufferStart + 50;

	// boundary: reading exactly to the last byte is valid
	EXPECT_TRUE(LoadDataFromBuffer(dst, cursor, 14, "lastbyte"));
	EXPECT_EQ(cursor, gpLoadBufferStart + 64);
}

TEST_F(LoadBuffer, NegativeSizeIsRejected)
{
	// regression: sizes computed from save content (count * sizeof) can go
	// negative; previously this slipped past the range check and turned into
	// a huge size_t memcpy
	CHAR8 dst[16];
	CHAR8* cursor = gpLoadBufferStart;

	EXPECT_FALSE(LoadDataFromBuffer(dst, cursor, -1, "negative"));
	EXPECT_EQ(gfBufferLoadFailed, TRUE);
	EXPECT_EQ(cursor, gpLoadBufferStart);
}

TEST_F(LoadBuffer, HugeSizeCannotOverflowTheRangeCheck)
{
	// regression: offset + size used to overflow 32-bit INT32; e.g.
	// offset 1 + size INT32_MAX wraps negative and used to pass the check
	CHAR8* cursor = gpLoadBufferStart + 1;

	EXPECT_FALSE(LoadDataFromBuffer(nullptr, cursor, 0x7FFFFFFF, "intoverflow"));
	EXPECT_EQ(gfBufferLoadFailed, TRUE);
}

TEST_F(LoadBuffer, ExplicitBufferOverloadIgnoresGlobals)
{
	CHAR8 local[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
	CHAR8 dst[8];
	CHAR8* cursor = local;

	// the 6-arg form is used with arbitrary buffers, not the global load buffer
	EXPECT_TRUE(LoadDataFromBuffer(dst, cursor, 8, local, 8, "local"));
	EXPECT_EQ(dst[7], 8);
	// out-of-range on the private buffer also fails cleanly
	CHAR8* bad = local + 6;
	EXPECT_FALSE(LoadDataFromBuffer(dst, bad, 4, local, 8, "local2"));
}

TEST_F(LoadBuffer, NoBufferInstalledFails)
{
	CHAR8 dst[4];
	CHAR8 cursorLocal = 0;
	CHAR8* cursor = &cursorLocal;

	// misuse guard: 4-arg form before LoadSavedGame installed a buffer
	gpLoadBufferStart = NULL;
	EXPECT_FALSE(LoadDataFromBuffer(dst, cursor, 4, "nobuffer"));
	EXPECT_EQ(gfBufferLoadFailed, TRUE);
}

TEST_F(LoadBuffer, CorruptedSequenceAbortsLikeSaveLoadDoes)
{
	// simulate SaveLoadGame's loop pattern: chained loads, bail on failure
	CHAR8 dst[40];
	CHAR8* cursor = gpLoadBufferStart;

	EXPECT_TRUE(LoadDataFromBuffer(dst, cursor, 10, "a"));
	EXPECT_TRUE(LoadDataFromBuffer(dst + 10, cursor, 10, "b"));
	EXPECT_TRUE(LoadDataFromBuffer(dst + 20, cursor, 10, "c"));
	EXPECT_TRUE(LoadDataFromBuffer(dst + 30, cursor, 10, "d"));
	EXPECT_EQ(cursor, gpLoadBufferStart + 40);
	// one byte past the end: the load path must notice and stop
	EXPECT_FALSE(LoadDataFromBuffer(dst, cursor, 25, "e"));
	EXPECT_EQ(gfBufferLoadFailed, TRUE);
	// flag stays set for the caller to observe (as gfBufferLoadFailed is
	// checked after the whole record chain)
	EXPECT_EQ(gfBufferLoadFailed, TRUE);
}