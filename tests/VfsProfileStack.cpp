// Tests for bfVFS profile plumbing (ext/VFS/src/Core/vfs_profile.cpp):
// CVirtualProfile location mapping/routing and CProfileStack ordering rules.
//
// Only in-memory fake locations are used; no VFS global init required.
// popProfile is deliberately not covered — it reaches into the getVFS()
// global and the log module, which are out of scope for headless tests.

#include <gtest/gtest.h>

#include <list>
#include <string>
#include <vector>

#include <vfs/Core/vfs_debug.h>
#include <vfs/Core/vfs_profile.h>
#include <vfs/Core/Interface/vfs_location_interface.h>

// ---------------------------------------------------------------------------
// FakeLocation: minimal IBaseLocation serving a fixed subdir list and
// recording every getFile request routed to it.
// ---------------------------------------------------------------------------
class FakeLocation : public vfs::IBaseLocation
{
public:
	explicit FakeLocation(vfs::Path path, std::list<vfs::Path> subDirs = {})
		: m_path(std::move(path)), m_subDirs(std::move(subDirs))
	{
	}

	bool implementsWritable() override { return false; }
	bool implementsReadable() override { return true; }
	vfs::Path const& getPath() override { return m_path; }
	bool fileExists(vfs::Path const&) override { return false; }

	vfs::IBaseFile* getFile(vfs::Path const& sFileName) override
	{
		m_requestedFiles.push_back(sFileName());
		return nullptr; // fakes serve no files; routing is what's under test
	}

	vfs::TIterator<vfs::IBaseFile> begin() override { return vfs::TIterator<vfs::IBaseFile>(); } // no files

	void getSubDirList(std::list<vfs::Path>& rlSubDirs) override
	{
		rlSubDirs.insert(rlSubDirs.end(), m_subDirs.begin(), m_subDirs.end());
	}

	std::vector<std::wstring> m_requestedFiles;

private:
	vfs::Path m_path;
	std::list<vfs::Path> m_subDirs;
};

// ---------------------------------------------------------------------------
// Location enumeration helper.
// ---------------------------------------------------------------------------
static std::vector<vfs::IBaseLocation*> CollectLocations(vfs::CVirtualProfile& prof)
{
	std::vector<vfs::IBaseLocation*> out;
	for (auto it = prof.begin(); !it.end(); it.next())
	{
		out.push_back(it.value());
	}
	return out;
}

// ---------------------------------------------------------------------------
// CVirtualProfile: location mapping and file routing.
// ---------------------------------------------------------------------------

TEST(VfsProfileLocationTest, AddLocationMapsEverySubDir)
{
	vfs::CVirtualProfile prof(L"P", vfs::Path(L"."));
	auto* loc = new FakeLocation(vfs::Path(L"data"),
		{ vfs::Path(L"data"), vfs::Path(L"data\\maps"), vfs::Path(L"fonts") });
	prof.addLocation(loc);

	EXPECT_EQ(prof.getLocation(vfs::Path(L"data")), loc);
	EXPECT_EQ(prof.getLocation(vfs::Path(L"data\\maps")), loc);
	EXPECT_EQ(prof.getLocation(vfs::Path(L"fonts")), loc);
	EXPECT_EQ(prof.getLocation(vfs::Path(L"nope")), nullptr);
}

TEST(VfsProfileLocationTest, SubDirLookupFoldsCaseViaPathLess)
{
	// The map key comparator is Path::Less (case-insensitive): a differently
	// cased query still finds the mapped location.
	vfs::CVirtualProfile prof(L"P", vfs::Path(L"."));
	auto* loc = new FakeLocation(vfs::Path(L"Data"), { vfs::Path(L"data\\maps") });
	prof.addLocation(loc);

	EXPECT_EQ(prof.getLocation(vfs::Path(L"DATA\\MAPS")), loc);
}

TEST(VfsProfileLocationTest, NullLocationIsIgnored)
{
	vfs::CVirtualProfile prof(L"P", vfs::Path(L"."));
	prof.addLocation(nullptr);
	EXPECT_TRUE(CollectLocations(prof).empty());
}

TEST(VfsProfileLocationTest, SameLocationAddedTwiceStaysOnce)
{
	vfs::CVirtualProfile prof(L"P", vfs::Path(L"."));
	auto* loc = new FakeLocation(vfs::Path(L"data"), { vfs::Path(L"data") });
	prof.addLocation(loc);
	prof.addLocation(loc); // re-add must not duplicate in the list
	EXPECT_EQ(CollectLocations(prof).size(), 1u);
}

TEST(VfsProfileLocationTest, FirstLocationWinsSubDirClash)
{
	// Two locations claiming the same subdir: the first stays mapped (the
	// clash is logged, not fatal), and routing hits the first one only.
	vfs::CVirtualProfile prof(L"P", vfs::Path(L"."));
	auto* first = new FakeLocation(vfs::Path(L"data"), { vfs::Path(L"data") });
	auto* second = new FakeLocation(vfs::Path(L"data"), { vfs::Path(L"data") });
	prof.addLocation(first);
	prof.addLocation(second);

	EXPECT_EQ(prof.getLocation(vfs::Path(L"data")), first);
	EXPECT_EQ(prof.getFile(vfs::Path(L"data\\maps.slf")), nullptr);
	EXPECT_EQ(first->m_requestedFiles.size(), 1u);
	EXPECT_TRUE(second->m_requestedFiles.empty());
}

TEST(VfsProfileLocationTest, GetFileRoutesOnlyViaImmediateParentDir)
{
	vfs::CVirtualProfile prof(L"P", vfs::Path(L"."));
	auto* loc = new FakeLocation(vfs::Path(L"data"), { vfs::Path(L"data") });
	prof.addLocation(loc);

	// getFile splits at the LAST separator and looks up only the immediate
	// parent dir: a file directly under the mapped dir routes fine, and the
	// location receives the full path with dir and file parts intact.
	EXPECT_EQ(prof.getFile(vfs::Path(L"data\\maps.slf")), nullptr);
	ASSERT_EQ(loc->m_requestedFiles.size(), 1u);
	EXPECT_EQ(loc->m_requestedFiles[0].find(L"data\\maps.slf") != std::wstring::npos, true);

	// Deeper nesting ("data\maps\x.slf" -> dir "data\maps") does NOT match
	// the single mapped dir; nothing is routed.
	EXPECT_EQ(prof.getFile(vfs::Path(L"data\\maps\\deeper.slf")), nullptr);
	// Unmapped dir short-circuits before the location is asked.
	EXPECT_EQ(prof.getFile(vfs::Path(L"elsewhere\\a.slf")), nullptr);
	EXPECT_EQ(loc->m_requestedFiles.size(), 1u);
}

TEST(VfsProfileLocationTest, IterationFollowsInsertionOrder)
{
	vfs::CVirtualProfile prof(L"P", vfs::Path(L"."));
	auto* a = new FakeLocation(vfs::Path(L"aaa"));
	auto* b = new FakeLocation(vfs::Path(L"bbb"));
	prof.addLocation(a);
	prof.addLocation(b);

	auto all = CollectLocations(prof);
	ASSERT_EQ(all.size(), 2u);
	EXPECT_EQ(all[0], a);
	EXPECT_EQ(all[1], b);
}

// ---------------------------------------------------------------------------
// CProfileStack: ordering and lookup.
// ---------------------------------------------------------------------------

// Description: build a profile with a dummy location so nothing leaks.
static vfs::CVirtualProfile* MakeProfile(std::wstring const& name, bool writable)
{
	auto* prof = new vfs::CVirtualProfile(name, vfs::Path(L"."), writable);
	prof->addLocation(new FakeLocation(vfs::Path(L"res")));
	return prof;
}

TEST(VfsProfileStackTest, WritableProfilesJumpAheadAndInsertBeforeFirstReadonly)
{
	// Documented insert rule: writable => push_front; readonly => insert
	// directly before the first readonly profile already in the stack.
	vfs::CProfileStack stack;
	auto* a = MakeProfile(L"readonlyA", false);
	auto* b = MakeProfile(L"writeA", true);
	auto* c = MakeProfile(L"readonlyB", false);
	auto* d = MakeProfile(L"writeB", true);
	stack.pushProfile(a); // [A]
	stack.pushProfile(b); // writable: front          [B,A]
	stack.pushProfile(c); // before first readonly:   [B,C,A]
	stack.pushProfile(d); // writable: front          [D,B,C,A]

	EXPECT_EQ(stack.topProfile(), d);

	std::vector<vfs::CVirtualProfile*> order;
	for (auto it = stack.begin(); !it.end(); it.next())
	{
		order.push_back(it.value());
	}
	std::vector<vfs::CVirtualProfile*> expected = { d, b, c, a };
	EXPECT_EQ(order, expected);
}

TEST(VfsProfileStackTest, GetProfileMatchesNameCaseSensitively)
{
	// getProfile compares through StrCmp::EqualCase — despite living in the
	// case-folding VFS namespace it does NOT fold case; pin that surprise.
	vfs::CProfileStack stack;
	auto* prof = MakeProfile(L"Profiles_JA2", false);
	stack.pushProfile(prof);

	EXPECT_EQ(stack.getProfile(L"Profiles_JA2"), prof);
	EXPECT_EQ(stack.getProfile(L"PROFILES_ja2"), nullptr);
	EXPECT_EQ(stack.getProfile(L"missing"), nullptr);
}

TEST(VfsProfileStackTest, GetWriteProfileReturnsFirstWritableOrNull)
{
	vfs::CProfileStack stack;
	auto* ro = MakeProfile(L"ro", false);
	auto* rw = MakeProfile(L"rw", true);
	stack.pushProfile(ro);
	stack.pushProfile(rw);

	EXPECT_EQ(stack.getWriteProfile(), rw);

	vfs::CProfileStack empty; // nothing writable at all => NULL
	EXPECT_EQ(empty.getWriteProfile(), nullptr);
}

TEST(VfsProfileStackTest, EmptyStackHasNoTopProfile)
{
	vfs::CProfileStack stack;
	EXPECT_EQ(stack.topProfile(), nullptr);
}

TEST(VfsProfileStackTest, PushDuplicateNameThrows)
{
	// Name collision is detected case-sensitively (see getProfile above);
	// the rejected object is NOT owned by the stack, so free it here.
	vfs::CProfileStack stack;
	stack.pushProfile(MakeProfile(L"dup", false));
	auto* dup = MakeProfile(L"dup", false);
	EXPECT_THROW(stack.pushProfile(dup), vfs::Exception);
	delete dup;

	// Same name, different case: no collision, push succeeds and the stack
	// takes ownership.
	auto* nearDupe = MakeProfile(L"DUP", false);
 EXPECT_NO_THROW(stack.pushProfile(nearDupe));
}