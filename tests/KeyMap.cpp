/**
 * KeyMap.cpp — Tests for keybinding string parsing (Utils/KeyMap.cpp).
 *
 * ParseKeyString turns human-readable keybinding strings from the ini files
 * (e.g. "A", "CONTROL+A", "F5|A") into an int whose individual BYTES are the
 * VK codes of each '+'/'|'-separated token. Tests build expectations byte-wise
 * so they do not depend on endianness of multi-byte tokens.
 *
 * Note: the game's key table uses full names ("CONTROL", "SHIFT"), not the
 * Windows API prefixes ("Ctrl"); unknown tokens parse as numbers via strtol
 * and end up contributing nothing when they don't fit a byte.
 */

#include <gtest/gtest.h>
#include "KeyMap.h"
#include <windows.h>

// Extract the byte at position i of the packed result (ParseKeyString writes
// tokens sequentially into bytes of the int).
static int ResultByte(int packed, int i)
{
	return (packed >> (8 * i)) & 0xFF;
}

// Single known key: "A" -> byte0 == 'A'
TEST(KeyMap, ParseSingleChar)
{
	int packed = ParseKeyString("A");
	EXPECT_EQ(ResultByte(packed, 0), (int)'A');
}

// Case-insensitive lookup: table names are uppercase, _stricmp handles the rest.
TEST(KeyMap, ParseSingleCharLowercase)
{
	int packed = ParseKeyString("a");
	EXPECT_EQ(ResultByte(packed, 0), (int)'A');
}

// Named key from gKeyTable: F5 == VK_F5.
TEST(KeyMap, ParseNamedKey)
{
	int packed = ParseKeyString("F5");
	EXPECT_EQ(ResultByte(packed, 0), VK_F5);
}

// Plus-separated modifier combo: bytes are filled sequentially, low byte first
// on x86. SHIFT == VK_SHIFT (0x10), then 'A'.
TEST(KeyMap, ParsePlusCombo)
{
	int packed = ParseKeyString("SHIFT+A");
	EXPECT_EQ(ResultByte(packed, 0), VK_SHIFT);
	EXPECT_EQ(ResultByte(packed, 1), (int)'A');
}

// Pipe-separated tokens ("or" bindings) are parsed like plus-separated ones:
// every token occupies the next byte slot.
TEST(KeyMap, ParsePipeSeparated)
{
	int packed = ParseKeyString("F5|A");
	EXPECT_EQ(ResultByte(packed, 0), VK_F5);
	EXPECT_EQ(ResultByte(packed, 1), (int)'A');
}

// Numeric VK codes pass through strtol (e.g. "0x41" -> 65 -> 'A').
TEST(KeyMap, ParseNumericCode)
{
	int packed = ParseKeyString("0x41");
	EXPECT_EQ(ResultByte(packed, 0), 0x41);
}

// Unknown tokens contribute nothing: strtol("ZZZ") == 0, byte stays unset.
TEST(KeyMap, ParseUnknownToken)
{
	int packed = ParseKeyString("ZZZ");
	EXPECT_EQ(packed, 0);
}

// Empty and NULL-safe: empty string yields 0.
TEST(KeyMap, ParseEmptyString)
{
	EXPECT_EQ(ParseKeyString(""), 0);
}