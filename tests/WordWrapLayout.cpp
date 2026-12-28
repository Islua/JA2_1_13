// Headless tests for Utils/WordWrap.cpp - the UI text layout engine that
// panels, tooltips and briefings use to wrap STR16 strings.
//
// The real font metrics come from the WinFont/GDI stack; here they are
// replaced by deterministic stubs so the wrap ALGORITHM gets tested:
//   - every character is exactly CHAR_PX pixels wide
//   - every font is exactly FONT_PX pixels high
// Rendering sinks (mprintf/gprintfdirty/InvalidateRegion/...) are no-ops.
//
// The production WordWrap.cpp TU is compiled straight into this test binary
// (stubs below supply its externals), so changes to the shipped wrap code
// are exercised, not a reimplementation.
#include <gtest/gtest.h>

#include "WordWrap.h"
#include "DEBUG.H"

#include <language.hpp>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// Globals normally provided by i18n/language.cpp and Font Control.cpp.
// ---------------------------------------------------------------------------
i18n::Lang g_lang = i18n::Lang::en;

// Font handle for FONT10ARIALBOLD (metric-stubbed in tests, value unused).
INT32 gp10PointArialBold = 0;

// ---------------------------------------------------------------------------
// Deterministic font metric stubs (signatures per Font.h / Font Control.h;
// the heavy sgp headers are deliberately not included here).
// Width results in this file follow from CHAR_PX * character count.
// ---------------------------------------------------------------------------
// Mutable so the ScaledFontMetrics4x suite below can resize the stub font
// (4K plan P3 prep); the defaults are the 1x metrics the rest of the file
// assumes.
static INT32 CHAR_PX = 10;
static UINT16 FONT_PX = 20;

UINT16 WFGetFontHeight(INT32)
{
	return FONT_PX;
}

INT16 WFStringPixLength(const CHAR16* string, INT32)
{
	return static_cast<INT16>(CHAR_PX * static_cast<INT32>(wcslen(string)));
}

INT16 StringPixLength(const CHAR16* string, INT32)
{
	return static_cast<INT16>(CHAR_PX * static_cast<INT32>(wcslen(string)));
}

// Justification helpers: tests never draw, trivial placement suffices.
void VarFindFontRightCoordinates(INT16 sLeft, INT16, INT16, INT16, INT32,
	INT16* psNewX, INT16* psNewY, const CHAR16*, ...)
{
	*psNewX = sLeft;
	*psNewY = 0;
}

void VarFindFontCenterCoordinates(INT16 sLeft, INT16, INT16, INT16, INT32,
	INT16* psNewX, INT16* psNewY, const CHAR16*, ...)
{
	*psNewX = sLeft;
	*psNewY = 0;
}

BOOLEAN SetFont(INT32) { return TRUE; }
void SetFontForeground(UINT8) {}
void SetFontBackground(UINT8) {}
void SetFontShadow(UINT8) {}
void InvalidateRegion(INT32, INT32, INT32, INT32) {}

BOOLEAN ShadowVideoSurfaceRect(UINT32, INT32, INT32, INT32, INT32) { return TRUE; }

UINT16 gprintfdirty(INT16, INT16, const CHAR16*, ...) { return 0; }
UINT32 mprintf(INT32, INT32, const CHAR16*, ...) { return 0; }

// printf-style formatter referenced by debug-macro call sites.
STR8 String(const STR8 format, ...)
{
	static CHAR8 buf[1024];
	va_list ap;
	va_start(ap, format);
	_vsnprintf(buf, sizeof(buf), format, ap);
	va_end(ap);
	return buf;
}

// ---------------------------------------------------------------------------
// Helper: collect the wrapped lines, then free the list via the engine's own
// DeleteWrappedString (which also exercises the deleter).
// ---------------------------------------------------------------------------
static std::vector<std::wstring> wrap(WRAPPED_STRING* head)
{
	std::vector<std::wstring> lines;
	WRAPPED_STRING* p = head;
	while (p)
	{
		lines.emplace_back(p->sString);
		p = p->pNextWrappedString;
	}
	DeleteWrappedString(head);
	return lines;
}

static std::wstring join(const std::vector<std::wstring>& lines, const std::wstring& sep)
{
	std::wstring out;
	for (size_t i = 0; i < lines.size(); ++i)
	{
		if (i) out += sep;
		out += lines[i];
	}
	return out;
}

//=============================================================================
// LineWrap - word-based wrapping at CHAR_PX per character
//=============================================================================

TEST(LineWrap, FitsOnOneLine)
{
	// STR16 is non-const: LineWrap rewrites NEWLINE_CHAR bytes in place
	CHAR16 input[64];
	wcscpy(input, L"abc");
	UINT16 widerThenWidth = 9999;
	WRAPPED_STRING* head = LineWrap(0, 50, &widerThenWidth, input); // 30px <= 50px
	auto lines = wrap(head);
	ASSERT_EQ(lines.size(), 1u);
	EXPECT_EQ(lines[0], std::wstring(L"abc"));
	// no overflow: the engine initializes the out-param to the line width
	// and only rewrites it when a word does not fit
	EXPECT_EQ(widerThenWidth, 50);
}

TEST(LineWrap, SplitsAtWordBoundaries)
{
	// "ab cd" (a=10 b=20 sp=30 c=40 d=50): at 'd' the 50 > 45 width trips a
	// wrap, rewinding to the space -> "ab" then "cd"
	CHAR16 input[64];
	wcscpy(input, L"ab cd");
	UINT16 widerThenWidth = 1000;
	WRAPPED_STRING* head = LineWrap(0, 45, &widerThenWidth, input);
	auto lines = wrap(head);
	ASSERT_EQ(lines.size(), 2u);
	EXPECT_EQ(lines[0], std::wstring(L"ab"));
	EXPECT_EQ(lines[1], std::wstring(L"cd"));
}

TEST(LineWrap, ThreeWordsThreeLines)
{
	// 35px fits exactly three characters: every word wraps on its own
	CHAR16 input[64];
	wcscpy(input, L"aaa bbb ccc");
	UINT16 widerThenWidth = 1000;
	WRAPPED_STRING* head = LineWrap(0, 35, &widerThenWidth, input);
	auto lines = wrap(head);
	ASSERT_EQ(lines.size(), 3u);
	EXPECT_EQ(lines[0], std::wstring(L"aaa"));
	EXPECT_EQ(lines[1], std::wstring(L"bbb"));
	EXPECT_EQ(lines[2], std::wstring(L"ccc"));
}

TEST(LineWrap, JoinReconstructsOriginal)
{
	// property: space-joined lines reproduce the input wording
	const std::wstring input = L"the quick brown fox jumps";
	CHAR16 buffer[64];
	wcscpy(buffer, input.c_str());
	UINT16 widerThenWidth = 1000;
	WRAPPED_STRING* head = LineWrap(0, 55, &widerThenWidth, buffer);
	auto lines = wrap(head);
	ASSERT_FALSE(lines.empty());
	for(const auto& line : lines)
	{
		// no line may exceed the width unless it is an unbreakable word
		EXPECT_LE(static_cast<int>(line.length()) * CHAR_PX, 55 + static_cast<int>(CHAR_PX) - 1);
	}
	EXPECT_EQ(join(lines, L" "), input);
}

TEST(LineWrap, OverlongWordDoesNotHangOrLoseText)
{
	// a single unbreakable word wider than the limit must terminate
	// (the engine has an iErrorCount escape hatch) and must not crash
	CHAR16 input[64];
	wcscpy(input, L"supercalifragilistic");
	UINT16 widerThenWidth = 50;
	WRAPPED_STRING* head = LineWrap(0, 50, &widerThenWidth, input);
	auto lines = wrap(head);
	EXPECT_FALSE(lines.empty());
	// no character may be lost: only whitespace may be inserted
	std::wstring joined = join(lines, L"");
	joined.erase(std::remove(joined.begin(), joined.end(), L' '), joined.end());
	EXPECT_EQ(joined, std::wstring(L"supercalifragilistic"));
}

TEST(LineWrap, ManualNewlineCharSplits)
{
	// NEWLINE_CHAR (177) forces a hard line break (used by ITMES.XML)
	std::wstring input = L"aa";
	input += static_cast<wchar_t>(NEWLINE_CHAR);
	input += L"bb";
	CHAR16 buffer[64];
	wcscpy(buffer, input.c_str());
	UINT16 widerThenWidth = 1000;
	WRAPPED_STRING* head = LineWrap(0, 1000, &widerThenWidth, buffer);
	auto lines = wrap(head);
	ASSERT_GE(lines.size(), 2u);
	// hard break: "aa" on its own line even though it would fit otherwise
	EXPECT_EQ(lines[0], std::wstring(L"aa"));
	std::wstring joined = join(lines, L"");
	// the newline branch may pad with a space/null segment; text survives
	joined.erase(std::remove(joined.begin(), joined.end(), L' '), joined.end());
	EXPECT_EQ(joined, std::wstring(L"aabb"));
}

TEST(LineWrap, EmptyStringReturnsNull)
{
	// NULL input: engine returns immediately instead of crashing
	UINT16 widerThenWidth = 1000;
	EXPECT_EQ(LineWrap(0, 50, &widerThenWidth, nullptr), nullptr);
}

//=============================================================================
// DisplayWrappedString - line counting with stubbed metrics
//=============================================================================

TEST(DisplayWrappedString, CountsLinesWithGap)
{
	// 3 wrapped lines * (font height 20 + gap 5) = 75
	UINT16 total = DisplayWrappedString(0, 0, 35, 5, 0, 0, L"aaa bbb ccc", 0, FALSE, 0);
	EXPECT_EQ(total, 3u * (FONT_PX + 5));
}

TEST(DisplayWrappedString, DontDisplayFlagStillCounts)
{
	// DONT_DISPLAY_TEXT: text sinks are skipped but layout math still runs
	UINT16 total = DisplayWrappedString(0, 0, 35, 0, 0, 0, L"aaa bbb ccc", 0, FALSE, DONT_DISPLAY_TEXT);
	EXPECT_EQ(total, 3u * (FONT_PX + 0));
}

//=============================================================================
// LineWrapForSingleCharWords
//=============================================================================

TEST(LineWrapSingleChar, JoinsBackToInput)
{
	const std::wstring input = L"abcxyz";
	CHAR16 buffer[64];
	wcscpy(buffer, input.c_str());
	UINT16 widerThenWidth = 1000;
	WRAPPED_STRING* head = LineWrapForSingleCharWords(0, 25, &widerThenWidth, buffer);
	auto lines = wrap(head);
	EXPECT_FALSE(lines.empty());
	EXPECT_EQ(join(lines, L""), input);
}

//=============================================================================
// 4x-scaled font metrics (4K plan P3 prep): pins that the wrap algorithm is
// purely metric-driven — at 4x char/font sizes the line breaks and vertical
// totals scale proportionally, i.e. once uiScale scales lfHeight the layout
// follows without further changes. Restores the 1x metrics afterwards.
//=============================================================================

namespace
{
	class ScaledFontMetrics4x : public ::testing::Test
	{
	protected:
		void SetUp() override { CHAR_PX *= 4; FONT_PX *= 4; }
		void TearDown() override { CHAR_PX /= 4; FONT_PX /= 4; }
	};
}

TEST_F(ScaledFontMetrics4x, WordBreaksScaleProportionallyWithFontMetrics)
{
	// "ab cd" wraps into "ab"/"cd" at 1x metrics with width 45; the
	// identical split must appear at 4x metrics with width 4*45.
	CHAR16 input[64];
	wcscpy(input, L"ab cd");
	UINT16 widerThenWidth = 1000;
	WRAPPED_STRING* head = LineWrap(0, 4 * 45, &widerThenWidth, input);
	auto lines = wrap(head);
	ASSERT_EQ(lines.size(), 2u);
	EXPECT_EQ(lines[0], std::wstring(L"ab"));
	EXPECT_EQ(lines[1], std::wstring(L"cd"));
}

TEST_F(ScaledFontMetrics4x, CharactersPerLineShrinkWithLargerFont)
{
	// A 120px column holds exactly one 3-char word per line at 4x metrics
	// ("aaa" = 3*40), versus 12 chars at 1x.
	CHAR16 input[64];
	wcscpy(input, L"aaa bbb ccc");
	UINT16 widerThenWidth = 1000;
	WRAPPED_STRING* head = LineWrap(0, 120, &widerThenWidth, input);
	auto lines = wrap(head);
	ASSERT_EQ(lines.size(), 3u);
	EXPECT_EQ(lines[0], std::wstring(L"aaa"));
	EXPECT_EQ(lines[1], std::wstring(L"bbb"));
	EXPECT_EQ(lines[2], std::wstring(L"ccc"));
}

TEST_F(ScaledFontMetrics4x, VerticalTotalsScaleWithFontHeight)
{
	// 3 wrapped lines * (4x font height + gap 5).
	UINT16 total = DisplayWrappedString(0, 0, 120, 5, 0, 0, L"aaa bbb ccc", 0, FALSE, 0);
	EXPECT_EQ(total, 3u * (FONT_PX + 5));
}

TEST_F(ScaledFontMetrics4x, JoinReconstructsOriginalAt4x)
{
	// Property: space-joined lines reproduce the input wording at 4x too.
	const std::wstring input = L"the quick brown fox jumps";
	CHAR16 buffer[64];
	wcscpy(buffer, input.c_str());
	UINT16 widerThenWidth = 1000;
	WRAPPED_STRING* head = LineWrap(0, 4 * 55, &widerThenWidth, buffer);
	auto lines = wrap(head);
	ASSERT_FALSE(lines.empty());
	for (const auto& line : lines)
	{
		EXPECT_LE(static_cast<int>(line.length()) * CHAR_PX, 4 * 55 + static_cast<int>(CHAR_PX) - 1);
	}
	EXPECT_EQ(join(lines, L" "), input);
}

//=============================================================================
// CleanOutControlCodesFromString - strips color/bold/newline markup codes
//=============================================================================

TEST(CleanOutControlCodes, PlainTextUnchanged)
{
	CHAR16 dest[256];
	CleanOutControlCodesFromString(L"plain text", dest);
	EXPECT_STREQ(dest, L"plain text");
}

TEST(CleanOutControlCodes, NewlineCodeRemoved)
{
	CHAR16 source[256];
	source[0] = L'A';
	source[1] = static_cast<CHAR16>(TEXT_CODE_NEWLINE);
	source[2] = L'B';
	source[3] = 0;
	CHAR16 dest[256];
	CleanOutControlCodesFromString(source, dest);
	EXPECT_STREQ(dest, L"AB");
}

TEST(CleanOutControlCodes, ColorCodeWithSpaceRemovesBoth)
{
	// "<NEWCOLOR> " is a tag pair: code AND following space are stripped
	CHAR16 source[256];
	source[0] = L'A';
	source[1] = static_cast<CHAR16>(TEXT_CODE_NEWCOLOR);
	source[2] = TEXT_SPACE;
	source[3] = L'C';
	source[4] = 0;
	CHAR16 dest[256];
	CleanOutControlCodesFromString(source, dest);
	EXPECT_STREQ(dest, L"AC");
}

TEST(CleanOutControlCodes, TrailingCodeStripped)
{
	// a control code at the very end must not leak into the output
	CHAR16 source[256];
	source[0] = L'A';
	source[1] = L'B';
	source[2] = static_cast<CHAR16>(TEXT_CODE_BOLD);
	source[3] = 0;
	CHAR16 dest[256];
	CleanOutControlCodesFromString(source, dest);
	EXPECT_STREQ(dest, L"AB");
}

TEST(CleanOutControlCodes, EmptyString)
{
	CHAR16 dest[256];
	dest[0] = L'X';
	CleanOutControlCodesFromString(L"", dest);
	EXPECT_EQ(dest[0], 0);
}

//=============================================================================
// ReduceStringLength - truncate with ellipsis to fit a pixel width
//=============================================================================

TEST(ReduceStringLength, ShortStringUnchanged)
{
	CHAR16 buffer[64];
	wcscpy(buffer, L"abc"); // 30px <= 85px
	EXPECT_TRUE(ReduceStringLength(buffer, 85, 0));
	EXPECT_STREQ(buffer, L"abc");
}

TEST(ReduceStringLength, TruncatesWithDots)
{
	// dots cost 30px; "abcd" fits (30+40=70), "e" would make 80 > 75
	CHAR16 buffer[64];
	wcscpy(buffer, L"abcdefgh");
	EXPECT_TRUE(ReduceStringLength(buffer, 75, 0));
	EXPECT_STREQ(buffer, L"abcd...");
}

TEST(ReduceStringLength, NothingFitsDotsOnly)
{
	// even one character (10px) exceeds the 25px budget -> "..." remains
	CHAR16 buffer[64];
	wcscpy(buffer, L"abcdefgh");
	EXPECT_TRUE(ReduceStringLength(buffer, 25, 0));
	EXPECT_STREQ(buffer, L"...");
}