// Tests for vfs::String / vfs::StrCmp (bfVFS ext/VFS/src/Core/vfs_string.cpp)
// — the wide-string core under the whole VFS: case-folded comparisons that
// drive Path ordering and profile lookups, plus UTF-8/wide conversion
// helpers used when parsing ini keys and file names.
//
// Pure logic; bfVFS is already linked into ja2_core_tests.

#include <gtest/gtest.h>

#include <string>

#include <vfs/Core/vfs_string.h>

// ---------------------------------------------------------------------------
// Case-insensitive comparators (the layer Path::Less / StrCmp::Equal build on)
// ---------------------------------------------------------------------------

TEST(VfsStringCmpTest, EqualFoldsCase)
{
    EXPECT_TRUE(vfs::String::equal(L"Maps.SLF", L"maps.slf"));
    EXPECT_FALSE(vfs::String::equal(L"Maps", L"Mapsn"));
    EXPECT_TRUE(vfs::String::equal(L"", L""));
}

TEST(VfsStringCmpTest, EqualCaseIsExact)
{
    EXPECT_TRUE(vfs::String::equalCase(L"Maps", L"Maps"));
    EXPECT_FALSE(vfs::String::equalCase(L"Maps", L"maps"));
}

TEST(VfsStringCmpTest, LessFoldsCaseAndOrdersEmptyLast)
{
    EXPECT_TRUE(vfs::String::less(L"alpha", L"Beta"));
    EXPECT_FALSE(vfs::String::less(L"Beta", L"alpha"));
    // Case must not leak in: 'a'/'A' fold equal even though ASCII differs.
    EXPECT_TRUE(vfs::String::less(L"Banana", L"zebra"));
    EXPECT_FALSE(vfs::String::less(L"zebra", L"Banana"));
    // Empty string compares less than anything.
    EXPECT_TRUE(vfs::String::less(L"", L"x"));
    EXPECT_FALSE(vfs::String::less(L"x", L""));
    // Identical-ignoring-case strings are not "less" in either direction.
    EXPECT_FALSE(vfs::String::less(L"AB", L"ab"));
    EXPECT_FALSE(vfs::String::less(L"ab", L"AB"));
}

TEST(VfsStringCmpTest, LessCaseIsRawByteOrder)
{
    // lessCase does no folding: uppercase sorts before lowercase (ASCII).
    EXPECT_TRUE(vfs::String::lessCase(L"Zebra", L"apple"));
    EXPECT_FALSE(vfs::String::lessCase(L"apple", L"Zebra"));
    EXPECT_TRUE(vfs::String::equalCase(L"", L""));
}

TEST(VfsStringCmpTest, StrCmpEqualOverloadsAllAgree)
{
    namespace StrCmp = vfs::StrCmp;
    std::string ns1 = "DATA/MAPS.SLF";
    const char* nc2 = "data/maps.slf";
    EXPECT_TRUE(StrCmp::Equal("DATA", "data"));
    EXPECT_TRUE(StrCmp::Equal(ns1, nc2));
    EXPECT_TRUE(StrCmp::Equal(nc2, ns1));
    EXPECT_TRUE(StrCmp::Equal(ns1, "data/MAPS.slf"));
    EXPECT_TRUE(StrCmp::Equal("data/MAPS.slf", ns1));
    EXPECT_FALSE(StrCmp::Equal("DATA", "datb"));
    EXPECT_FALSE(StrCmp::Equal(ns1, "data/ambient.slf"));
    // Mixed empty inputs.
    EXPECT_TRUE(StrCmp::Equal("", ""));
    EXPECT_FALSE(StrCmp::Equal("", "x"));
}

// ---------------------------------------------------------------------------
// Conversion helpers
// ---------------------------------------------------------------------------

TEST(VfsStringConvTest, Utf16RoundTripAscii)
{
    std::string narrow = "Data/Maps/Maps.slf";
    auto wide = vfs::String::as_utf16(narrow);
    EXPECT_EQ(std::wstring(wide.begin(), wide.end()), L"Data/Maps/Maps.slf");
    EXPECT_EQ(vfs::String::as_utf8(std::wstring(wide.begin(), wide.end())), narrow);
}

TEST(VfsStringConvTest, Utf16RoundTripUmlauts)
{
    // U+00E4 (a-umlaut) is valid UTF-8 and fits wchar_t on Windows.
    std::string narrow = "M\xC3\xBCnchen"; // "München" in UTF-8
    auto wide = vfs::String::as_utf16(narrow);
    std::wstring expected;
    expected.push_back(L'M');
    expected.push_back(L'\x00FC'); // U+00FC little-endian on Windows (UCS-2 wchar)
    expected.append(L"nchen");
    EXPECT_EQ(std::wstring(wide.begin(), wide.end()), expected);
    EXPECT_EQ(vfs::String::as_utf8(std::wstring(wide.begin(), wide.end())), narrow);
}

TEST(VfsStringConvTest, Utf16OfEmptyIsEmpty)
{
    EXPECT_TRUE(vfs::String::as_utf16(std::string("")).empty());
    EXPECT_EQ(vfs::String::as_utf8(std::wstring()), "");
}

TEST(VfsStringConvTest, NullCharPtrClearsOutParam)
{
    // Regression guard: a null input must clear the out-param rather than
    // leave a previous conversion result behind (see as_utf16(const char*)).
    vfs::String::str_t out = vfs::String::as_utf16("stale");
    ASSERT_FALSE(out.empty());
    vfs::String::as_utf16((const char*)nullptr, out);
    EXPECT_TRUE(out.empty());
}

TEST(VfsStringConvTest, WidenNarrowRoundTrip)
{
    std::wstring wide = L"Maps.slf";
    std::string narrow;
    EXPECT_GT(vfs::String::narrow(wide, narrow), 0u);
    EXPECT_EQ(narrow, "Maps.slf");

    std::wstring back;
    EXPECT_GT(vfs::String::widen(narrow, back), 0u);
    EXPECT_EQ(back, wide);
}

TEST(VfsStringConvTest, WidenNarrowOfEmptyAreNoOps)
{
    std::string narrow;
    EXPECT_EQ(vfs::String::narrow(std::wstring(), narrow), 0u);
    EXPECT_TRUE(narrow.empty());

    std::wstring wide;
    EXPECT_EQ(vfs::String::widen(std::string(), wide), 0u);
    EXPECT_TRUE(wide.empty());
}

// ---------------------------------------------------------------------------
// String class basics
// ---------------------------------------------------------------------------

TEST(VfsStringClassTest, ConcatenationAndOrdering)
{
    vfs::String a(L"Data");
    vfs::String b(L"/Maps");
    vfs::String sum = a + b;
    EXPECT_EQ(sum.length(), a.length() + b.length());
    EXPECT_TRUE(vfs::String::equal(sum.c_wcs().c_str(), L"Data/Maps"));
    // Operands untouched.
    EXPECT_EQ(a.c_wcs(), std::wstring(L"Data"));
    EXPECT_EQ(b.c_wcs(), std::wstring(L"/Maps"));

    // operator< is raw wide ordering — feeds std::map keys.
    EXPECT_TRUE(vfs::String(L"abc") < vfs::String(L"abd"));
    EXPECT_FALSE(vfs::String(L"abd") < vfs::String(L"abc"));
}