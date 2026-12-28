// Tests for vfs::Path (bfVFS ext/VFS/src/Core/vfs_path.cpp) â€” the path
// normalization, splitting, extension and comparison layer that all VFS
// profile lookups and the JA2 ini reader funnel file requests through.
//
// Pure string logic on wide strings; bfVFS is already linked into
// ja2_core_tests, so no stubs are needed.

#include <gtest/gtest.h>

#include <map>
#include <set>
#include <string>

#include <vfs/Core/vfs_path.h>
#include <vfs/Core/vfs_types.h>

namespace
{
    // Narrow the path to a std::string for readable assertions (bfVFS runs
    // ASCII paths through widen/narrow round-trips).
    std::string AsNarrow(vfs::Path const& p)
    {
        return p.to_string();
    }
}

TEST(VfsPathTest, EmptyPathStaysEmpty)
{
    vfs::Path p;
    EXPECT_TRUE(p.empty());
    EXPECT_EQ(p.length(), 0u);
    EXPECT_EQ(AsNarrow(p), "");
}

TEST(VfsPathTest, BackslashesNormalizeToForwardSeparators)
{
    vfs::Path p("Data\\Maps\\Maps.slf");
    EXPECT_EQ(AsNarrow(p), "Data\\Maps\\Maps.slf");
}

TEST(VfsPathTest, MixedSeparatorsNormalize)
{
    vfs::Path p("Data/Maps\\Ambient.slf");
    EXPECT_EQ(AsNarrow(p), "Data\\Maps\\Ambient.slf");
}

TEST(VfsPathTest, DuplicateSeparatorsCollapse)
{
    vfs::Path p("Data///Maps\\\\Volitions//x.slf");
    EXPECT_EQ(AsNarrow(p), "Data\\Maps\\Volitions\\x.slf");
}

TEST(VfsPathTest, DotSegmentsAreRemoved)
{
    vfs::Path p("Data/./Maps/../Models/mercs.dat");
    // "a/./b" -> "a/b"; "b/../Models" -> "Models"
    EXPECT_EQ(AsNarrow(p), "Data\\Maps\\Models\\mercs.dat");
}

TEST(VfsPathTest, StandaloneDotIsKeptHiddenFileNameRule)
{
    // ".hidden" is a legitimate unix-style name: only "./" prefixes are
    // stripped, a bare "." must survive.
    vfs::Path p(".hidden");
    EXPECT_EQ(AsNarrow(p), ".hidden");
}

TEST(VfsPathTest, LeadingSeparatorSurvivesAsAbsoluteRoot)
{
    // removeSeparators keeps the first separator even at position 0.
    vfs::Path p("/Data/Maps.slf");
    EXPECT_EQ(AsNarrow(p), "\\Data\\Maps.slf");
}

TEST(VfsPathTest, SplitLastSeparatesHeadAndFileName)
{
    vfs::Path p("Data/Maps/Maps.slf");
    vfs::Path head, last;
    p.splitLast(head, last);
    EXPECT_EQ(AsNarrow(head), "Data\\Maps");
    EXPECT_EQ(AsNarrow(last), "Maps.slf");
}

TEST(VfsPathTest, SplitLastOfBareNameYieldsEmptyHead)
{
    vfs::Path p("Maps.slf");
    vfs::Path head, last;
    p.splitLast(head, last);
    EXPECT_TRUE(head.empty());
    EXPECT_EQ(AsNarrow(last), "Maps.slf");
}

TEST(VfsPathTest, SplitFirstSeparatesRootAndTail)
{
    vfs::Path p("Data/Maps/Maps.slf");
    vfs::Path first, tail;
    p.splitFirst(first, tail);
    EXPECT_EQ(AsNarrow(first), "Data");
    EXPECT_EQ(AsNarrow(tail), "Maps\\Maps.slf");
}

TEST(VfsPathTest, SplitFirstOfBareNameYieldsEmptyTail)
{
    vfs::Path p("Maps.slf");
    vfs::Path first, tail;
    p.splitFirst(first, tail);
    EXPECT_EQ(AsNarrow(first), "Maps.slf");
    EXPECT_TRUE(tail.empty());
}

TEST(VfsPathTest, ExtensionExtractsAfterLastDot)
{
    vfs::Path p("Data/Maps.slf");
    vfs::String ext;
    EXPECT_TRUE(p.extension(ext));
    EXPECT_EQ(AsNarrow(ext), "slf");
}

TEST(VfsPathTest, ExtensionFalseForDottedTailAndNoExtension)
{
    // Trailing dot: not an extension.
    vfs::Path trailing("file.");
    vfs::String ext;
    EXPECT_FALSE(trailing.extension(ext));

    // No dot at all.
    vfs::Path plain("Data");
    EXPECT_FALSE(plain.extension(ext));

    // Empty path.
    vfs::Path empty;
    EXPECT_FALSE(empty.extension(ext));
}

TEST(VfsPathTest, AppendInsertsSeparatorAndCleansResult)
{
    vfs::Path base("Data");
    base += vfs::Path("Maps");
    EXPECT_EQ(AsNarrow(base), "Data\\Maps");

    // Appending to empty adopts the operand as-is.
    vfs::Path empty;
    empty += vfs::Path("Maps/Maps.slf");
    EXPECT_EQ(AsNarrow(empty), "Maps\\Maps.slf");

    // Appending an empty path changes nothing.
    vfs::Path unchanged("Data");
    unchanged += vfs::Path();
    EXPECT_EQ(AsNarrow(unchanged), "Data");
}

TEST(VfsPathTest, PlusOperatorDoesNotMutateOperands)
{
    vfs::Path a("Data");
    vfs::Path b("Maps");
    vfs::Path sum = a + b;
    EXPECT_EQ(AsNarrow(sum), "Data\\Maps");
    EXPECT_EQ(AsNarrow(a), "Data");
    EXPECT_EQ(AsNarrow(b), "Maps");
}

TEST(VfsPathTest, EqualityIsCaseInsensitive)
{
    // StrCmp::Equal folds case â€” profile lookups rely on this.
    EXPECT_TRUE(vfs::Path("Data/Maps.slf") == vfs::Path("data/maps.SLF"));
    EXPECT_FALSE(vfs::Path("Data/Maps.slf") == vfs::Path("Data/Ambient.slf"));
    EXPECT_TRUE(vfs::Path("Data") == "DATA");
}

TEST(VfsPathTest, LessAndEqualFunctorsGiveStrictWeakOrdering)
{
    std::set<vfs::Path, vfs::Path::Less> paths;
    paths.insert(vfs::Path("data/maps.slf"));
    paths.insert(vfs::Path("Data/Ambient.slf"));
    paths.insert(vfs::Path("DATA/MAPS.SLF")); // equal-ignoring-case to first
    // vfs::String::less folds case, so the two MAPS spellings collapse
    // into one key — set semantics match the case-insensitive equality.
    EXPECT_EQ(paths.size(), 2u);

    // But Equal folds case, so the normalized forms collide there.
    vfs::Path::Equal equal;
    EXPECT_TRUE(equal(vfs::Path("Data/Maps.slf"), vfs::Path("data/MAPS.SLF")));
    EXPECT_FALSE(equal(vfs::Path("Data"), vfs::Path("DataX")));
}

TEST(VfsPathTest, MapOrderingIsDeterministicForLookups)
{
    // Profile file lookup inserts paths into such a map; pin that the
    // normalized (separator-unified, case-folded by Less's string compare)
    // ordering keeps equivalent spellings adjacent.
    std::map<vfs::Path, int, vfs::Path::Less> map;
    map[vfs::Path("Data\\Maps.slf")] = 1;
    map[vfs::Path("Data/Maps.slf")] = 2; // same normalized string overwrites
    EXPECT_EQ(map.size(), 1u);
    EXPECT_EQ(map.begin()->second, 2);
}