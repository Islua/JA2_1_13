// Tests for sgp/stringicmp.cpp — TStringiLess, the case-insensitive
// comparator used to sort VFS paths and INI keys.
//
// Pure logic; the tests pin ordering semantics that map/directory lookups
// depend on (stable case-insensitive total order, prefix rules).

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "stringicmp.h"

TEST(StringICmpTest, EqualIgnoringCaseIsNotLess)
{
    TStringiLess less;
    EXPECT_FALSE(less("ABC", "abc"));
    EXPECT_FALSE(less("abc", "ABC"));
    EXPECT_FALSE(less("", ""));
}

TEST(StringICmpTest, OrdersByLetterRegardlessOfCase)
{
    TStringiLess less;
    EXPECT_TRUE(less("apple", "Banana"));
    EXPECT_FALSE(less("Banana", "apple"));
    // Case must not leak into the comparison: 'B' < 'a' in ASCII but the
    // comparator folds case, so "banana" < "Apple" is false.
    EXPECT_FALSE(less("banana", "Apple"));
    EXPECT_TRUE(less("Apple", "banana"));
}

TEST(StringICmpTest, PrefixIsLessThanExtension)
{
    TStringiLess less;
    EXPECT_TRUE(less("file", "file.txt"));
    EXPECT_FALSE(less("file.txt", "file"));
    EXPECT_TRUE(less("", "anything"));
    EXPECT_FALSE(less("anything", ""));
}

TEST(StringICmpTest, DigitsSortByValueOfUpperMappedChar)
{
    TStringiLess less;
    EXPECT_TRUE(less("a1", "a2"));
    EXPECT_FALSE(less("a2", "a1"));
    EXPECT_TRUE(less("A0", "a1")); // '0' < 'A' folded to 'a'
}

TEST(StringICmpTest, ActsAsStrictWeakOrderingForStdAlgorithms)
{
    // The comparator feeds std::map/set ordering and std::sort; verify it
    // satisfies the requirements on a mixed-case batch.
    std::vector<std::string> items = {"delta", "Alpha", "CHARLIE", "bravo", "alpha", "BRAVO"};
    std::sort(items.begin(), items.end(), TStringiLess());

    // Case-insensitively the multiset must come out grouped and sorted;
    // equal-ignoring-case entries keep distinct identity but adjacent order.
    const std::vector<std::string> expected = {
        "Alpha", "alpha", "bravo", "BRAVO", "CHARLIE", "delta"};
    EXPECT_EQ(items, expected);

    // Irreflexivity: no element compares less than itself.
    for (auto const& s : items)
    {
        EXPECT_FALSE(TStringiLess()(s, s));
    }
}