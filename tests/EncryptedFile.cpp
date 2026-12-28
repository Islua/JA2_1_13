// Tests for Utils/Encrypted File.cpp — the +1-shifted text decoder used by
// the Data-Tables string tables, plus the seek/decode loaders that pull
// "encrypted" strings out of game files.
//
// File access runs through the shared in-memory FileMan fake (FileManStub).

#include <gtest/gtest.h>

#include <set>
#include <string>
#include <vector>

#include "FileManStub.h"
#include "GameSettings.h"
#include "types.h"
#include "Encrypted File.h"

// Random() (inline in random.h, BMP_RANDOM path) reads this global; not
// defined elsewhere in the test binary. Default-constructed => legacy
// generator => GetRndNum, which returns 0 for range 0 deterministically. Must
// live at global scope to satisfy random.h's extern declaration.
GAME_EXTERNAL_OPTIONS gGameExternalOptions{};

namespace
{
	// Description: encode a line the way the on-disk tables store it:
	//   each character becomes its wide (little-endian on Windows) code unit,
	//   incremented by one so DecodeString's ">33 => decrement" restores it.
	// Inputs:      line - text with chars in 34..126 (zero byte terminates).
	// Outputs:     raw file bytes for one line.
	std::vector<UINT8> EncodeLine(std::wstring const& line)
	{
		std::vector<UINT8> bytes;
		for (wchar_t ch : line)
		{
			wchar_t v = (ch > 33) ? static_cast<wchar_t>(ch + 1) : ch;
			bytes.push_back(static_cast<UINT8>(v & 0xFF));
			bytes.push_back(static_cast<UINT8>((v >> 8) & 0xFF));
		}
		return bytes;
	}

	// Description: decode an STR16 buffer the loaders' way into a plain string
	//   (stop at the first NUL wide char, matching consumer expectations).
	std::wstring ToWString(wchar_t const* p)
	{
		std::wstring s;
		for (size_t i = 0; p[i] != 0; ++i)
		{
			s.push_back(p[i]);
		}
		return s;
	}
}

// ---------------------------------------------------------------------------
// DecodeString: the pure +1-shift decoder.
// ---------------------------------------------------------------------------

TEST(DecodeStringTest, DecrementsValuesAbove33)
{
	// 66/67 encode 'A'/'B'; 20 (space-ish control values) must survive
	// untouched because the shift only applies above 33.
	wchar_t buf[] = { 66, 20, 67, 0 };
	DecodeString(buf, 4);
	EXPECT_EQ(buf[0], 65);
	EXPECT_EQ(buf[1], 20);
	EXPECT_EQ(buf[2], 66);
}

TEST(DecodeStringTest, StopsAtFirstNullLeavingRestUntouched)
{
	// The decode loop is bounded by both count and the first NUL; anything
	// past it (even values that would shift) stays as-is.
	wchar_t buf[] = { 66, 0, 90 };
	DecodeString(buf, 3);
	EXPECT_EQ(buf[0], 65);
	EXPECT_EQ(buf[1], 0);
	EXPECT_EQ(buf[2], 90); // untouched: loop stopped at buf[1]
}

TEST(DecodeStringTest, BoundaryThirtyThreeAndThirtyFour)
{
	wchar_t buf[] = { 33, 34, 0 };
	DecodeString(buf, 3);
	EXPECT_EQ(buf[0], 33); // not > 33: unchanged
	EXPECT_EQ(buf[1], 33); //  > 33: decremented
}

// ---------------------------------------------------------------------------
// LoadEncryptedDataFromFile.
// ---------------------------------------------------------------------------

TEST(EncryptedFileTest, MissingFileReturnsFalse)
{
	wchar_t dest[16] = {};
	EXPECT_FALSE(LoadEncryptedDataFromFile("no-such.txt", dest, 0, 2));
}

// NOTE: the loaders count uiSeekAmount in BYTES (2 per 16-bit code unit),
// since FileRead writes the destination as a raw byte stream.

TEST(EncryptedFileTest, ReadsLineShiftedByOneAtZeroOffset)
{
	// "AB" encoded as LE wide code units (+1 each) => 4 bytes.
	auto bytes = EncodeLine(L"AB");
	FileManFake::Register("table.txt", bytes);

	wchar_t dest[8] = {};
	EXPECT_TRUE(LoadEncryptedDataFromFile("table.txt", dest, 0, 4));
	EXPECT_EQ(ToWString(dest), L"AB");
}

TEST(EncryptedFileTest, RespectsSeekOffsetForLaterLines)
{
	std::vector<UINT8> file;
	auto l0 = EncodeLine(L"XY");
	auto l1 = EncodeLine(L"AB");
	file.insert(file.end(), l0.begin(), l0.end());
	file.insert(file.end(), l1.begin(), l1.end());
	FileManFake::Register("lines.txt", file);

	wchar_t dest[8] = {};
	EXPECT_TRUE(LoadEncryptedDataFromFile("lines.txt", dest, 4, 4));
	EXPECT_EQ(ToWString(dest), L"AB"); // second line, not the first
}

TEST(EncryptedFileTest, ShortFileFailsPartialRead)
{
	// Only 2 bytes present but 4 requested: FileRead hits EOF, mirroring
	// real FileMan's FALSE-on-short-read contract.
	FileManFake::Register("short.txt", EncodeLine(L"A"));

	wchar_t dest[8] = {};
	EXPECT_FALSE(LoadEncryptedDataFromFile("short.txt", dest, 0, 4));
}

TEST(EncryptedFileTest, SeekPastEndFailsRead)
{
	FileManFake::Register("tiny.txt", EncodeLine(L"A"));

	wchar_t dest[8] = {};
	EXPECT_FALSE(LoadEncryptedDataFromFile("tiny.txt", dest, 6, 4));
}

// ---------------------------------------------------------------------------
// LoadEncryptedDataFromFileRandomLine.
// ---------------------------------------------------------------------------

TEST(EncryptedFileRandomLineTest, MissingFileReturnsFalse)
{
	wchar_t dest[16] = {};
	EXPECT_FALSE(LoadEncryptedDataFromFileRandomLine("no-such.txt", dest, 4));
}

TEST(EncryptedFileRandomLineTest, SingleLineFileIsDeterministic)
{
	// size/seekAmount == 1 => Random(0) => offset 0 on every generator path;
	// the one and only line always comes back decoded.
	auto encoded = EncodeLine(L"QZ");
	FileManFake::Register("one.txt", encoded);

	wchar_t dest[8] = {};
	EXPECT_TRUE(LoadEncryptedDataFromFileRandomLine("one.txt", dest, 4));
	EXPECT_EQ(ToWString(dest), L"QZ");
}

TEST(EncryptedFileRandomLineTest, ResultIsAlwaysOneOfTheLines)
{
	// Three candidate lines: whichever index the RNG picks, the loader must
	// return exactly one of them (decoded), never partial garbage.
	std::vector<UINT8> file;
	std::set<std::wstring> expected;
	for (auto line : { std::wstring(L"AA"), std::wstring(L"BB"), std::wstring(L"CC") })
	{
		auto bytes = EncodeLine(line);
		file.insert(file.end(), bytes.begin(), bytes.end());
		expected.insert(line);
	}
	FileManFake::Register("many.txt", file);

	wchar_t dest[8] = {};
	ASSERT_TRUE(LoadEncryptedDataFromFileRandomLine("many.txt", dest, 4));
	std::wstring got = ToWString(dest);
	EXPECT_EQ(expected.count(got), 1u) << "unexpected line: " << std::string(got.begin(), got.end());
}