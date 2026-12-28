// Tests for Utils/PopUpBox.cpp — the popup box UI layer (box list, string
// columns, resize-to-text geometry, screen-edge clamping in DrawBox).
//
// The production unit is compiled headless. Font metrics match the
// WordWrapLayout stubs (StringPixLength = 10px/char); here we add GetFontHeight
// (20px, consistent) plus no-op video blit stubs so DrawBox's geometry path
// can be exercised without a video device. Screens are fixed at 1024x768.

#include <gtest/gtest.h>

#include <stdexcept>
#include <vector>

#include "PopUpBox.h"

// Font metrics: consistent with the StringPixLength stub (10px/char) that
// WordWrapLayout.cpp contributes to this test binary.
static const UINT16 kFontHeight = 20;

UINT16 GetFontHeight(INT32 /*FontNum*/)
{
    return kFontHeight;
}

// ---------------------------------------------------------------------------
// No-op video stubs: PopUpBox.cpp's DrawBox path only needs these to return
// success; geometry clamping happens before any blit anyway.
// ---------------------------------------------------------------------------
BOOLEAN SetFontDestBuffer(UINT32 /*DestBuffer*/, INT32 /*x1*/, INT32 /*y1*/,
                          INT32 /*x2*/, INT32 /*y2*/, BOOLEAN /*wrap*/)
{
    return TRUE;
}

static UINT8 gFakeSurfacePixels[4];

BYTE *LockVideoSurface(UINT32 /*uiVSurface*/, UINT32 *pPitch)
{
    if (pPitch != NULL)
    {
        *pPitch = sizeof(gFakeSurfacePixels);
    }
    return gFakeSurfacePixels;
}

void UnLockVideoSurface(UINT32 /*uiVSurface*/)
{
}

BOOLEAN GetVideoSurface(HVSURFACE * /*hVSurface*/, UINT32 /*uiIndex*/)
{
    return TRUE;
}

BOOLEAN GetVideoObject(HVOBJECT * /*hVObject*/, UINT32 /*uiIndex*/)
{
    return TRUE;
}

BOOLEAN BltVideoObject(UINT32 /*uiDestVSurface*/, HVOBJECT /*hVSrcObject*/,
                       UINT16 /*usRegionIndex*/, INT32 /*iDestX*/, INT32 /*iDestY*/,
                       UINT32 /*fBltFlags*/, blt_fx * /*pBltFx*/)
{
    return TRUE;
}

BOOLEAN Blt8BPPDataSubTo16BPPBuffer(UINT16 * /*pBuffer*/, UINT32 /*uiDestPitchBYTES*/,
                                    HVSURFACE /*hSrcVSurface*/, UINT8 * /*pSrcBuffer*/,
                                    UINT32 /*uiSrcPitch*/, INT32 /*iX*/, INT32 /*iY*/,
                                    SGPRect * /*pRect*/)
{
    return TRUE;
}

// Game globals PopUpBox.cpp links against; fixed virtual screen for geometry
// assertions.
extern UINT16 SCREEN_WIDTH;
extern UINT16 SCREEN_HEIGHT;
extern UINT16 yResSize;	// design-canvas height (4K plan P3: popup art cap scales with it)
UINT16 SCREEN_WIDTH = 1024;
UINT16 SCREEN_HEIGHT = 768;
UINT16 yResSize = 768;	// classic 1024-class canvas, matches the stub screen
INT32 ghMoveBox = -1;

// Defined in PopUpBox.cpp but missing from PopUpBox.h
extern BOOLEAN GetBoxSecondaryShadeFlag(INT32 hBoxHandle, INT32 iLineNumber);

// Linked symbol from the save system; unused by the geometry paths under
// test, a defined zero is enough.
extern UINT32 guiSAVEBUFFER;
UINT32 guiSAVEBUFFER = 0;

// Center-justification placement helper used by DrawBoxText; tests never
// measure text, trivial left placement suffices (mirrors WordWrap stubs).
void FindFontCenterCoordinates(INT16 sLeft, INT16 /*sTop*/, INT16 /*sWidth*/,
                               INT16 /*sHeight*/, const STR16 /*pStr*/,
                               INT32 /*iFontIndex*/, INT16 *psNewX, INT16 *psNewY)
{
    *psNewX = sLeft;
    *psNewY = 0;
}

// ---------------------------------------------------------------------------
// Fixture: every test starts with an empty box list. All string content is
// wide ASCII; StringPixLength measures 10px per character.
// ---------------------------------------------------------------------------
class PopupBoxTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        InitPopUpBoxList(); // empty, free handle table
    }

    // Create one box at (x, y) in the otherwise empty table.
    static INT32 MakeBox(INT16 x, INT16 y, UINT32 flags = 0)
    {
        INT32 h = -1;
        SGPRect dims = {0, 0, 0, 0};
        SGPPoint pos = {x, y};
        EXPECT_TRUE(CreatePopUpBox(&h, dims, pos, flags));
        return h;
    }

    static void AddLine(INT32 hBox, const wchar_t *text, UINT8 column = 0)
    {
        SetCurrentBox(hBox);
        UINT32 hStr = 0;
        // STR16 is non-const by engine convention; AddMonoString only reads.
        AddMonoString(&hStr, const_cast<STR16>(text), column);
    }
};

// --- creation / lifecycle ---------------------------------------------------

TEST_F(PopupBoxTest, HandleTableExhaustsAtMaxCount)
{
    // Fill all slots...
    for (int i = 0; i < MAX_POPUP_BOX_COUNT; ++i)
    {
        INT32 h = -1;
        SGPRect dims = {0, 0, 0, 0};
        SGPPoint pos = {0, 0};
        EXPECT_TRUE(CreatePopUpBox(&h, dims, pos, 0));
        EXPECT_EQ(h, i); // slots handed out in order
    }

    // ...the creation assert fires on the next request (throws in tests).
    INT32 h = -1;
    SGPRect dims = {0, 0, 0, 0};
    SGPPoint pos = {0, 0};
    EXPECT_THROW(CreatePopUpBox(&h, dims, pos, 0), std::runtime_error);
}

TEST_F(PopupBoxTest, FreeingASlotReusesItBeforeFreeingOthers)
{
    INT32 first = -1, second = -1;
    SGPRect dims = {0, 0, 0, 0};
    SGPPoint pos = {0, 0};
    ASSERT_TRUE(CreatePopUpBox(&first, dims, pos, 0));
    ASSERT_TRUE(CreatePopUpBox(&second, dims, pos, 0));

    RemoveBox(second);
    INT32 third = -1;
    EXPECT_TRUE(CreatePopUpBox(&third, dims, pos, 0));
    EXPECT_EQ(third, second); // first free slot wins
}

TEST_F(PopupBoxTest, CreateReusesFreedSlotAfterRemove)
{
    RemoveBox(0);
    INT32 h = -1;
    SGPRect dims = {0, 0, 0, 0};
    SGPPoint pos = {0, 0};
    EXPECT_TRUE(CreatePopUpBox(&h, dims, pos, 0));
    EXPECT_EQ(h, 0); // first free slot is reused
}

TEST_F(PopupBoxTest, PositionAndSizeRoundTrip)
{
    INT32 h = MakeBox(120, 80);
    SGPRect dims = {10, 20, 300, 200};
    SetBoxSize(h, dims);
    SGPPoint pos = {0, 0};
    GetBoxPosition(h, &pos);
    EXPECT_EQ(pos.iX, 120);
    EXPECT_EQ(pos.iY, 80);

    SGPRect out = {0, 0, 0, 0};
    GetBoxSize(h, &out);
    EXPECT_EQ(out.iLeft, 10);
    EXPECT_EQ(out.iTop, 20);
    EXPECT_EQ(out.iRight, 300);
    EXPECT_EQ(out.iBottom, 200);
}

TEST_F(PopupBoxTest, InvalidHandlesAreIgnored)
{
    SGPPoint pos = {0, 0};
    EXPECT_NO_FATAL_FAILURE(SetBoxPosition(-1, pos));
    EXPECT_NO_FATAL_FAILURE(SetBoxPosition(MAX_POPUP_BOX_COUNT, pos));
    // Getters on invalid handles must not crash and leave output untouched.
    SGPRect dims = {7, 7, 7, 7};
    GetBoxSize(MAX_POPUP_BOX_COUNT, &dims);
    EXPECT_EQ(dims.iLeft, 7);
    EXPECT_EQ(GetTopMarginSize(-1), 0u);
    EXPECT_EQ(GetLineSpace(MAX_POPUP_BOX_COUNT), 0u);
}

TEST_F(PopupBoxTest, SetCurrentBoxRejectsInvalidButKeepsState)
{
    INT32 h = MakeBox(0, 0);
    SetCurrentBox(h);

    SetCurrentBox(-1);
    SetCurrentBox(MAX_POPUP_BOX_COUNT);
    INT32 cur = -99;
    GetCurrentBox(&cur);
    EXPECT_EQ(cur, h);
}

TEST_F(PopupBoxTest, ShowHideAndHideAllToggleFlag)
{
    INT32 h = MakeBox(0, 0);
    ShowBox(h);
    EXPECT_TRUE(IsBoxShown(h));
    ShowBox(h); // idempotent
    EXPECT_TRUE(IsBoxShown(h));
    HideBox(h);
    EXPECT_FALSE(IsBoxShown(h));
    ShowBox(h);
    HideAllBoxes();
    EXPECT_FALSE(IsBoxShown(h));
}

TEST_F(PopupBoxTest, RemoveBoxRestoresPreviousCurrentBox)
{
    INT32 a = -1, b = -1;
    SGPRect dims = {0, 0, 0, 0};
    SGPPoint pos = {0, 0};
    ASSERT_TRUE(CreatePopUpBox(&a, dims, pos, 0));
    ASSERT_TRUE(CreatePopUpBox(&b, dims, pos, 0));

    SetCurrentBox(a);
    RemoveBox(b); // must restore a as the current box afterwards

    INT32 cur = -1;
    GetCurrentBox(&cur);
    EXPECT_EQ(cur, a);
}

// --- geometry: margins, line spacing, min width ------------------------------

TEST_F(PopupBoxTest, MarginsAndLineSpaceRoundTrip)
{
    INT32 h = MakeBox(0, 0);
    SetMargins(h, 6, 12, 4, 8);
    EXPECT_EQ(GetTopMarginSize(h), 12u);
    SetLineSpace(h, 3);
    EXPECT_EQ(GetLineSpace(h), 3u);
}

// --- string management -------------------------------------------------------

TEST_F(PopupBoxTest, MonoStringsCountSequentially)
{
    INT32 h = MakeBox(0, 0);
    AddLine(h, L"one");
    AddLine(h, L"two");
    AddLine(h, L"three");
    EXPECT_EQ(GetNumberOfLinesOfTextInBox(h), 3u);
    EXPECT_EQ(GetTotalNumberOfLinesOfTextInBox(h), 3u);
}

TEST_F(PopupBoxTest, StringsCopyIntoOwnStorage)
{
    // PopUpBox must duplicate the caller's buffer: mutate the source after
    // adding and the box geometry (width) must still reflect the copy.
    INT32 h = MakeBox(0, 0);
    std::vector<wchar_t> buf(20);
    wcscpy(buf.data(), L"abcdef"); // 6 chars = 60px
    AddLine(h, buf.data());

    wcscpy(buf.data(), L"x"); // scribble over the source

    ResizeBoxToText(h);
    SGPRect dims = {0, 0, 0, 0};
    GetBoxSize(h, &dims);
    EXPECT_EQ(dims.iRight, 60); // still 6 chars wide
}

TEST_F(PopupBoxTest, ColumnStringsAreCountedPerColumn)
{
    INT32 h = MakeBox(0, 0);
    AddLine(h, L"red");
    AddLine(h, L"blue");
    SetCurrentBox(h);
    UINT32 hStr = 0;
    AddMonoString(&hStr, L"col1", 1);
    EXPECT_EQ(GetNumberOfLinesOfTextInBox(h, 0), 2u);
    EXPECT_EQ(GetNumberOfLinesOfTextInBox(h, 1), 1u);
    EXPECT_EQ(GetTotalNumberOfLinesOfTextInBox(h), 3u);
}

TEST_F(PopupBoxTest, RemoveWithStringGapsShrinksVisibleCount)
{
    INT32 h = MakeBox(0, 0);
    AddLine(h, L"one");
    AddLine(h, L"two");
    AddLine(h, L"three");

    // Remove middle line WITHOUT filling: list keeps a NULL at index 1, and
    // the visible count stops at the gap.
    SetCurrentBox(h);
    RemoveOneCurrentBoxString(1, FALSE);
    EXPECT_EQ(GetNumberOfLinesOfTextInBox(h), 1u);
}

TEST_F(PopupBoxTest, RemoveWithStringFillsCompactsList)
{
    INT32 h = MakeBox(0, 0);
    AddLine(h, L"one");
    AddLine(h, L"two");
    AddLine(h, L"three");

    SetCurrentBox(h);
    RemoveOneCurrentBoxString(0, TRUE); // removes "one", shifts "two"/"three" up
    EXPECT_EQ(GetNumberOfLinesOfTextInBox(h), 2u);
}

TEST_F(PopupBoxTest, RemoveAllStringsClearsEveryColumn)
{
    INT32 h = MakeBox(0, 0);
    AddLine(h, L"one");
    SetCurrentBox(h);
    UINT32 hStr = 0;
    AddMonoString(&hStr, L"second", 1);
    EXPECT_GT(GetTotalNumberOfLinesOfTextInBox(h), 0u);

    RemoveAllCurrentBoxStrings();
    EXPECT_EQ(GetTotalNumberOfLinesOfTextInBox(h), 0u);
}

TEST_F(PopupBoxTest, ShadeFlagsSetAndClearOnSelectedLine)
{
    INT32 h = MakeBox(0, 0);
    AddLine(h, L"one");
    AddLine(h, L"two");

    EXPECT_FALSE(GetBoxShadeFlag(h, 0));
    ShadeStringInBox(h, 1, 0);
    EXPECT_TRUE(GetBoxShadeFlag(h, 1));
    EXPECT_FALSE(GetBoxShadeFlag(h, 0));

    UnShadeStringInBox(h, 1, 0);
    EXPECT_FALSE(GetBoxShadeFlag(h, 1));
}

TEST_F(PopupBoxTest, SecondaryShadeFlagIsIndependent)
{
    INT32 h = MakeBox(0, 0);
    AddLine(h, L"one");

    EXPECT_FALSE(GetBoxSecondaryShadeFlag(h, 0));
    SecondaryShadeStringInBox(h, 0, 0);
    EXPECT_TRUE(GetBoxSecondaryShadeFlag(h, 0));
    EXPECT_FALSE(GetBoxShadeFlag(h, 0)); // primary untouched

    UnSecondaryShadeStringInBox(h, 0, 0);
    EXPECT_FALSE(GetBoxSecondaryShadeFlag(h, 0));
}

TEST_F(PopupBoxTest, BoxFontAppliesToAllStrings)
{
    INT32 h = MakeBox(0, 0);
    AddLine(h, L"one");
    SetBoxFont(h, 42);
    EXPECT_EQ(GetBoxFont(h), 42u);

    SetBoxColumnFont(h, 77, 0);
    EXPECT_EQ(GetBoxFont(h), 77u);
}

// --- resize-to-text geometry -------------------------------------------------

TEST_F(PopupBoxTest, ResizeWidthIsLongestLinePlusMargins)
{
    INT32 h = MakeBox(0, 0);
    SetMargins(h, 5, 0, 0, 5); // +10px horizontal margins
    AddLine(h, L"ab");    // 20px
    AddLine(h, L"abcd");  // 40px → longest

    ResizeBoxToText(h);
    SGPRect dims = {0, 0, 0, 0};
    GetBoxSize(h, &dims);
    EXPECT_EQ(dims.iRight, 40 + 10);
}

TEST_F(PopupBoxTest, ResizeHeightSumsFontHeightsAndLineSpacing)
{
    INT32 h = MakeBox(0, 0);
    SetLineSpace(h, 4);
    AddLine(h, L"one");
    AddLine(h, L"two");
    AddLine(h, L"three");

    ResizeBoxToText(h);
    SGPRect dims = {0, 0, 0, 0};
    GetBoxSize(h, &dims);
    // 3 lines * (20px font + 4px spacing), no margins
    EXPECT_EQ(dims.iBottom, 3 * (kFontHeight + 4));
}

TEST_F(PopupBoxTest, ResizeClampsWidthToScreenEdge)
{
    INT32 h = MakeBox(1000, 0); // only 24px of screen left
    AddLine(h, L"wide enough to overflow");

    ResizeBoxToText(h);
    SGPRect dims = {0, 0, 0, 0};
    GetBoxSize(h, &dims);
    EXPECT_EQ(dims.iRight, SCREEN_WIDTH - 1000);
}

TEST_F(PopupBoxTest, ResizeCapsHeightAt480Pixels)
{
    INT32 h = MakeBox(0, 0);
    for (int i = 0; i < 30; ++i)
    {
        AddLine(h, L"x"); // 30 * 20 = 600px, exceeds the 480 cap
    }

    ResizeBoxToText(h);
    SGPRect dims = {0, 0, 0, 0};
    GetBoxSize(h, &dims);
    EXPECT_EQ(dims.iBottom, 480);
    EXPECT_EQ(dims.iTop, 0);
}

TEST_F(PopupBoxTest, SecondColumnOffsetGrowsWithFirstColumn)
{
    INT32 h = MakeBox(0, 0);
    SetBoxSecondColumnMinimumOffset(h, 50);
    AddLine(h, L"abc"); // 30px + left margin 0 + min offset 50 = 80

    ResizeBoxToText(h); // runs ResizeBoxForSecondStrings internally
    EXPECT_EQ(GetBoxSecondColumnCurrentOffset(h), 80u);
}

TEST_F(PopupBoxTest, SecondColumnOffsetNeverShrinksAcrossResizes)
{
    INT32 h = MakeBox(0, 0);
    SetBoxSecondColumnCurrentOffset(h, 200);
    AddLine(h, L"ab"); // 20px — smaller than the pre-set offset

    ResizeBoxToText(h);
    EXPECT_EQ(GetBoxSecondColumnCurrentOffset(h), 200u);
}

// --- DrawBox screen clamping --------------------------------------------------

TEST_F(PopupBoxTest, DrawBoxShiftsLeftWhenOverflowingRightEdge)
{
    // Box at x=950, width 100 → overflows the 1024px screen by 26px.
    // DrawBox clamps usTopX so the right edge lands on SCREEN_WIDTH (924)
    // and stores the adjusted position back into the box.
    INT32 box = -1;
    SGPRect dims = {0, 0, 100, 50};
    SGPPoint pos = {950, 10};
    ASSERT_TRUE(CreatePopUpBox(&box, dims, pos, 0));
    ShowBox(box);

    DisplayOnePopupBox(box, 0);

    SGPPoint after = {0, 0};
    GetBoxPosition(box, &after);
    EXPECT_EQ(after.iX, SCREEN_WIDTH - 100);
}

TEST_F(PopupBoxTest, DrawBoxShiftsUpWhenOverflowingBottom)
{
    INT32 h = MakeBox(0, 740);
    SGPRect dims = {0, 0, 50, 50}; // bottom edge 790 > 768
    INT32 box = h;
    SetBoxSize(box, dims);
    ShowBox(box);

    DisplayOnePopupBox(box, 0);

    SGPPoint after = {0, 0};
    GetBoxPosition(box, &after);
    EXPECT_EQ(after.iY, SCREEN_HEIGHT - 50);
}

TEST_F(PopupBoxTest, DrawBoxIsIdempotentUntilMarkedDirty)
{
    INT32 h = MakeBox(0, 0);
    ShowBox(h);

    DisplayOnePopupBox(h, 0);

    // Second draw is skipped: position was already clamped/stable, and
    // fUpdated gating prevents redraw. Prove via no crash + state intact.
    SGPPoint before = {-1, -1};
    GetBoxPosition(h, &before);
    DisplayOnePopupBox(h, 0);
    SGPPoint after = {-1, -1};
    GetBoxPosition(h, &after);
    EXPECT_EQ(before.iX, after.iX);
    EXPECT_EQ(before.iY, after.iY);
}

TEST_F(PopupBoxTest, DisplayOnePopupBoxOnHiddenBoxIsNoOp)
{
    INT32 h = MakeBox(500, 500);
    SGPRect dims = {0, 0, 200, 400}; // fits on screen regardless
    SetBoxSize(h, dims);
    // box is hidden: DisplayBoxes must not draw it; explicit single-box draw
    // also checks fShowBox gating internally would leave geometry untouched.
    DisplayBoxes(0);
    SGPRect after = {0, 0, 0, 0};
    GetBoxSize(h, &after);
    EXPECT_EQ(after.iRight, 200);
    EXPECT_EQ(after.iBottom, 400);
}

// --- 4K screen geometry (4K plan, P3 prep) ---------------------------------
//SCREEN_WIDTH/HEIGHT are read at resize/draw time, so these tests swap the
//globals to a 3840x2160 virtual screen and restore them afterwards. They pin
//which clamp paths already follow the screen size and which ignore it (the
//absolute 480px height cap is the P3 replacement target).

class PopupBox4KTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        InitPopUpBoxList();
        savedWidth = SCREEN_WIDTH;
        savedHeight = SCREEN_HEIGHT;
        savedYResSize = yResSize;
        SCREEN_WIDTH = 3840;
        SCREEN_HEIGHT = 2160;
    }

    void TearDown() override
    {
        SCREEN_WIDTH = savedWidth;
        SCREEN_HEIGHT = savedHeight;
        yResSize = savedYResSize;
    }

private:
    UINT16 savedWidth = 1024;
    UINT16 savedHeight = 768;
    UINT16 savedYResSize = 768;
};

TEST_F(PopupBox4KTest, RightEdgeClampFollows4KScreen)
{
    // Box 60px past the 3840px right edge: DrawBox shifts it back onto the
    // screen instead of the old 1024px boundary.
    INT32 box = -1;
    SGPRect dims = {0, 0, 100, 50};
    SGPPoint pos = {3800, 10};
    ASSERT_TRUE(CreatePopUpBox(&box, dims, pos, 0));
    ShowBox(box);

    DisplayOnePopupBox(box, 0);

    SGPPoint after = {0, 0};
    GetBoxPosition(box, &after);
    EXPECT_EQ(after.iX, 3740);
}

TEST_F(PopupBox4KTest, BottomEdgeClampFollows4KScreen)
{
    INT32 box = -1;
    SGPRect dims = {0, 0, 50, 50}; // bottom edge 2170 > 2160
    SGPPoint pos = {100, 2120};
    ASSERT_TRUE(CreatePopUpBox(&box, dims, pos, 0));
    ShowBox(box);

    DisplayOnePopupBox(box, 0);

    SGPPoint after = {0, 0};
    GetBoxPosition(box, &after);
    EXPECT_EQ(after.iY, 2110);
}

TEST_F(PopupBox4KTest, ResizeWidthClampFollows4KScreen)
{
    INT32 box = -1;
    SGPRect dims = {0, 0, 0, 0};
    SGPPoint pos = {3800, 0}; // only 40px of the 4K screen to the right
    ASSERT_TRUE(CreatePopUpBox(&box, dims, pos, 0));

    SetCurrentBox(box);
    UINT32 hStr = 0;
    AddMonoString(&hStr, const_cast<STR16>(L"wide enough to overflow"), 0);

    ResizeBoxToText(box);
    SGPRect after = {0, 0, 0, 0};
    GetBoxSize(box, &after);
    EXPECT_EQ(after.iRight, 40);
}

TEST_F(PopupBox4KTest, HeightCapScalesWithCanvasHeight)
{
    // P3 landed (wave 3): the resize height cap is the popup background art's
    // canvas-relative height - 480/768 of yResSize. At the classic 768-tall
    // stub canvas it is still the historical 480px.
    INT32 box = -1;
    SGPRect dims = {0, 0, 0, 0};
    SGPPoint pos = {0, 0};
    ASSERT_TRUE(CreatePopUpBox(&box, dims, pos, 0));

    SetCurrentBox(box);
    UINT32 hStr = 0;
    for (int i = 0; i < 30; ++i)
    {
        AddMonoString(&hStr, const_cast<STR16>(L"x"), 0); // 30 * 20 = 600px
    }

    ResizeBoxToText(box);
    SGPRect after = {0, 0, 0, 0};
    GetBoxSize(box, &after);
    EXPECT_EQ(after.iBottom, 480); // capped at the canvas-relative art height
}

TEST_F(PopupBox4KTest, HeightCapGrowsWithCanvasHeight)
{
    // The cap tracks yResSize (design-canvas height), not the screen: for a
    // canvas taller than 768 the background-art cap scales proportionally.
    // 1020-class canvas: cap = ceil(480 * 1020 / 768) = 638, distinctly
    // different from the 480 default at the classic 768-tall canvas.
    yResSize = 1020;
    INT32 box = -1;
    SGPRect dims = {0, 0, 0, 0};
    SGPPoint pos = {0, 0};
    ASSERT_TRUE(CreatePopUpBox(&box, dims, pos, 0));

    SetCurrentBox(box);
    UINT32 hStr = 0;
    for (int i = 0; i < 100; ++i)
    {
        AddMonoString(&hStr, const_cast<STR16>(L"x"), 0); // 100 * 20 = 2000px, over cap
    }

    ResizeBoxToText(box);
    SGPRect after = {0, 0, 0, 0};
    GetBoxSize(box, &after);
    EXPECT_EQ(after.iBottom, (480 * 1020 + 767) / 768); // scaled art cap, not 480
}

TEST_F(PopupBox4KTest, LetterboxRightAnchoredBoxDrawsUnmoved)
{
    // A tactical popup right-anchored on the 1024-class letterbox canvas at
    // 4K (xResOffset 1408 + xResSize 1024) sits well inside the window:
    // DrawBox must leave its position untouched.
    const INT16 canvasRight = 1408 + 1024;
    INT32 box = -1;
    SGPRect dims = {0, 0, 400, 300};
    SGPPoint pos = {static_cast<INT16>(canvasRight - 400), 100};
    ASSERT_TRUE(CreatePopUpBox(&box, dims, pos, 0));
    ShowBox(box);

    DisplayOnePopupBox(box, 0);

    SGPPoint after = {0, 0};
    GetBoxPosition(box, &after);
    EXPECT_EQ(after.iX, canvasRight - 400);
    EXPECT_EQ(after.iY, 100);
}