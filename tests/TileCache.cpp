// Tests for TileEngine/Tile Cache.cpp — the LRU tile imagery cache.
//
// The production unit is compiled headless: the only externals it needs are
// file enumeration and structure/tile-surface loading, all stubbed below with
// a call-tracking fake LoadTileSurface/DeleteTileSurface pair so eviction and
// slot accounting can be observed deterministically.

#include <gtest/gtest.h>

#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>

// Tile Cache.h relies on types from its prerequisite headers
#include "tiledef.h"      // TILE_IMAGERY, HVOBJECT
#include "structure.h"    // STRUCTURE_FILE_REF, DB_STRUCTURE_REF
#include "FileMan.h"      // GETFILESTRUCT, GetFileFirst/Next/Close
#include "Tile Surface.h" // LoadTileSurface, DeleteTileSurface
#include "Tile Cache.h"

// These globals are defined in Tile Cache.cpp but not exported by the header
extern UINT32 guiNumTileCacheStructs;
extern UINT32 guiMaxTileCacheSize;
extern UINT32 guiCurTileCacheSize;
extern INT32 giDefaultStructIndex;
extern TILE_CACHE_STRUCT *gpTileCacheStructInfo;
extern INT16 FindCacheStructDataIndex(STR8 cFilename);

// ---------------------------------------------------------------------------
// Fake tile imagery: heap-allocated zeroed TILE_IMAGERY with a magic marker
// so DeleteTileSurface rejects foreign pointers. pImagery->vo is set to the
// imagery address itself, letting tests confirm GetCachedTileVideoObject
// returns the right surface without a real video object.
// ---------------------------------------------------------------------------
static const INT32 sTileImageryMagic = 0x7EA71137;
static INT32 sAliveImagery = 0;
static INT32 sDeleteCalls = 0;
static INT32 sLoadCalls = 0;

// Set by the LoadFakeTileSurface "fail" mode to make LoadTileSurface return NULL.
static bool sFailNextLoad = false;

static TILE_IMAGERY *LoadFakeTileSurface(const STR8 /*cFilename*/)
{
    ++sLoadCalls;
    if (sFailNextLoad)
    {
        sFailNextLoad = false;
        return nullptr;
    }
    TILE_IMAGERY *pImg = static_cast<TILE_IMAGERY *>(calloc(1, sizeof(TILE_IMAGERY)));
    pImg->vo = reinterpret_cast<HVOBJECT>(pImg);
    *reinterpret_cast<INT32 *>(pImg) = sTileImageryMagic;
    ++sAliveImagery;
    return pImg;
}

static void DeleteFakeTileSurface(PTILE_IMAGERY pTileSurf)
{
    ++sDeleteCalls;
    ASSERT_NE(pTileSurf, nullptr) << "eviction called DeleteTileSurface on a NULL slot";
    auto *pImg = const_cast<TILE_IMAGERY *>(pTileSurf);
    EXPECT_EQ(*reinterpret_cast<INT32 *>(pImg), sTileImageryMagic);
    --sAliveImagery;
    free(pImg);
}

// ---------------------------------------------------------------------------
// Stubs for the production externals (Tile Surface.h / FileMan.h / structure.h).
// The file enumeration serves a scripted list of leaf file names (sJsdFiles,
// e.g. "a.jsd") so tests can drive the structure-loading branch of
// InitTileCache. Mirrors real FindFirst/FindNext semantics: GetFileFirst
// primes the cursor and returns whether any matches exist; GetFileNext then
// yields EVERY entry including the first (production counts the files with a
// bare while(GetFileNext) loop).
// ---------------------------------------------------------------------------
static std::vector<std::string> sJsdFiles; // leaf names in enumeration order
static size_t sJsdCursor = 0;

BOOLEAN GetFileFirst(CHAR8 * /*pSpec*/, GETFILESTRUCT * pGFStruct)
{
    sJsdCursor = 0;
    pGFStruct->iFindHandle = 0;
    pGFStruct->zFileName[0] = 0;
    return !sJsdFiles.empty();
}

BOOLEAN GetFileNext(GETFILESTRUCT * pGFStruct)
{
    if (sJsdCursor >= sJsdFiles.size())
    {
        return FALSE;
    }
    strncpy_s(pGFStruct->zFileName, sizeof(pGFStruct->zFileName),
              sJsdFiles[sJsdCursor].c_str(), _TRUNCATE);
    ++sJsdCursor;
    return TRUE;
}

void GetFileClose(GETFILESTRUCT * /*pGFStruct*/)
{
}

TILE_IMAGERY *LoadTileSurface(STR8 /*cFilename*/)
{
    return LoadFakeTileSurface(nullptr);
}

void DeleteTileSurface(PTILE_IMAGERY pTileSurf)
{
    DeleteFakeTileSurface(pTileSurf);
}

// Fake structure refs: heap blocks recorded in sLoadedStructRefs so tests can
// verify wiring and free them after DeleteTileCache (production never touches
// the ref lifetimes here; the stub owns them).
static std::vector<std::string> sLoadedStructRefs;          // args as delivered
static std::vector<STRUCTURE_FILE_REF *> sLiveStructRefs;   // heap refs to free

STRUCTURE_FILE_REF *LoadStructureFile(STR szFileName)
{
    sLoadedStructRefs.emplace_back(szFileName); // STR is a fixed char array
    auto *pRef = static_cast<STRUCTURE_FILE_REF *>(calloc(1, sizeof(STRUCTURE_FILE_REF)));
    sLiveStructRefs.push_back(pRef);
    return pRef;
}

// Counts/records z-strip attach attempts so tests can assert that only tiles
// whose root name matches a cached structure trigger the call.
static int sZStripCalls = 0;
static std::vector<STRUCTURE_FILE_REF *> sZStripRefs;

BOOLEAN AddZStripInfoToVObject(HVOBJECT /*hVObject*/, STRUCTURE_FILE_REF * pStructureFileRef,
                               BOOLEAN /*fFromAnimation*/, INT16 /*sSTIStartIndex*/)
{
    ++sZStripCalls;
    sZStripRefs.push_back(pStructureFileRef);
    return TRUE;
}

// World-structure stubs with call tracking so the CheckForAndAdd/Delete
// paths in Tile Cache.cpp can be asserted. sAddStructureFail injects the
// failure that triggers the giDefaultStructIndex fallback in production.
static bool sAddStructureFail = false;
static int sAddStructureCalls = 0;
static std::vector<DB_STRUCTURE_REF *> sAddStructureRefs;
static std::vector<INT32> sAddGridNos;
static std::vector<INT8> sAddLevels;

BOOLEAN AddStructureToWorld(INT32 sGridNo, INT8 bLevel,
                            DB_STRUCTURE_REF * pDBStructureRef, PTR /*pLevelN*/)
{
    ++sAddStructureCalls;
    sAddGridNos.push_back(sGridNo);
    sAddLevels.push_back(bLevel);
    sAddStructureRefs.push_back(pDBStructureRef);
    return sAddStructureFail ? FALSE : TRUE;
}

static int sDeleteStructureCalls = 0;
static std::vector<STRUCTURE *> sDeletedStructures;

BOOLEAN DeleteStructureFromWorld(STRUCTURE * pStructure)
{
    ++sDeleteStructureCalls;
    sDeletedStructures.push_back(pStructure);
    return TRUE;
}

// ---------------------------------------------------------------------------
// Fixture: every test gets a freshly initialized cache; tear-down removes
// whatever is still loaded and frees the array (production DeleteTileCache
// frees gpTileCache but keeps gpTileCacheStructInfo; both are NULL here).
// ---------------------------------------------------------------------------
class TileCacheTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        sJsdFiles.clear(); // defensive: struct-suite tests may run first
        sAliveImagery = 0;
        sDeleteCalls = 0;
        sLoadCalls = 0;
        sFailNextLoad = false;
        EXPECT_TRUE(InitTileCache());
    }

    void TearDown() override
    {
        // DeleteTileCache walks guiMaxTileCacheSize entries, so it must run
        // with the same size the array was allocated with; restore the
        // production default only afterwards (tests may have shrunk it).
        DeleteTileCache();
        guiMaxTileCacheSize = 50;
        EXPECT_EQ(sAliveImagery, 0) << "imagery leaked past cache teardown";
    }
};

TEST_F(TileCacheTest, InitLeavesCacheEmpty)
{
    EXPECT_NE(gpTileCache, nullptr);
    EXPECT_EQ(guiCurTileCacheSize, 0u);
    EXPECT_EQ(guiMaxTileCacheSize, 50u);
    EXPECT_EQ(guiNumTileCacheStructs, 0u);
    EXPECT_EQ(gpTileCacheStructInfo, nullptr);
    EXPECT_EQ(giDefaultStructIndex, -1);
    for (UINT32 i = 0; i < guiMaxTileCacheSize; ++i)
    {
        EXPECT_EQ(gpTileCache[i].pImagery, nullptr);
        EXPECT_EQ(gpTileCache[i].sStructRefID, -1);
    }
}

TEST_F(TileCacheTest, InsertMissThenHitReusesSlotAndBumpsHits)
{
    INT32 first = GetCachedTile("tile001.sti");
    EXPECT_EQ(first, 0);
    EXPECT_EQ(gpTileCache[0].sHits, 1);
    EXPECT_EQ(gpTileCache[0].ubNumFrames, 1); // fake imagery has pAuxData == NULL
    EXPECT_STREQ(gpTileCache[0].zName, "tile001.sti");
    EXPECT_STREQ(gpTileCache[0].zRootName, "tile001");

    INT32 again = GetCachedTile("tile001.sti");
    EXPECT_EQ(again, 0);
    EXPECT_EQ(gpTileCache[0].sHits, 2);
    EXPECT_EQ(sLoadCalls, 1); // hit path must not reload
}

TEST_F(TileCacheTest, LookupIsCaseInsensitive)
{
    GetCachedTile("Tile001.STI");
    EXPECT_EQ(GetCachedTile("tile001.sti"), 0);
    EXPECT_EQ(sLoadCalls, 1);
}

TEST_F(TileCacheTest, EvictionPicksLeastUsedTile)
{
    guiMaxTileCacheSize = 2;
    EXPECT_EQ(GetCachedTile("a.sti"), 0);
    EXPECT_EQ(GetCachedTile("b.sti"), 1);

    // Warm "a" so "b" has strictly the fewest hits.
    GetCachedTile("a.sti");
    GetCachedTile("a.sti");
    EXPECT_EQ(gpTileCache[0].sHits, 3);
    EXPECT_EQ(gpTileCache[1].sHits, 1);

    // Cache is full: inserting "c" must evict "b" (least hits) into slot 1.
    EXPECT_EQ(GetCachedTile("c.sti"), 1);
    EXPECT_STREQ(gpTileCache[0].zName, "a.sti");
    EXPECT_STREQ(gpTileCache[1].zName, "c.sti");
    EXPECT_EQ(gpTileCache[1].sHits, 1);
    EXPECT_EQ(sDeleteCalls, 1);
    EXPECT_EQ(sAliveImagery, 2);
    EXPECT_EQ(guiCurTileCacheSize, 2u);
}

TEST_F(TileCacheTest, RemoveDecaysHitsBeforeFreeingSlot)
{
    EXPECT_EQ(GetCachedTile("x.sti"), 0);
    GetCachedTile("x.sti"); // sHits == 2

    // First removal only decrements; slot stays loaded.
    EXPECT_FALSE(RemoveCachedTile(0));
    EXPECT_NE(gpTileCache[0].pImagery, nullptr);
    EXPECT_EQ(gpTileCache[0].sHits, 1);

    // Second removal drops hits to 0 → surface freed, slot nulled, but
    // guiCurTileCacheSize is NOT decremented (hole left behind).
    EXPECT_TRUE(RemoveCachedTile(0));
    EXPECT_EQ(gpTileCache[0].pImagery, nullptr);
    EXPECT_EQ(sDeleteCalls, 1);
    EXPECT_EQ(sAliveImagery, 0);
    EXPECT_EQ(guiCurTileCacheSize, 1u);
}

TEST_F(TileCacheTest, RemoveUnknownIndexReturnsFalse)
{
    GetCachedTile("x.sti");
    EXPECT_FALSE(RemoveCachedTile(-1));
    EXPECT_FALSE(RemoveCachedTile(5));
    EXPECT_EQ(sDeleteCalls, 0);
    EXPECT_NE(gpTileCache[0].pImagery, nullptr);
}

// Regression: RemoveCachedTile leaves a NULL-imagery hole without shrinking
// guiCurTileCacheSize. Before the fix, a later insert with a full cache
// picked the hole during eviction and called DeleteTileSurface(NULL).
// Correct behavior: reuse the hole, leave loaded tiles alone.
TEST_F(TileCacheTest, InsertAfterHoleDoesNotEvictLoadedTiles)
{
    guiMaxTileCacheSize = 3;
    EXPECT_EQ(GetCachedTile("a.sti"), 0);
    EXPECT_EQ(GetCachedTile("b.sti"), 1);
    EXPECT_EQ(GetCachedTile("c.sti"), 2);
    ASSERT_TRUE(RemoveCachedTile(1)); // slot 1 becomes a hole; hits 1→0

    // Cache reports size 3, but slot 1 is NULL. Inserting another tile must
    // reuse the hole rather than evict a loaded tile or deref NULL.
    EXPECT_EQ(GetCachedTile("d.sti"), 1);
    EXPECT_EQ(sDeleteCalls, 1); // only from RemoveCachedTile above
    EXPECT_STREQ(gpTileCache[0].zName, "a.sti");
    EXPECT_STREQ(gpTileCache[2].zName, "c.sti");
    EXPECT_NE(gpTileCache[0].pImagery, nullptr);
    EXPECT_NE(gpTileCache[2].pImagery, nullptr);
    EXPECT_EQ(sAliveImagery, 3); // a, c, d alive
    EXPECT_EQ(guiCurTileCacheSize, 3u);
}

TEST_F(TileCacheTest, ResetEmptiesEverySlot)
{
    GetCachedTile("a.sti");
    GetCachedTile("b.sti");
    GetCachedTile("c.sti");
    ASSERT_EQ(sAliveImagery, 3);

    ResetTileCache();
    EXPECT_EQ(sDeleteCalls, 3);
    EXPECT_EQ(sAliveImagery, 0);
    EXPECT_EQ(guiCurTileCacheSize, 0u);
    for (UINT32 i = 0; i < guiMaxTileCacheSize; ++i)
    {
        EXPECT_EQ(gpTileCache[i].pImagery, nullptr);
        EXPECT_EQ(gpTileCache[i].sStructRefID, -1);
        EXPECT_EQ(gpTileCache[i].sHits, 0);
    }

    // Reload works after a reset.
    EXPECT_EQ(GetCachedTile("a.sti"), 0);
}

TEST_F(TileCacheTest, ResetBeforeInitIsSafe)
{
    auto *pSave = gpTileCache;
    gpTileCache = nullptr;
    EXPECT_NO_FATAL_FAILURE(ResetTileCache());
    gpTileCache = pSave;
}

TEST_F(TileCacheTest, FailedLoadReturnsMinusOneAndLeavesNoSlot)
{
    sFailNextLoad = true;
    EXPECT_EQ(GetCachedTile("missing.sti"), -1);
    EXPECT_EQ(guiCurTileCacheSize, 0u);
    EXPECT_EQ(gpTileCache[0].pImagery, nullptr);
}

TEST_F(TileCacheTest, DeleteTileCacheFreesLoadedImagery)
{
    EXPECT_EQ(GetCachedTile("a.sti"), 0);
    EXPECT_EQ(GetCachedTile("b.sti"), 1);
    ASSERT_EQ(sAliveImagery, 2);

    DeleteTileCache();
    EXPECT_EQ(sDeleteCalls, 2);
    EXPECT_EQ(sAliveImagery, 0);
    EXPECT_EQ(guiCurTileCacheSize, 0u);

    // Production leaves gpTileCache dangling after free; NULL it so the
    // fixture teardown doesn't double-free.
    gpTileCache = nullptr;
}

TEST_F(TileCacheTest, VideoObjectAccessor)
{
    EXPECT_EQ(GetCachedTileVideoObject(-1), nullptr);
    GetCachedTile("a.sti");
    // Fake surface's vo points at the imagery block itself.
    EXPECT_EQ(GetCachedTileVideoObject(0), gpTileCache[0].pImagery->vo);
    EXPECT_EQ(GetCachedTileVideoObject(1), nullptr);
}

TEST_F(TileCacheTest, StructureRefAccessorsWithNoJsdFiles)
{
    EXPECT_EQ(FindCacheStructDataIndex("anything"), -1);
    EXPECT_EQ(GetCachedTileStructureRef(-1), nullptr);
    EXPECT_EQ(GetCachedTileStructureRef(0), nullptr);
    EXPECT_EQ(GetCachedTileStructureRefFromFilename("anything"), nullptr);
    EXPECT_EQ(gpTileCache[0].sStructRefID, -1);
}

TEST_F(TileCacheTest, GetRootNameStripsPathAndExtension)
{
    char dest[30];

    GetRootName(dest, "tile001.sti");
    EXPECT_STREQ(dest, "tile001");

    GetRootName(dest, "C:\\Tiles\\tile002.STI");
    EXPECT_STREQ(dest, "tile002");

    // No extension, no path.
    GetRootName(dest, "simple");
    EXPECT_STREQ(dest, "simple");

    // Dots inside the directory survive (path removed first), but extension
    // stripping cuts at the FIRST dot in the remaining name — a quirk worth
    // pinning: "c.d.sti" yields "c".
    GetRootName(dest, "a.b\\c.d.sti");
    EXPECT_STREQ(dest, "c");
}

// ---------------------------------------------------------------------------
// Structure-aware fixture: scripts a TILECACHE\*.jsd enumeration and lets the
// production InitTileCache structure-reading branch run against fakes.
// Tear-down has to undo what production leaves dangling/globals-stale:
// DeleteTileCache frees gpTileCacheStructInfo without NULLing it, InitTileCache
// never resets giDefaultStructIndex, and the fake structure refs are ours to
// own.
// ---------------------------------------------------------------------------
class TileCacheStructTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        sAliveImagery = 0;
        sDeleteCalls = 0;
        sLoadCalls = 0;
        sFailNextLoad = false;
        sLoadedStructRefs.clear();
        sLiveStructRefs.clear();
        sZStripCalls = 0;
        sZStripRefs.clear();
        sAddStructureFail = false;
        sAddStructureCalls = 0;
        sAddStructureRefs.clear();
        sAddGridNos.clear();
        sAddLevels.clear();
        sDeleteStructureCalls = 0;
        sDeletedStructures.clear();
        giDefaultStructIndex = -1; // production only ever sets it, never clears
    }

    void TearDown() override
    {
        DeleteTileCache(); // must match the size the array was allocated with
        guiMaxTileCacheSize = 50;
        for (auto *pRef : sLiveStructRefs)
        {
            MemFree(pRef);
        }
        // Undo production's dangling/stale globals so later fixtures start clean.
        gpTileCache = nullptr;
        gpTileCacheStructInfo = nullptr;
        guiNumTileCacheStructs = 0;
        giDefaultStructIndex = -1;
        sJsdFiles.clear();
        EXPECT_EQ(sAliveImagery, 0) << "imagery leaked past cache teardown";
    }

};

TEST_F(TileCacheStructTest, InitLoadsEveryListedJsd)
{
    sJsdFiles = {"a.jsd", "b.jsd"};
    InitTileCache();

    EXPECT_EQ(guiNumTileCacheStructs, 2u);
    ASSERT_NE(gpTileCacheStructInfo, nullptr);
    EXPECT_STREQ(gpTileCacheStructInfo[0].Filename, "TILECACHE\\a.jsd");
    EXPECT_STREQ(gpTileCacheStructInfo[0].zRootName, "a");
    EXPECT_STREQ(gpTileCacheStructInfo[1].Filename, "TILECACHE\\b.jsd");
    EXPECT_STREQ(gpTileCacheStructInfo[1].zRootName, "b");

    // LoadStructureFile got the full relative paths, in enumeration order.
    ASSERT_EQ(sLoadedStructRefs.size(), 2u);
    EXPECT_STREQ(sLoadedStructRefs[0].c_str(), "TILECACHE\\a.jsd");
    EXPECT_STREQ(sLoadedStructRefs[1].c_str(), "TILECACHE\\b.jsd");
    EXPECT_EQ(gpTileCacheStructInfo[0].pStructureFileRef, sLiveStructRefs[0]);
}

TEST_F(TileCacheStructTest, DefaultStructIndexSelectsLDead1)
{
    // "l_dead1" is hard-coded as the fallback structure (see InitTileCache);
    // put it last to prove selection is by root name, not position.
    sJsdFiles = {"a.jsd", "l_dead1.jsd", "b.jsd"};
    InitTileCache();
    EXPECT_EQ(giDefaultStructIndex, 1);

    // Without l_dead1 nothing claims the default.
    DeleteTileCache();
    gpTileCache = nullptr;
    gpTileCacheStructInfo = nullptr;
    guiNumTileCacheStructs = 0;
    giDefaultStructIndex = -1;
    sLoadedStructRefs.clear();
    for (auto *pRef : sLiveStructRefs) MemFree(pRef);
    sLiveStructRefs.clear();

    sJsdFiles = {"a.jsd"};
    InitTileCache();
    EXPECT_EQ(giDefaultStructIndex, -1);
}

TEST_F(TileCacheStructTest, FindCacheStructDataIndexMatchesCaseInsensitively)
{
    sJsdFiles = {"alpha.jsd", "beta.jsd"};
    InitTileCache();
    EXPECT_EQ(FindCacheStructDataIndex("alpha"), 0);
    EXPECT_EQ(FindCacheStructDataIndex("BETA"), 1);
    EXPECT_EQ(FindCacheStructDataIndex("gamma"), -1);
    EXPECT_EQ(FindCacheStructDataIndex("beta.sti"), -1); // full names don't match
}

TEST_F(TileCacheStructTest, CachedTileWiresUpStructRefAndZStripInfo)
{
    sJsdFiles = {"terrain.jsd", "other.jsd"};
    InitTileCache();

    // Root name of "terrain.sti" matches the "terrain" structure.
    EXPECT_EQ(GetCachedTile("terrain.sti"), 0);
    EXPECT_EQ(gpTileCache[0].sStructRefID, 0);
    EXPECT_EQ(sZStripCalls, 1);
    EXPECT_EQ(sZStripRefs[0], sLiveStructRefs[0]);

    // Non-matching root gets no z-strip info and no struct ref.
    EXPECT_EQ(GetCachedTile("rocky.sti"), 1);
    EXPECT_EQ(gpTileCache[1].sStructRefID, -1);
    EXPECT_EQ(sZStripCalls, 1);

    // Accessors resolve through the ref table.
    EXPECT_EQ(GetCachedTileStructureRef(0), sLiveStructRefs[0]);
    EXPECT_EQ(GetCachedTileStructureRef(1), nullptr);
    EXPECT_EQ(GetCachedTileStructureRefFromFilename("OTHER"), sLiveStructRefs[1]);
    EXPECT_EQ(GetCachedTileStructureRefFromFilename("missing"), nullptr);
}

TEST_F(TileCacheStructTest, EvictedTileLosesStructWiring)
{
    guiMaxTileCacheSize = 1;
    sJsdFiles = {"terrain.jsd"};
    InitTileCache();

    EXPECT_EQ(GetCachedTile("terrain.sti"), 0);
    EXPECT_EQ(gpTileCache[0].sStructRefID, 0);
    EXPECT_EQ(GetCachedTile("other.sti"), 0); // evicts terrain
    EXPECT_EQ(gpTileCache[0].sStructRefID, -1);
    EXPECT_EQ(GetCachedTileStructureRef(0), nullptr);
    EXPECT_EQ(sDeleteCalls, 1);
}

TEST_F(TileCacheStructTest, CheckForAndAddWorldUsesMatchingStructure)
{
    sJsdFiles = {"terrain.jsd", "other.jsd"};
    InitTileCache();

    // Give both fake refs structure tables so sub-index addressing is real.
    for (auto *pRef : sLiveStructRefs)
    {
        pRef->pDBStructureRef = static_cast<DB_STRUCTURE_REF *>(calloc(2, sizeof(DB_STRUCTURE_REF)));
        pRef->usNumberOfStructures = 2;
    }
    EXPECT_EQ(GetCachedTile("terrain.sti"), 0);

    LEVELNODE node = {};
    CheckForAndAddTileCacheStructInfo(&node, 42, 1, 0, 1);

    EXPECT_EQ(sAddStructureCalls, 1);
    EXPECT_EQ(sAddGridNos[0], 42);
    EXPECT_EQ(sAddLevels[0], 1);
    // The add must address pDBStructureRef[usSubIndex] of the cached structure.
    EXPECT_EQ(sAddStructureRefs[0], &gpTileCacheStructInfo[0].pStructureFileRef->pDBStructureRef[1]);

    // Cleanup: tables belong to the fake refs (freed with them in TearDown
    // only if we attach them there) — detach so nothing double-frees.
    for (auto *pRef : sLiveStructRefs)
    {
        MemFree(pRef->pDBStructureRef);
        pRef->pDBStructureRef = nullptr;
    }
}

TEST_F(TileCacheStructTest, CheckForAndAddFallsBackToDefaultStructure)
{
    sJsdFiles = {"primary.jsd", "l_dead1.jsd"};
    InitTileCache();
    for (auto *pRef : sLiveStructRefs)
    {
        pRef->pDBStructureRef = static_cast<DB_STRUCTURE_REF *>(calloc(1, sizeof(DB_STRUCTURE_REF)));
    }
    ASSERT_EQ(giDefaultStructIndex, 1);
    EXPECT_EQ(GetCachedTile("primary.sti"), 0);

    // Primary add fails → production retries with the l_dead1 default table.
    sAddStructureFail = true;
    LEVELNODE node = {};
    CheckForAndAddTileCacheStructInfo(&node, 7, 0, 0, 0);

    EXPECT_EQ(sAddStructureCalls, 2);
    EXPECT_EQ(sAddStructureRefs[0], &gpTileCacheStructInfo[0].pStructureFileRef->pDBStructureRef[0]);
    EXPECT_EQ(sAddStructureRefs[1], &gpTileCacheStructInfo[1].pStructureFileRef->pDBStructureRef[0]);

    for (auto *pRef : sLiveStructRefs)
    {
        MemFree(pRef->pDBStructureRef);
        pRef->pDBStructureRef = nullptr;
    }
}

TEST_F(TileCacheStructTest, CheckForAndAddSkipsSlotsWithoutStructure)
{
    sJsdFiles = {"terrain.jsd"};
    InitTileCache();
    EXPECT_EQ(GetCachedTile("nomatch.sti"), 0); // root name matches no jsd

    LEVELNODE node = {};
    CheckForAndAddTileCacheStructInfo(&node, 1, 0, 0, 0);
    EXPECT_EQ(sAddStructureCalls, 0);
}

TEST_F(TileCacheStructTest, CheckForAndDeleteWorldOffsetsStartIndex)
{
    sJsdFiles = {"terrain.jsd"};
    InitTileCache();
    EXPECT_EQ(GetCachedTile("terrain.sti"), 0);

    // Indices below the tile-cache base refer to non-cached tiles: nothing
    // may be deleted and the ref lookup must not run.
    LEVELNODE node = {};
    STRUCTURE marker = {};
    node.pStructureData = &marker;
    CheckForAndDeleteTileCacheStructInfo(&node, TILE_CACHE_START_INDEX - 1);
    EXPECT_EQ(sDeleteStructureCalls, 0);

    // Base-aligned index hits cache slot 0, which carries a structure ref.
    int before = sDeleteStructureCalls;
    CheckForAndDeleteTileCacheStructInfo(&node, TILE_CACHE_START_INDEX);
    EXPECT_EQ(sDeleteStructureCalls, before + 1);
    EXPECT_EQ(sDeletedStructures.back(), &marker);

    // Cached slot without a structure ref deletes nothing.
    EXPECT_EQ(GetCachedTile("nomatch.sti"), 1);
    CheckForAndDeleteTileCacheStructInfo(&node, TILE_CACHE_START_INDEX + 1);
    EXPECT_EQ(sDeleteStructureCalls, before + 1);
}