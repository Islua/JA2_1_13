// Headless tests for sgp/ScreenPresets.h - the pure resolution-preset math
// extracted from sgp.cpp for the 4K plan (P0). Covers: preset table total
// coverage + name/size consistency (the drift that left 8 presets unsized),
// the Options-screen cycle, letterbox canvas class/offset math, the
// windowed-maximize shrink rule, and custom-resolution fallback classing.
#include <gtest/gtest.h>
#include <cwchar>
#include <set>

#include "ScreenPresets.h"

namespace
{
	constexpr int PRESET_CUSTOM = 26;
	constexpr int PRESET_MAX = 30;	// current highest preset id (append-only enum)

	// Parse a "WxH" display name. Returns false when the format doesn't match.
	bool ParseWxH(const wchar_t* szName, int& oW, int& oH)
	{
		if (szName == nullptr)
		{
			return false;
		}
		return std::wcswcs(szName, L"x") != nullptr &&
			swscanf(szName, L"%dx%d", &oW, &oH) == 2;
	}
}

// The table must cover every current preset id; only Custom lacks a fixed size.
TEST(ResolutionPresets, TableIsTotalOverAllPresetIds)
{
	for (int id = 0; id <= PRESET_MAX; ++id)
	{
		int w = 0, h = 0;
		const bool found = sgp::GetPresetResolution(id, w, h);
		if (id == PRESET_CUSTOM)
		{
		 EXPECT_FALSE(found);
		}
		else
		{
			EXPECT_TRUE(found) << "preset " << id << " missing from table";
			EXPECT_GT(w, 0);
			EXPECT_GT(h, 0);
		}
	}
}

// Regression: presets 7,8,10,13,14,16,18,19 used to fall through GetScreen-
// ResolutionSize's switch to FALSE (no ddraw.ini window-size sync). The
// shared table must now report the real size for all of them.
TEST(ResolutionPresets, PreviouslyMissingPresetsNowSized)
{
	const struct { int id; int w; int h; } cCases[] =
	{
		{  7, 1360,  768 }, {  8, 1366,  768 }, { 10, 1440,  900 },
		{ 13, 1440,  960 }, { 14, 1770, 1000 }, { 16, 1360, 1024 },
		{ 18, 1440, 1050 }, { 19, 1680, 1050 },
	};

	for (const auto& c : cCases)
	{
		int w = 0, h = 0;
		ASSERT_TRUE(sgp::GetPresetResolution(c.id, w, h)) << "preset " << c.id;
		EXPECT_EQ(w, c.w);
		EXPECT_EQ(h, c.h);
	}
}

// Drift fix: preset 1 always rendered 960x540 at runtime, but the size/name
// tables claimed 720x400. Pinned to the runtime truth.
TEST(ResolutionPresets, PresetOneIs960x540NotLegacy720x400)
{
	int w = 0, h = 0;
	ASSERT_TRUE(sgp::GetPresetResolution(1, w, h));
	EXPECT_EQ(w, 960);
	EXPECT_EQ(h, 540);
	EXPECT_STREQ(sgp::GetPresetDisplayName(1), L"960x540");
}

// Every fixed-size preset's display name must agree with its table size -
// this is what catches name/size table drift in future append-only edits.
TEST(ResolutionPresets, DisplayNameMatchesTableSize)
{
	for (int id = 0; id <= PRESET_MAX; ++id)
	{
		const wchar_t* szName = sgp::GetPresetDisplayName(id);
		ASSERT_NE(szName, nullptr) << "preset " << id << " has no display name";

		int nameW = 0, nameH = 0;
		if (!ParseWxH(szName, nameW, nameH))
		{
			continue;	// "Custom"
		}

		int tabW = 0, tabH = 0;
		ASSERT_TRUE(sgp::GetPresetResolution(id, tabW, tabH)) << "preset " << id;
		EXPECT_EQ(nameW, tabW) << "preset " << id << " name/size width drift";
		EXPECT_EQ(nameH, tabH) << "preset " << id << " name/size height drift";
	}
}

// Key 4K/ultrawide presets (the whole point of the append-only extension).
TEST(ResolutionPresets, HighResolutionPresets)
{
	const struct { int id; int w; int h; const wchar_t* name; } cCases[] =
	{
		{ 25, 3840, 2160, L"3840x2160" },	// UHD
		{ 27, 3440, 1440, L"3440x1440" },	// ultrawide
		{ 28, 3840, 2400, L"3840x2400" },
		{ 29, 4096, 2160, L"4096x2160" },	// DCI 4K
		{ 30, 5120, 2880, L"5120x2880" },	// 5K
	};

	for (const auto& c : cCases)
	{
		int w = 0, h = 0;
		ASSERT_TRUE(sgp::GetPresetResolution(c.id, w, h));
		EXPECT_EQ(w, c.w);
		EXPECT_EQ(h, c.h);
		EXPECT_STREQ(sgp::GetPresetDisplayName(c.id), c.name);
	}
}

TEST(ResolutionPresets, UnsetResolvesToEngineDefault)
{
	int w = 0, h = 0;
	ASSERT_TRUE(sgp::GetPresetResolution(sgp::PRESET_UNSET, w, h));
	EXPECT_EQ(w, 800);
	EXPECT_EQ(h, 600);
	EXPECT_STREQ(sgp::GetPresetDisplayName(sgp::PRESET_UNSET), L"Default");
}

TEST(ResolutionPresets, CustomHasNameButNoFixedSize)
{
	EXPECT_STREQ(sgp::GetPresetDisplayName(PRESET_CUSTOM), L"Custom");
	int w = 0, h = 0;
	EXPECT_FALSE(sgp::GetPresetResolution(PRESET_CUSTOM, w, h));
}

TEST(ResolutionPresets, UnknownIdsReportFailure)
{
	for (int id : { -2, 31, 99, 1000 })
	{
		int w = 0, h = 0;
		EXPECT_FALSE(sgp::GetPresetResolution(id, w, h)) << "id " << id;
		EXPECT_EQ(sgp::GetPresetDisplayName(id), nullptr) << "id " << id;
	}
}

// Options-screen cycle order: 800x600 -> 1024x768 -> 1280x720 -> 1600x900 ->
// 1920x1080 -> 2560x1440 -> 3440x1440 -> 3840x2160 -> wrap.
TEST(ResolutionPresets, CycleFollowsPinnedOrderAndWraps)
{
	const int cExpected[][2] =
	{
		{ 2, 5 }, { 5, 4 }, { 4, 11 }, { 11, 20 },
		{ 20, 23 }, { 23, 27 }, { 27, 25 }, { 25, 2 },
	};

	for (const auto& c : cExpected)
	{
		EXPECT_EQ(sgp::GetNextPresetInCycle(c[0]), c[1]);
	}
}

TEST(ResolutionPresets, CycleMembersAreAllKnownFixedPresets)
{
	std::set<int> cMembers = { 2, 5, 4, 11, 20, 23, 27, 25 };
	for (int member : cMembers)
	{
		int w = 0, h = 0;
		EXPECT_TRUE(sgp::GetPresetResolution(member, w, h));
		EXPECT_NE(sgp::GetNextPresetInCycle(member), member)
			<< "member " << member << " must advance";
	}
}

// Non-cycle values (unset, Custom, unsized presets, garbage) restart the cycle.
TEST(ResolutionPresets, CycleFallbackRestartsAtFirst)
{
	for (int id : { -1, PRESET_CUSTOM, 7, 100 })
	{
		EXPECT_EQ(sgp::GetNextPresetInCycle(id), 2) << "id " << id;
	}
}

// Letterbox design class follows the enum-ordering rule: 0..1 -> 640,
// 2..4 -> 800, 5+ -> 1024 class.
TEST(ResolutionPresets, CanvasClassFollowsEnumOrderingRule)
{
	const struct { int id; int cls; } cCases[] =
	{
		{ 0, 0 }, { 1, 0 }, { 2, 1 }, { 3, 1 }, { 4, 1 },
		{ 5, 2 }, { 7, 2 }, { 20, 2 }, { 25, 2 }, { 27, 2 }, { 30, 2 },
	};

	for (const auto& c : cCases)
	{
		EXPECT_EQ(sgp::GetCanvasClass(c.id), c.cls) << "preset " << c.id;
	}
}

// 4K window: the 1024x768 design canvas is centered, leaving symmetric
// letterbox borders; xResSize/yResSize derive back to the canvas size.
TEST(ResolutionPresets, Letterbox4KWindowCentersCanvas)
{
	int xOff = 0, yOff = 0;
	sgp::GetLetterboxOffsets(25, 3840, 2160, xOff, yOff);
	EXPECT_EQ(xOff, (3840 - 1024) / 2);
	EXPECT_EQ(yOff, (2160 - 768) / 2);
	EXPECT_EQ(3840 - 2 * xOff, 1024);
	EXPECT_EQ(2160 - 2 * yOff, 768);
}

TEST(ResolutionPresets, LetterboxOffsetsPerClass)
{
	int xOff = 0, yOff = 0;

	sgp::GetLetterboxOffsets(0, 640, 480, xOff, yOff);	// exact 640-class fit
	EXPECT_EQ(xOff, 0);
	EXPECT_EQ(yOff, 0);

	sgp::GetLetterboxOffsets(2, 800, 600, xOff, yOff);	// exact 800-class fit
	EXPECT_EQ(xOff, 0);
	EXPECT_EQ(yOff, 0);

	sgp::GetLetterboxOffsets(2, 1280, 1024, xOff, yOff);	// 800-class letterboxed
	EXPECT_EQ(xOff, (1280 - 800) / 2);
	EXPECT_EQ(yOff, (1024 - 600) / 2);
}

// Legacy quirk: when the window is SMALLER than the design canvas the offset
// goes negative (UI overflows the letterbox instead of being clipped). Pinned
// so a future clamp change is a deliberate, tested decision.
TEST(ResolutionPresets, LetterboxGoesNegativeOnUndersizedWindow)
{
	int xOff = 0, yOff = 0;
	sgp::GetLetterboxOffsets(5, 640, 480, xOff, yOff);
	EXPECT_EQ(xOff, (640 - 1024) / 2);	// -192
	EXPECT_EQ(yOff, (480 - 768) / 2);	// -144
	EXPECT_LT(xOff, 0);
	EXPECT_LT(yOff, 0);
}

// Odd window sizes truncate toward zero via integer division; xResSize can
// then exceed the canvas by 1 px. Pinned (ApplyScreenResolution derives
// xResSize = SCREEN_WIDTH - 2*offset, not the canvas constant).
TEST(ResolutionPresets, LetterboxRoundsDownOnOddWindowWidth)
{
	int xOff = 0, yOff = 0;
	sgp::GetLetterboxOffsets(25, 1025, 769, xOff, yOff);
	EXPECT_EQ(xOff, 0);
	EXPECT_EQ(1025 - 2 * xOff, 1025);	// canvas +1

	sgp::GetLetterboxOffsets(25, 1026, 770, xOff, yOff);
	EXPECT_EQ(xOff, 1);
	EXPECT_EQ(1026 - 2 * xOff, 1024);
}

TEST(ResolutionPresets, WindowedShrinkAt4K)
{
	int w = 3840, h = 2160;
	sgp::ApplyWindowedMaximizeShrink(w, h);
	EXPECT_EQ(w, 3824);
	EXPECT_EQ(h, 2090);
}

// Shrink only applies when the shrunk value still clears the 1024x768 floor;
// the boundaries below pin both edges of each rule.
TEST(ResolutionPresets, WindowedShrinkRespectsMinimums)
{
	int w = 0, h = 0;

	w = 1024; h = 768;
	sgp::ApplyWindowedMaximizeShrink(w, h);
	EXPECT_EQ(w, 1024);	// 1008 < 1024: no shrink
	EXPECT_EQ(h, 768);	// 698 < 768: no shrink

	w = 1039; h = 837;
	sgp::ApplyWindowedMaximizeShrink(w, h);
	EXPECT_EQ(w, 1039);	// 1023 < 1024: no shrink
	EXPECT_EQ(h, 837);	// 767 < 768: no shrink

	w = 1040; h = 838;
	sgp::ApplyWindowedMaximizeShrink(w, h);
	EXPECT_EQ(w, 1024);	// exactly at the floor after shrink
	EXPECT_EQ(h, 768);

	// Small presets never shrink at all.
	w = 800; h = 600;
	sgp::ApplyWindowedMaximizeShrink(w, h);
	EXPECT_EQ(w, 800);
	EXPECT_EQ(h, 600);
}

// Fallback for _CustomRes: sizes clamp to the 640x480 floor and the effective
// preset picks the letterbox class (0 = 640x480, 2 = 800x600, 5 = 1024x768).
TEST(ResolutionPresets, CustomResolutionClampsAndClassifies)
{
	struct { int rawW; int rawH; int cls; int w; int h; } cCases[] =
	{
		{ 3840, 2160, 5, 3840, 2160 },	// >= 1024x768 -> 1024 class
		{ 1024,  768, 5, 1024,  768 },	// exactly at the 1024-class edges
		{ 1023,  768, 2, 1023,  768 },	// one px short
		{ 1280,  700, 2, 1280,  700 },	// height rules
		{  900,  700, 2,  900,  700 },	// width rules (>= 800x600)
		{  800,  600, 2,  800,  600 },	// exactly at the 800-class edges
		{  799,  600, 0,  799,  600 },	// one px short of 800 width
		{  500,  400, 0,  640,  480 },	// below floor: clamped
		{   -1,   -1, 0,  640,  480 },	// garbage ini values: clamped
	};

	for (const auto& c : cCases)
	{
		int w = 0, h = 0;
		const int cls = sgp::ClassifyCustomResolution(c.rawW, c.rawH, w, h);
		EXPECT_EQ(cls, c.cls) << "raw " << c.rawW << "x" << c.rawH;
		EXPECT_EQ(w, c.w);
		EXPECT_EQ(h, c.h);
	}
}

// The classified custom preset must feed the letterbox math without falling
// into the unknown-id default (regression guard for the ApplyScreenResolution
// rewrite: classified id drives GetLetterboxOffsets).
TEST(ResolutionPresets, ClassifiedCustomFedToLetterbox)
{
	int w = 0, h = 0;
	// 1366x768 clears both 1024-class edges -> effective _1024x768 preset.
	const int cls = sgp::ClassifyCustomResolution(1366, 768, w, h);
	EXPECT_EQ(cls, 5);	// _1024x768 class

	int xOff = 0, yOff = 0;
	sgp::GetLetterboxOffsets(cls, 1366, 768, xOff, yOff);
	EXPECT_EQ(xOff, (1366 - 1024) / 2);
	EXPECT_EQ(yOff, 0);	// exact 768 height: no vertical letterbox

	// A custom size short of 1024 width lands in the 800 class instead.
	const int cls2 = sgp::ClassifyCustomResolution(1000, 768, w, h);
	EXPECT_EQ(cls2, 2);	// _800x600 class
	sgp::GetLetterboxOffsets(cls2, 1000, 768, xOff, yOff);
	EXPECT_EQ(xOff, (1000 - 800) / 2);
	EXPECT_EQ(yOff, (768 - 600) / 2);
}

// Stopper S1 pin (4K plan decision 4, threshold decided 2026-12-28): windows
// of width >= 3840 OR height >= 2160 must not attempt exclusive fullscreen in
// the in-tree DDraw path. The 2560 class stays exclusive.
TEST(ResolutionPresets, WindowedPinCovers4KClassOnly)
{
	// Every table preset that hits the pin is exactly 25/28/29/30; all other
	// fixed presets must stay below both thresholds (drift guard).
	for (int id = 0; id <= PRESET_MAX; ++id)
	{
		if (id == PRESET_CUSTOM)
		{
			continue;
		}

		int w = 0, h = 0;
		ASSERT_TRUE(sgp::GetPresetResolution(id, w, h));

		const bool pinned = sgp::RequiresWindowedPresentation(w, h);
		const bool expectedPinned = (id == 25 || id == 28 || id == 29 || id == 30);
		EXPECT_EQ(pinned, expectedPinned) << "preset " << id << " (" << w << "x" << h << ")";
	}
}

TEST(ResolutionPresets, WindowedPinThresholdIsInclusive)
{
	// Exact-threshold edges: either axis alone is enough.
	EXPECT_TRUE(sgp::RequiresWindowedPresentation(3840, 2160));	// both axes
	EXPECT_TRUE(sgp::RequiresWindowedPresentation(3840, 1024));	// width axis only
	EXPECT_TRUE(sgp::RequiresWindowedPresentation(1920, 2160));	// height axis only
	// One pixel below on both axes stays exclusive.
	EXPECT_FALSE(sgp::RequiresWindowedPresentation(3839, 2159));
	EXPECT_FALSE(sgp::RequiresWindowedPresentation(2560, 1600));	// 2560 class
}

// ---------------------------------------------------------------------------
// Wave 2 canvas contract (P1, decision 5: 1920x1080 wide design class).
// ---------------------------------------------------------------------------

// Design-class mapping: 16:9+ windows of the 1024 class go wide; 4:3 and
// sub-1600-wide windows stay classic.
TEST(ResolutionPresets, DesignClassGoesWideFor16x9And4K)
{
	// 4K class always wide (S1-pin thresholds).
	EXPECT_EQ(sgp::GetDesignClass(25, 3840, 2160), 3);
	EXPECT_EQ(sgp::GetDesignClass(29, 4096, 2160), 3);
	EXPECT_EQ(sgp::GetDesignClass(30, 5120, 2880), 3);
	EXPECT_EQ(sgp::GetDesignClass(28, 3840, 2400), 3);	// 16:10 but 4K-class size

	// 16:9 windows >= 1600 wide.
	EXPECT_EQ(sgp::GetDesignClass(20, 1920, 1080), 3);
	EXPECT_EQ(sgp::GetDesignClass(23, 2560, 1440), 3);
	EXPECT_EQ(sgp::GetDesignClass(27, 3440, 1440), 3);	// ultrawide

	// 4:3 and near-4:3 stay on the classic 1024 canvas.
	EXPECT_EQ(sgp::GetDesignClass(5, 1024, 768), 2);
	EXPECT_EQ(sgp::GetDesignClass(21, 1600, 1200), 2);
	EXPECT_EQ(sgp::GetDesignClass(22, 1920, 1200), 2);
	EXPECT_EQ(sgp::GetDesignClass(24, 2560, 1600), 2);

	// Sub-1600 windows never go wide (720p/768-class keep their art branch).
	EXPECT_EQ(sgp::GetDesignClass(4, 1280, 720), 1);	// 800 class by enum rule
	EXPECT_EQ(sgp::GetDesignClass(8, 1366, 768), 2);	// 16:9-ish but too narrow
}

TEST(ResolutionPresets, UiLogicalSizePerDesignClass)
{
	EXPECT_EQ(sgp::UiLogicalWidth(0, 640, 480), 640);
	EXPECT_EQ(sgp::UiLogicalHeight(0, 640, 480), 480);
	EXPECT_EQ(sgp::UiLogicalWidth(2, 800, 600), 800);
	EXPECT_EQ(sgp::UiLogicalHeight(2, 800, 600), 600);
	EXPECT_EQ(sgp::UiLogicalWidth(5, 1024, 768), 1024);
	EXPECT_EQ(sgp::UiLogicalHeight(5, 1024, 768), 768);
	// Wide class: the decision-5 canvas.
	EXPECT_EQ(sgp::UiLogicalWidth(25, 3840, 2160), 1920);
	EXPECT_EQ(sgp::UiLogicalHeight(25, 3840, 2160), 1080);
}

// 4K window: canvas fills the window at integer scale 2, offsets zero,
// logical <-> physical round-trips exactly.
TEST(ResolutionPresets, CanvasRoundTripAt4K)
{
	const int iId = 25, w = 3840, h = 2160;
	EXPECT_EQ(sgp::UiPresentationScale(iId, w, h), 2);

	for (int lx = 0; lx <= 1920; lx += 97)
	{
		const int px = sgp::UiLogicalToPhysicalX(iId, w, h, lx);
		EXPECT_EQ(sgp::UiPhysicalToLogicalX(iId, w, h, px), lx);
	}
	for (int ly = 0; ly <= 1080; ly += 53)
	{
		const int py = sgp::UiLogicalToPhysicalY(iId, w, h, ly);
		EXPECT_EQ(sgp::UiPhysicalToLogicalY(iId, w, h, py), ly);
	}
}

// Classic 1024x768 window: scale 1, zero offsets, identity transform.
TEST(ResolutionPresets, CanvasIdentityAtClassicResolution)
{
	const int iId = 5, w = 1024, h = 768;
	EXPECT_EQ(sgp::UiPresentationScale(iId, w, h), 1);
	EXPECT_EQ(sgp::UiLogicalToPhysicalX(iId, w, h, 300), 300);
	EXPECT_EQ(sgp::UiPhysicalToLogicalX(iId, w, h, 300), 300);
	EXPECT_EQ(sgp::UiLogicalToPhysicalY(iId, w, h, 400), 400);
	EXPECT_EQ(sgp::UiPhysicalToLogicalY(iId, w, h, 400), 400);
}

// 800-class window: centered canvas with symmetric offsets; inverse maps the
// offset edge back to logical 0.
TEST(ResolutionPresets, CanvasCenteredOffsetsSmallClass)
{
	const int iId = 2, w = 1280, h = 720;	// 800x600 canvas window
	EXPECT_EQ(sgp::UiPresentationScale(iId, w, h), 1);
	EXPECT_EQ(sgp::UiLogicalToPhysicalX(iId, w, h, 0), 240);	// (1280-800)/2
	EXPECT_EQ(sgp::UiPhysicalToLogicalX(iId, w, h, 240), 0);
	EXPECT_EQ(sgp::UiPhysicalToLogicalX(iId, w, h, 239), 0);	// outside: clamp, no wrap
}

// Undersized window: canvas larger than window - offsets go negative and
// scale floors at 1 (legacy overflow behaviour, mirrors GetLetterboxOffsets).
TEST(ResolutionPresets, CanvasUndersizedWindowGoesNegative)
{
	const int iId = 5, w = 640, h = 480;	// 1024x768 canvas in a 640x480 window
	EXPECT_EQ(sgp::UiPresentationScale(iId, w, h), 1);
	EXPECT_EQ(sgp::UiLogicalToPhysicalX(iId, w, h, 0), -192);	// (640-1024)/2
	EXPECT_EQ(sgp::UiLogicalToPhysicalY(iId, w, h, 0), -144);
}

// Widescreen predicate: legacy 720p pin only (the interim 4K opening was
// reverted 2026-12-28 - wide art does not exist yet; re-opens with wave 6).
TEST(ResolutionPresets, WidescreenPredicateIsLegacyPinOnly)
{
	EXPECT_TRUE(sgp::IsWidescreenUILayout(4, 1280, 720));
	EXPECT_FALSE(sgp::IsWidescreenUILayout(20, 1920, 1080));	// wide class, art missing
	EXPECT_FALSE(sgp::IsWidescreenUILayout(25, 3840, 2160));	// 4K, art missing
	EXPECT_FALSE(sgp::IsWidescreenUILayout(5, 1024, 768));
}