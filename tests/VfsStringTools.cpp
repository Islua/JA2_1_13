// Tests for the bfVFS string/tooling surface used across the mod:
//   - vfs::String UTF-8 <-> UTF-16 conversions (incl. German umlauts)
//   - vfs::StrCmp case-in/sensitive comparisons (char*, std::string, std::wstring, vfs::String)
//   - vfs::CTokenizer splitting
//   - vfs::matchPattern wildcard matching (*.slf, Data-*, exact, ...)
//   - vfs::trimString edge cases
// and vfs::PropertyContainer typed/parsed getters on top of an in-RAM ini file.
//
// No VFS init needed: vfs::String and the tools are self-contained; the
// PropertyContainer tests reuse the in-RAM vfs::CBufferFile pattern from
// tests/VfsIniParser.cpp.
#include <gtest/gtest.h>

#include <vfs/Core/vfs_string.h>
#include <vfs/Core/File/vfs_buffer_file.h>
#include <vfs/Tools/vfs_parser_tools.h>
#include <vfs/Tools/vfs_tools.h>
#include <vfs/Tools/vfs_property_container.h>

#include <list>
#include <memory>
#include <string>
#include <vector>

//=============================================================================
// vfs::String conversions
//=============================================================================

TEST(VfsString, Utf8Utf16RoundTripAscii)
{
	vfs::String s("Hello mercs");
	EXPECT_EQ(s.length(), 11u);
	EXPECT_TRUE(s.empty() == false);
	EXPECT_EQ(vfs::String::as_utf8(s), std::string("Hello mercs"));
}

// Build UTF-8 bytes without raw \xNN escapes: MSVC translates those through
// the source/execution code page, so "Gr\xC3\xBCe" is NOT the byte sequence
// we mean. static_cast keeps the byte values exact.
std::string germanUe8(const std::string& asciiBase)
{
	// "Gr" + U+00FC (ü) as C3 BC + "e"
	std::string s = asciiBase;
	s += static_cast<char>(0xC3); s += static_cast<char>(0xBC);
	s += "e";
	return s;
}

TEST(VfsString, Utf8Utf16RoundTripGermanUmlauts)
{
	// 2-byte UTF-8 sequences must survive the round trip intact: "Grüe"
	std::string bytes = germanUe8("Gr");
	vfs::String s(bytes);
	std::wstring wide;
	wide += L'G'; wide += L'r'; wide += L'\x00FC'; wide += L'e';
	EXPECT_EQ(s.c_wcs(), wide);
	EXPECT_EQ(vfs::String::as_utf8(s), bytes);
}

TEST(VfsString, EmptyAndNullHandling)
{
	vfs::String empty;
	EXPECT_TRUE(empty.empty());
	EXPECT_EQ(empty.length(), 0u);
	EXPECT_EQ(vfs::String::as_utf8(empty), std::string(""));
	EXPECT_TRUE(vfs::String::as_utf16(std::string("")).empty());
	// as_utf16(nullptr) must not crash and must leave output empty
	std::wstring out = L"junk";
	vfs::String::as_utf16((const char*)NULL, out);
	EXPECT_TRUE(out.empty());
}

TEST(VfsString, InvalidUtf8Throws)
{
	// 0xFF is never a valid UTF-8 lead byte
	EXPECT_THROW(vfs::String s(std::string("\xFF\xFE bad")), std::exception);
}

TEST(VfsString, NarrowWidenAscii)
{
	// locale-based narrow/widen: ASCII-only to stay locale-independent
	std::wstring w = L"Data-1.13";
	std::string n;
	EXPECT_EQ(vfs::String::narrow(w, n), w.length());
	EXPECT_EQ(n, std::string("Data-1.13"));

	std::wstring back;
	EXPECT_EQ(vfs::String::widen(std::string("Data-1.13"), back), 9u);
	EXPECT_EQ(back, w);

	// empty inputs must be no-ops, not failures
	std::wstring emptyWide;
	std::string emptyNarrow;
	EXPECT_EQ(vfs::String::widen(std::string(""), emptyWide), 0u);
	EXPECT_EQ(vfs::String::narrow(std::wstring(L""), emptyNarrow), 0u);
}

TEST(VfsString, Concatenation)
{
	vfs::String a(vfs::String::as_utf16(std::string("Data-")));
	vfs::String b(vfs::String::as_utf16(std::string("1.13")));
	vfs::String sum = a + b;
	EXPECT_EQ(vfs::String::as_utf8(sum), std::string("Data-1.13"));
	a += b;
	EXPECT_EQ(vfs::String::as_utf8(a), std::string("Data-1.13"));
}

//=============================================================================
// vfs::StrCmp
//=============================================================================

TEST(VfsStrCmp, EqualIsCaseInsensitive)
{
	// this is how the ini parser compares section/key names
	EXPECT_TRUE(vfs::StrCmp::Equal("GERMAN", "german"));
	EXPECT_TRUE(vfs::StrCmp::Equal(std::string("German.Foo.xml"), std::string("GERMAN.FOO.xml")));
	EXPECT_FALSE(vfs::StrCmp::Equal("German", "english"));
	EXPECT_TRUE(vfs::StrCmp::Equal(std::wstring(L"AbC"), L"aBc"));
	EXPECT_TRUE(vfs::StrCmp::Equal(vfs::String(L"Key"), std::wstring(L"key")));
}

TEST(VfsStrCmp, EqualCaseIsSensitive)
{
	EXPECT_FALSE(vfs::StrCmp::EqualCase("GERMAN", "german"));
	EXPECT_TRUE(vfs::StrCmp::EqualCase("German", "German"));
	EXPECT_FALSE(vfs::StrCmp::EqualCase(std::string("abc"), std::string("ab")));
}

TEST(VfsStrCmp, PrefixRelations)
{
	vfs::String shorter(vfs::String::as_utf16(std::string("ger")));
	vfs::String longer(vfs::String::as_utf16(std::string("german")));
	// case-insensitive: "ger" sorts before "german"; equal-prefix strings
	// never compare equal via Equal()
	EXPECT_FALSE(vfs::StrCmp::Equal(shorter, longer));
	EXPECT_TRUE(vfs::StrCmp::Equal(longer, vfs::String(L"GERMAN")));
}

//=============================================================================
// vfs::CTokenizer
//=============================================================================

TEST(VfsTokenizer, SplitsOnComma)
{
	vfs::String list(vfs::String::as_utf16(std::string("Data-1.13,German,English")));
	vfs::CTokenizer tokenizer(list);
	vfs::String token;
	std::vector<std::string> got;
	while (tokenizer.next(token, L',')) got.push_back(vfs::String::as_utf8(token));
	ASSERT_EQ(got.size(), 3u);
	EXPECT_EQ(got[0], "Data-1.13");
	EXPECT_EQ(got[1], "German");
	EXPECT_EQ(got[2], "English");
	// exhausted tokenizer keeps returning false
	EXPECT_FALSE(tokenizer.next(token, L','));
}

TEST(VfsTokenizer, TrailingAndEmptyTokens)
{
	{
		// trailing separator yields no extra empty token
		vfs::CTokenizer splitter(vfs::String(L"a,"));
		vfs::String t;
		EXPECT_TRUE(splitter.next(t, L',')); EXPECT_EQ(t.c_wcs(), std::wstring(L"a"));
		EXPECT_FALSE(splitter.next(t, L','));
	}
	{
		// empty list: no token at all
		// (braces: "(vfs::String())" would parse as a function declaration -
		// the most vexing parse)
		vfs::CTokenizer splitter{ vfs::String() };
		vfs::String t;
		EXPECT_FALSE(splitter.next(t, L','));
	}
	{
		// custom delimiter
		vfs::CTokenizer splitter(vfs::String(L"x=y z"));
		vfs::String t;
		EXPECT_TRUE(splitter.next(t, L' ')); EXPECT_EQ(t.c_wcs(), std::wstring(L"x=y"));
		EXPECT_TRUE(splitter.next(t, L' ')); EXPECT_EQ(t.c_wcs(), std::wstring(L"z"));
		EXPECT_FALSE(splitter.next(t, L' '));
	}
}

//=============================================================================
// vfs::matchPattern
//=============================================================================

bool matches(const std::wstring& pattern, const std::wstring& subject)
{
	return vfs::matchPattern(vfs::String(pattern), vfs::String(subject));
}

TEST(VfsMatchPattern, ExactMatch)
{
	// NOTE: whole matching is case-INsensitively (literal segments and
	// star-free patterns go through StrCmp::Equal) - ini keys and VFS names
	// match loosely, which the FileExists checks rely on.
	EXPECT_TRUE(matches(L"german.sti", L"german.sti"));
	EXPECT_TRUE(matches(L"german.sti", L"GERMAN.STI"));
	EXPECT_FALSE(matches(L"german.sti", L"english.sti"));
}

TEST(VfsMatchPattern, TrailingStar)
{
	// VFS glob used for e.g. "Data-*.slf" filters
	EXPECT_TRUE(matches(L"Data-*", L"Data-1.13"));
	EXPECT_TRUE(matches(L"Data-*", L"Data-"));
	EXPECT_TRUE(matches(L"Data-*", L"data-1.13")); // case insensitive, including prefix
	EXPECT_FALSE(matches(L"Data-*", L"Maps.slf"));
}

TEST(VfsMatchPattern, LeadingStarAndMiddle)
{
	EXPECT_TRUE(matches(L"*.slf", L"ambient.slf"));
	// '*' matches any chars including the path separator - the VFS relies
	// on this so "Data\\*" style patterns can span directories
	EXPECT_TRUE(matches(L"*.slf", L"Data\\ambient.slf"));
	EXPECT_TRUE(matches(L"a*b", L"axxb"));
	EXPECT_FALSE(matches(L"a*b", L"axxc"));
}

TEST(VfsMatchPattern, EdgeCases)
{
	EXPECT_TRUE(matches(L"*", L"anything"));   // lone star matches all
	EXPECT_FALSE(matches(L"", L"anything"));   // empty pattern matches only empty
	EXPECT_TRUE(matches(L"", L""));
	// "*x": the first pattern char after the star is searched in the subject,
	// then the REST of the pattern is matched from there on - so 'x' does not
	// have to be the last character of the subject
	EXPECT_TRUE(matches(L"*x", L"axxx"));
	EXPECT_TRUE(matches(L"*x", L"x"));
	EXPECT_FALSE(matches(L"*x", L"axxa"));
}

//=============================================================================
// vfs::trimString
//=============================================================================

TEST(VfsTrim, BasicAndEdge)
{
	// the parser relies on trimming \r\n\t/space off ini values;
	// iMaxPos is inclusive-ish and passed as length() by all callers
	EXPECT_EQ(vfs::trimString(std::string("  a b  "), 0u, 7u), std::string("a b"));
	EXPECT_EQ(vfs::trimString(std::wstring(L"\tkey = 1\r"), 0u, 9u), std::wstring(L"key = 1"));
	// inverted range and npos sentinel produce "" (documented quirk:
	// npos is NOT "to end of string" - callers pass explicit lengths)
	EXPECT_EQ(vfs::trimString(std::string("xyz"), 2u, 1u), std::string(""));
	EXPECT_EQ(vfs::trimString(std::string("xyz"), 0u, std::string::npos), std::string(""));
	EXPECT_EQ(vfs::trimString(std::string("xyz"), 0u, 3u), std::string("xyz"));
}

//=============================================================================
// PropertyContainer typed getters (ini -> bool/int/float/list)
//=============================================================================
// Fixture: tiny ini parsed from an in-RAM buffer file.
class TypedGetters : public ::testing::Test
{
protected:
	void SetUp() override
	{
		std::string content =
			"[GLOBAL]\n"
			"BoolTrue = TRUE\n"
			"BoolFalse = false\n"
			"BoolOne = 1\n"
			"BoolZero = 0\n"
			"BoolJunk = vielleicht\n"
			"Int = 123\n"
			"IntJunk = not-a-number\n"
			"Float = 1.5\n"
			"List = a, b ,c\n";
		m_ini.write(content.data(), content.size());
		m_ini.setReadPosition(0);
		ASSERT_TRUE(m_container.initFromIniFile(vfs::tReadableFile::cast(&m_ini)));
	}
	vfs::CBufferFile m_ini;
	vfs::PropertyContainer m_container;
};

TEST_F(TypedGetters, BoolParsing)
{
	auto G = [](const wchar_t* s) { return vfs::String(s); };
	EXPECT_TRUE(m_container.getBoolProperty(G(L"GLOBAL"), G(L"BoolTrue"), false));
	EXPECT_FALSE(m_container.getBoolProperty(G(L"GLOBAL"), G(L"BoolFalse"), true));
	EXPECT_TRUE(m_container.getBoolProperty(G(L"GLOBAL"), G(L"BoolOne"), false));
	EXPECT_FALSE(m_container.getBoolProperty(G(L"GLOBAL"), G(L"BoolZero"), true));
	// unparseable -> caller's default, case-insensitive "TRUE" counts
	EXPECT_TRUE(m_container.getBoolProperty(G(L"GLOBAL"), G(L"BoolJunk"), true));
	EXPECT_FALSE(m_container.getBoolProperty(G(L"GLOBAL"), G(L"Missing"), false));
}

TEST_F(TypedGetters, IntFloatClampingAndDefaults)
{
	auto G = [](const wchar_t* s) { return vfs::String(s); };
	EXPECT_EQ(m_container.getIntProperty(G(L"GLOBAL"), G(L"Int"), 0), 123);
	EXPECT_EQ(m_container.getIntProperty(G(L"GLOBAL"), G(L"IntJunk"), 77), 77);
	// min/max overload clamps
	EXPECT_EQ(m_container.getIntProperty(G(L"GLOBAL"), G(L"Int"), 0, 1, 100), 100);
	EXPECT_DOUBLE_EQ(m_container.getFloatProperty(G(L"GLOBAL"), G(L"Float"), 0.0), 1.5);
	EXPECT_DOUBLE_EQ(m_container.getFloatProperty(G(L"GLOBAL"), G(L"IntJunk"), 2.5, -1.0, 1.0), 1.0);
}

TEST_F(TypedGetters, LargeUnsignedProperty)
{
	auto G = [](const wchar_t* s) { return vfs::String(s); };
	m_container.setStringProperty(G(L"GLOBAL"), G(L"Big"), G(L"12345678901234"));
	// plain parse and max-clamp must use the same unsigned code path
	EXPECT_EQ(m_container.getUIntProperty(G(L"GLOBAL"), G(L"Big"), 0),
		(vfs::UInt64)12345678901234ULL);
	EXPECT_EQ(m_container.getUIntProperty(G(L"GLOBAL"), G(L"Big"), 0, 0, 12345678901233ULL),
		(vfs::UInt64)12345678901233ULL);
}

TEST_F(TypedGetters, StringListProperty)
{
	auto G = [](const wchar_t* s) { return vfs::String(s); };
	std::list<vfs::String> items;
	EXPECT_TRUE(m_container.getStringListProperty(G(L"GLOBAL"), G(L"List"), items, vfs::String()));
	ASSERT_EQ(items.size(), 3u);
	auto it = items.begin();
	EXPECT_EQ(vfs::trimString(it->c_wcs(), 0, it->length()), std::wstring(L"a"));
	++it;
	EXPECT_EQ(vfs::trimString(it->c_wcs(), 0, it->length()), std::wstring(L"b"));
	++it;
	EXPECT_EQ(vfs::trimString(it->c_wcs(), 0, it->length()), std::wstring(L"c"));
	// missing key -> false + list untouched
	std::list<vfs::String> none;
	EXPECT_FALSE(m_container.getStringListProperty(G(L"GLOBAL"), G(L"Nope"), none, vfs::String()));
	EXPECT_TRUE(none.empty());
}