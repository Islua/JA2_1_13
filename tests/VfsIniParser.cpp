// Tests for the VFS ini parsing core: vfs::CReadLine line splitting and
// vfs::PropertyContainer ini loading. This code path persists/reads every
// game config (Ja2.ini, Language.ini, ddraw.ini, vfs_config), so line-ending
// handling (CRLF, LF, stray "\r\r\n" from sloppy writers) and key/value
// extraction are load-bearing.
//
// Files are fed through vfs::CBufferFile (in-RAM tReadableFile), so no disk
// IO and no VFS global initialization are needed; the tReadableFile overload
// of initFromIniFile bypasses getVFS() entirely.
#include <vfs/Core/File/vfs_buffer_file.h>
#include <vfs/Core/vfs_file_raii.h>
#include <vfs/Tools/vfs_parser_tools.h>
#include <vfs/Tools/vfs_property_container.h>

#include <gtest/gtest.h>

#include <memory>
#include <string>

namespace {

// Builds an open-for-reading in-RAM file from raw ini text and wraps it as a
// tReadableFile. The CBufferFile must outlive the returned pointer.
auto makeReadable(vfs::CBufferFile& file, const std::string& content) -> vfs::tReadableFile*
{
	file.write(content.data(), content.size());
	file.setReadPosition(0);
	return vfs::tReadableFile::cast(&file);
}

} // namespace

class CReadLineTest : public testing::Test
{
protected:
	// Description: reads all lines from an in-RAM file containing content.
	// Inputs: content - raw file bytes (any line-ending style).
	// Outputs: vector of lines as CReadLine splits them (terminators removed).
	auto readAll(const std::string& content) -> std::vector<std::string>
	{
		std::vector<std::string> lines;
		std::string line;
		vfs::CReadLine rl(*makeReadable(file, content));
		while (rl.getLine(line))
		{
			lines.push_back(line);
		}
		return lines;
	}

private:
	vfs::CBufferFile file;
};

TEST_F(CReadLineTest, ParsesCrlfLines)
{
	EXPECT_EQ(readAll("first\r\nsecond\r\nthird\r\n"),
	          (std::vector<std::string>{"first", "second", "third"}));
}

TEST_F(CReadLineTest, ParsesLfLines)
{
	EXPECT_EQ(readAll("first\nsecond\n"), (std::vector<std::string>{"first", "second"}));
}

TEST_F(CReadLineTest, SwallowsStraySecondCr)
{
	// regression: "\r\r\n" line endings used to stop line iteration dead,
	// silently losing every line after the first (ja2.ini -> VFS init fails)
	EXPECT_EQ(readAll("[Language]\r\r\nLANGUAGE = GERMAN\r\r\n"),
	          (std::vector<std::string>{"[Language]", "LANGUAGE = GERMAN"}));
}

TEST_F(CReadLineTest, HandlesMixedLineEndings)
{
	// lone "\r" counts as a line break: "a\r\nb\rc..." yields a, b, c...
	EXPECT_EQ(readAll("a\r\nb\rc\r\r\nd"),
	          (std::vector<std::string>{"a", "b", "c", "d"}));
}

TEST_F(CReadLineTest, LoneCrMidBufferKeepsTextBeforeIt)
{
	// regression: "a\rb" used to drop "a" entirely (fillBuffer discarded the
	// partial line); the CR must terminate the line, not swallow it
	EXPECT_EQ(readAll("a\rb"), (std::vector<std::string>{"a", "b"}));
}

TEST_F(CReadLineTest, LastLineWithoutNewlineIsReturned)
{
	EXPECT_EQ(readAll("one\r\ntwo"), (std::vector<std::string>{"one", "two"}));
}

TEST_F(CReadLineTest, EmptyFileYieldsNothing)
{
	// regression: _buffer_last used to start uninitialized; on an empty file
	// fromBuffer() scanned indeterminate memory and yielded empty lines
	// endlessly instead of reporting EOF
	EXPECT_TRUE(readAll("").empty());
}

TEST_F(CReadLineTest, LineLongerThanBufferIsJoined)
{
	// BUFFER_SIZE is 1024 bytes; a longer line must be reassembled across
	// buffer refills instead of being split.
	const std::string longLine(1500, 'x');
	EXPECT_EQ(readAll(longLine + "\r\nnext\r\n"),
	          (std::vector<std::string>{longLine, "next"}));
}

TEST_F(CReadLineTest, StripsUtf8Bom)
{
	EXPECT_EQ(readAll("\xef\xbb\xbf[A]\r\nK = V\r\n"),
	          (std::vector<std::string>{"[A]", "K = V"}));
}

class PropertyContainerTest : public testing::Test
{
protected:
	// Description: parses raw ini text into a fresh container.
	// Inputs: content - raw file bytes.
	// Outputs: the parsed container.
	auto parse(const std::string& content) -> vfs::PropertyContainer
	{
		vfs::PropertyContainer props;
		EXPECT_TRUE(props.initFromIniFile(makeReadable(file, content)));
		return props;
	}

	// Description: UTF-8 view of a property value (empty string if absent).
	// Inputs: props/key - container and section+key pair.
	// Outputs: value converted back to narrow text.
	// Note: getStringProperty is non-const in the VFS API, hence the
	// non-const container reference.
	static auto utf8Of(vfs::PropertyContainer& props, const wchar_t* section,
	                   const wchar_t* key) -> std::string
	{
		return props.getStringProperty(vfs::String(section), vfs::String(key)).utf8();
	}

private:
	vfs::CBufferFile file;
};

TEST_F(PropertyContainerTest, ParsesSectionsAndPairs)
{
	auto props = parse("[Language]\r\nLANGUAGE = GERMAN\r\n[ddraw]\r\nwidth = 1280\r\n");
	EXPECT_EQ(utf8Of(props, L"Language", L"LANGUAGE"), "GERMAN");
	EXPECT_EQ(utf8Of(props, L"ddraw", L"width"), "1280");
}

TEST_F(PropertyContainerTest, IgnoresCommentsBlankAndWhitespaceLines)
{
	auto props = parse("; comment\n! bang\r\n# hash\r\n   \r\n[A]\r\nK = 1\r\n");
	EXPECT_EQ(utf8Of(props, L"A", L"K"), "1");
}

TEST_F(PropertyContainerTest, TrimsKeyAndValue)
{
	auto props = parse("[A]\r\n   \tKEY \t = \t value with spaces \t \r\n");
	EXPECT_EQ(utf8Of(props, L"A", L"KEY"), "value with spaces");
}

TEST_F(PropertyContainerTest, DuplicateKeyOverwrites)
{
	// plain "=" is Set semantics: last occurrence wins (ini convention)
	auto props = parse("[A]\r\nK = 1\r\nK = 2\r\n");
	EXPECT_EQ(utf8Of(props, L"A", L"K"), "2");
}

TEST_F(PropertyContainerTest, PlusEqualsAppendsWithComma)
{
	// "+=" accumulates list values, e.g. the vfs_config LOCATIONS lines
	auto props = parse("[P]\r\nLOCATIONS += Ambient, Anims\r\nLOCATIONS += Maps\r\n");
	EXPECT_EQ(utf8Of(props, L"P", L"LOCATIONS"), "Ambient, Anims, Maps");
}

TEST_F(PropertyContainerTest, PlusEqualsWithoutSpaceAppendsToo)
{
	auto props = parse("[P]\r\nK+=a\r\nK+=b\r\n");
	EXPECT_EQ(utf8Of(props, L"P", L"K"), "a, b");
}

TEST_F(PropertyContainerTest, PlusInValueIsKept)
{
	// '+' on the value side is ordinary text, not an operator
	auto props = parse("[A]\r\nK = +5\r\n");
	EXPECT_EQ(utf8Of(props, L"A", L"K"), "+5");
}

TEST_F(PropertyContainerTest, DropsKeyValueBeforeFirstSection)
{
	auto props = parse("ORPHAN = 1\r\n[A]\r\nK = 2\r\n");
	// orphan line is rejected (logged), not stored under an empty section
	EXPECT_EQ(utf8Of(props, L"", L"ORPHAN"), "");
	EXPECT_EQ(utf8Of(props, L"A", L"K"), "2");
}

TEST_F(PropertyContainerTest, EmptyKeyLineRejected)
{
	// hardening: a line starting with the separator ("= v") or a bare "+="
	// must not produce an empty-key property
	auto props = parse("[A]\r\n= no key\r\n+=\r\nK = 1\r\n");
	EXPECT_FALSE(props.hasProperty(vfs::String(L"A"), vfs::String(L"")));
	EXPECT_EQ(utf8Of(props, L"A", L"K"), "1");
}

TEST_F(PropertyContainerTest, StrayPlusDoesNotSplitKeyValue)
{
	// hardening: a '+' that is not the "+=" operator is part of the key.
	// The old find_first_of(L"+=") split "K+ v = x" into key "K" and
	// value "v = x"; now the whole left side is the key.
	auto props = parse("[A]\r\nK+ v = x\r\nJ = 1\r\n");
	EXPECT_EQ(utf8Of(props, L"A", L"K"), "");
	EXPECT_EQ(utf8Of(props, L"A", L"K+ v"), "x");
	EXPECT_EQ(utf8Of(props, L"A", L"J"), "1");
}

TEST_F(PropertyContainerTest, ParsesLanguageIniAsWrittenByCycleLanguageOption)
{
	// byte-for-byte the output of CycleLanguageOption() in sgp/sgp.cpp
	auto props = parse("[Language]\r\nLANGUAGE = GERMAN\r\n");
	EXPECT_EQ(utf8Of(props, L"Language", L"LANGUAGE"), "GERMAN");
}

TEST_F(PropertyContainerTest, BomPrefixedIniParses)
{
	auto props = parse("\xef\xbb\xbf[Language]\r\nLANGUAGE = RUSSIAN\r\n");
	EXPECT_EQ(utf8Of(props, L"Language", L"LANGUAGE"), "RUSSIAN");
}

TEST_F(PropertyContainerTest, StrayDoubleCrDoesNotTruncateParsing)
{
	// regression mirror of the CReadLine "\r\r\n" fix at the container level:
	// a hand-edited Language.ini with doubled CRs must parse completely
	auto props = parse("[Language]\r\r\nLANGUAGE = GERMAN\r\r\nOther\r = \r");
	EXPECT_EQ(utf8Of(props, L"Language", L"LANGUAGE"), "GERMAN");
}