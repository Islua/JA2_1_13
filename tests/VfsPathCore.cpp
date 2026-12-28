// Extended tests for vfs::Path (ext/VFS/src/Core/vfs_path.cpp).
//
// tests/VfsPath.cpp already pins the core normalization, split and compare
// behavior; this file covers the remaining edges: drive-letter paths,
// separator-only inputs, leading "./" removal, parent-dot trailing quirk,
// the String concatenation overload, splitLast on an empty path, dot-file
// rules for extension(), and the $(VAR) environment expansion.

#include <gtest/gtest.h>

#include <stdlib.h>  // _wputenv_s for the expandEnv fixtures

#include <string>

#include <vfs/Core/vfs_path.h>
#include <vfs/Core/vfs_string.h>

namespace
{
	std::string AsNarrow(vfs::Path const& p)
	{
		return p.to_string();
	}

	// Removes a test env var after use (empty value deletes it).
	void RemoveEnv(const wchar_t* name)
	{
		std::wstring cmd(name);
		cmd += L"=";
		_wputenv_s(cmd.c_str(), L"");
	}
}

// ---------------------------------------------------------------------------
// Normalization edges
// ---------------------------------------------------------------------------

TEST(VfsPathEdgeTest, DriveColonIsPreserved)
{
	vfs::Path p(L"C:\\Data");
	EXPECT_EQ(AsNarrow(p), "C:\\Data");
}

TEST(VfsPathEdgeTest, SeparatorOnlyPathsBecomeEmpty)
{
	// Quirk: a lone separator is both the only separator AND a trailing one,
	// so the trailing-strip erases the whole path. Path("/") is NOT a root.
	EXPECT_TRUE(vfs::Path(L"/").empty());
	EXPECT_TRUE(vfs::Path(L"//").empty());
	EXPECT_EQ(vfs::Path(L"/").length(), 0u);
}

TEST(VfsPathEdgeTest, LeadingDotSlashRemoved)
{
	// "a/./b" is covered elsewhere; pin the "./" PREFIX removal (the
	// dedicated first branch of removeDots).
	vfs::Path p(L"./a/b");
	EXPECT_EQ(AsNarrow(p), "a\\b");
}

TEST(VfsPathEdgeTest, TrailingParentDotHasNoSeparatorToMatch)
{
	// The ".." collapse needs the pattern "<sep>..<sep>"; a path ENDING in
	// ".." has no closing separator, so the segment survives.
	vfs::Path p(L"a/b/..");
	EXPECT_EQ(AsNarrow(p), "a\\b\\..");
}

TEST(VfsPathEdgeTest, StandaloneParentDotSurvives)
{
	// Without any separator no dot processing runs at all.
	vfs::Path p(L"..");
	EXPECT_EQ(AsNarrow(p), "..");
}

// ---------------------------------------------------------------------------
// Concatenation gaps
// ---------------------------------------------------------------------------

TEST(VfsPathConcatTest, JoinedOperandNormalizesInternally)
{
	// The operand's trailing separator was already stripped by its own
	// constructor; the join then produces one clean path.
	vfs::Path p(L"a");
	p += vfs::Path(L"b\\c\\");
	EXPECT_EQ(AsNarrow(p), "a\\b\\c");
}

TEST(VfsPathConcatTest, StringOverloadMatchesPathOverload)
{
	vfs::Path p(L"Data");
	p += vfs::String(L"Maps");
	EXPECT_EQ(AsNarrow(p), "Data\\Maps");
}

// ---------------------------------------------------------------------------
// Comparison operator overloads
// ---------------------------------------------------------------------------

TEST(VfsPathCompareTest, FreeOperatorsCoverStringForms)
{
	// Note 1: the free operator== family lives at GLOBAL scope, and bare
	// p == L"..." is ambiguous via ADL — always qualify explicitly.
	// Note 2: the right-hand side is compared RAW (no normalization), so
	// the separator trap applies: Path("Data/Maps") normalizes to
	// "Data\Maps" and never equals a forward-slashed literal (the header
	// warns about exactly this). Case still folds.
	vfs::Path p(L"Data/Maps");

	EXPECT_TRUE(operator==(p, std::wstring(L"DATA\\MAPS")));
	EXPECT_TRUE(operator==(p, vfs::String::str_t(L"data\\maps")));
	EXPECT_TRUE(operator==(p, vfs::String(L"Data\\MAPS")));
	EXPECT_TRUE(operator==(p, L"data\\maps"));
	EXPECT_FALSE(operator==(p, L"data/maps"));  // separator mismatch
	EXPECT_FALSE(operator==(p, L"data\\mapb"));
}

// ---------------------------------------------------------------------------
// splitLast / splitFirst quirks
// ---------------------------------------------------------------------------

TEST(VfsPathSplitTest, SplitOnEmptyPathLeavesOutputsUntouched)
{
	// Quirk: the static split helper returns early for an empty path, so
	// even pre-filled output parameters survive completely.
	vfs::Path p;
	vfs::Path head(L"keepHead"), last(L"keepLast");
	p.splitLast(head, last);
	EXPECT_EQ(AsNarrow(head), "keepHead");
	EXPECT_EQ(AsNarrow(last), "keepLast");
}

// ---------------------------------------------------------------------------
// extension() edges
// ---------------------------------------------------------------------------

TEST(VfsPathExtensionTest, MultipleDotsUseLastSegment)
{
	vfs::String ext;
	vfs::Path p(L"maps.big.slf");
	ASSERT_TRUE(p.extension(ext));
	EXPECT_EQ(AsNarrow(ext), "slf");
}

TEST(VfsPathExtensionTest, DotFileHasNoExtension)
{
	// The scan runs while i > 0, so a dot at position 0 is out of range:
	// ".hidden" reports NO extension (the name is kept by design elsewhere).
	vfs::String ext;
	EXPECT_FALSE(vfs::Path(L".hidden").extension(ext));
}

// ---------------------------------------------------------------------------
// expandEnv
// ---------------------------------------------------------------------------

TEST(VfsPathExpandEnvTest, ReplacesSingleAndMultipleVariables)
{
	ASSERT_EQ(_wputenv_s(L"JA2_TEST_VA", L"C:\\maps"), 0);
	ASSERT_EQ(_wputenv_s(L"JA2_TEST_VB", L"B2"), 0);

	vfs::Path p(L"$(JA2_TEST_VA)\\x.slf");
	ASSERT_TRUE(p.expandEnv());
	EXPECT_EQ(AsNarrow(p), "C:\\maps\\x.slf");

	// Both variables resolve in the same pass; the stack pops back-to-front
	// so earlier replacement offsets stay valid.
	vfs::Path p2(L"$(JA2_TEST_VA)\\$(JA2_TEST_VB)");
	ASSERT_TRUE(p2.expandEnv());
	EXPECT_EQ(AsNarrow(p2), "C:\\maps\\B2");

	RemoveEnv(L"JA2_TEST_VA");
	RemoveEnv(L"JA2_TEST_VB");
}

TEST(VfsPathExpandEnvTest, MissingVariableExpandsToEmpty)
{
	// Quirk: _wdupenv_s reports "not found" as err == 0 with a NULL buffer,
	// so vfs::OS::getEnv claims success with an empty value and the
	// variable is simply STRIPPED — expandEnv still returns true.
	vfs::Path p(L"$(JA2_NO_SUCH_VAR_X)\\x");
	EXPECT_TRUE(p.expandEnv());
	EXPECT_EQ(AsNarrow(p), "\\x");
}

TEST(VfsPathExpandEnvTest, DollarWithoutSyntaxIsNoop)
{
	// "$ (" is not adjacent, so the syntax scan never arms. Note the path is
	// NOT normalized because doCheck only re-runs after a substitution.
	vfs::Path p(L"$ (JA2_TEST_VA)");
	ASSERT_TRUE(p.expandEnv());
	EXPECT_EQ(AsNarrow(p), "$ (JA2_TEST_VA)");

	vfs::Path plain(L"plain/path");
	EXPECT_TRUE(plain.expandEnv());
	EXPECT_EQ(AsNarrow(plain), "plain\\path");
}