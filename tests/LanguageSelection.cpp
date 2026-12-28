// Runtime language selection contract tests for i18n/language.cpp.
// Covers: languageNames/enum bijection, SetLanguageFromName resolution
// (case-insensitive + unknown fallback), GetLanguagePrefix naming used for
// German.* table lookups, and MAX_MESSAGES_ON_MAP_BOTTOM row layout.
#include <language.hpp>

#include "DEBUG.H" // signatures for the _DebugMessage / String stubs below

#include <gtest/gtest.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <type_traits>

// language.cpp calls FastDebugMsg (compiled to _DebugMessage in _DEBUG
// builds) on the unknown-language path. Provide headless stubs so the test
// target links without the sgp logger.
void _DebugMessage(const char*, unsigned, const char*) {}

// Description: minimal printf-style formatter replacing the sgp String().
// Inputs: format - printf format; ... - format arguments.
// Outputs: pointer to a static buffer holding the formatted text.
STR8 String(const STR8 format, ...)
{
	static CHAR8 buffer[1024];
	va_list args;
	va_start(args, format);
	_vsnprintf_s(buffer, sizeof(buffer), _TRUNCATE, format, args);
	va_end(args);
	return buffer;
}

namespace {

// Saves and restores the global language state so tests stay order-independent.
class LanguageSelection : public testing::Test
{
protected:
	void SetUp() override
	{
		savedLang = g_lang;
		savedRows = MAX_MESSAGES_ON_MAP_BOTTOM;
	}

	void TearDown() override
	{
		// restore via the public resolver; savedLang always has a name entry
		for (const auto& entry : i18n::languageNames)
		{
			if (entry.lang == savedLang)
			{
				SetLanguageFromName(entry.name);
				break;
			}
		}
	}

private:
	i18n::Lang savedLang = i18n::Lang::en;
	int savedRows = 9;
};

constexpr auto langCount() -> size_t
{
	return sizeof(i18n::languageNames) / sizeof(i18n::languageNames[0]);
}

// Lang values are contiguous from 0 (en) to zh; count = zh's value + 1.
constexpr auto underlyingCount() -> size_t
{
	return static_cast<size_t>(std::underlying_type_t<i18n::Lang>(i18n::Lang::zh)) + 1;
}

} // namespace

TEST_F(LanguageSelection, EveryLangValueHasExactlyOneName)
{
	// The Options cycle row indexes languageNames by the Lang enum value;
	// a missing or duplicated entry would silently break the cycle.
	EXPECT_EQ(langCount(), underlyingCount());
	for (int v = 0; v < static_cast<int>(underlyingCount()); ++v)
	{
		const auto lang = static_cast<i18n::Lang>(v);
		int matches = 0;
		for (const auto& entry : i18n::languageNames)
		{
			if (entry.lang == lang)
			{
				++matches;
			}
		}
		EXPECT_EQ(matches, 1) << "Lang enum value " << v;
	}
}

TEST_F(LanguageSelection, SetLanguageFromNameAppliesEveryLanguage)
{
	for (const auto& entry : i18n::languageNames)
	{
		SetLanguageFromName(entry.name);
		EXPECT_EQ(g_lang, entry.lang) << entry.name;
		// map-bottom rows: 6 for Chinese, 9 for all other built-in languages
		EXPECT_EQ(MAX_MESSAGES_ON_MAP_BOTTOM, entry.lang == i18n::Lang::zh ? 6 : 9)
			<< entry.name;
	}
}

TEST_F(LanguageSelection, SetLanguageFromNameIsCaseInsensitive)
{
	// Language.ini may carry any casing (hand-edited or wrapper-written).
	SetLanguageFromName("german");
	EXPECT_EQ(g_lang, i18n::Lang::de);
	SetLanguageFromName("GeRmAn");
	EXPECT_EQ(g_lang, i18n::Lang::de);
}

TEST_F(LanguageSelection, UnknownNameFallsBackToBuildDefault)
{
	// A stale/garbage Language.ini must not hard-fail the boot: fall back to
	// the compiled-in default (English) and keep the layout constants sane.
	SetLanguageFromName("KLINGON");
	EXPECT_EQ(g_lang, i18n::Lang::en);
	EXPECT_EQ(MAX_MESSAGES_ON_MAP_BOTTOM, 9);

	SetLanguageFromName("");
	EXPECT_EQ(g_lang, i18n::Lang::en);
}

TEST_F(LanguageSelection, GetLanguagePrefixMatchesDataFileConvention)
{
	// GetLanguagePrefix() feeds AddLanguagePrefix(): "German" tables etc.
	// Must stay in sync with the German.*.<table> file naming on disk.
	struct Expectation { i18n::Lang lang; const char* prefix; };
	const Expectation expectations[] = {
		{ i18n::Lang::en, "" },
		{ i18n::Lang::de, "German." },
		{ i18n::Lang::ru, "Russian." },
		{ i18n::Lang::nl, "Dutch." },
		{ i18n::Lang::pl, "Polish." },
		{ i18n::Lang::fr, "French." },
		{ i18n::Lang::it, "Italian." },
		{ i18n::Lang::zh, "Chinese." },
	};
	ASSERT_EQ(langCount(), std::size(expectations));
	for (const auto& want : expectations)
	{
		SetLanguageFromName(std::string{ [&] {
			for (const auto& entry : i18n::languageNames)
			{
				if (entry.lang == want.lang) return entry.name;
			}
			return "ENGLISH";
		}() });
		EXPECT_STREQ(GetLanguagePrefix(), want.prefix);
	}
}