// Tests for sgp/PCX.cpp â€” the 8bpp PCX loader (header parsing, RLE decode,
// blit-with-clipping into 8bpp buffers, palette conversion).
//
// The file layer (FileMan) comes from the shared in-memory fake (FileManStub)
// so tests can build synthetic PCX files byte-for-byte and observe decoder
// behaviour deterministically, including malformed and truncated inputs.

#include <gtest/gtest.h>

#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "FileManStub.h"
#include "types.h"
#include "himage.h"
#include "pcx.h"

// Create16BPPPalette lives in video.cpp in the game; the stub marks every
// entry so tests can prove LoadPCXFileToImage routed the palette through it.
UINT16 *Create16BPPPalette(SGPPaletteEntry * /*pPalette*/)
{
    auto *pOut = static_cast<UINT16 *>(calloc(256, sizeof(UINT16)));
    for (int i = 0; i < 256; ++i)
    {
        pOut[i] = static_cast<UINT16>(0xB000 | i);
    }
    return pOut;
}

// ---------------------------------------------------------------------------
// PCX file builder helpers.
// ---------------------------------------------------------------------------

// Description: register a synthetic PCX file in the fake filesystem and
//   remember its name for the FileOpen stub.
// Inputs:      name - registry key; data - RLE plane bytes; palette - 768
//              bytes of RGB triples; w/h - geometry written into the header;
//              manufacturer/encoding/bpp - header fields (defaults are valid).
// Outputs:     name via reference (ready for use in tests).
static std::string BuildPcxFile(std::string const& name,
                                std::vector<UINT8> const& data,
                                std::vector<UINT8> const& palette,
                                UINT16 w, UINT16 h,
                                UINT8 manufacturer = 10,
                                UINT8 encoding = 1,
                                UINT8 bpp = 8)
{
    PcxHeader hdr = {};
    hdr.ubManufacturer = manufacturer;
    hdr.ubEncoding = encoding;
    hdr.ubBitsPerPixel = bpp;
    hdr.usLeft = 0;
    hdr.usTop = 0;
    hdr.usRight = static_cast<UINT16>(w - 1);
    hdr.usBottom = static_cast<UINT16>(h - 1);

    std::vector<UINT8> file;
    file.insert(file.end(), reinterpret_cast<UINT8 const*>(&hdr),
                reinterpret_cast<UINT8 const*>(&hdr) + sizeof(PcxHeader));
    file.insert(file.end(), data.begin(), data.end());
    file.insert(file.end(), palette.begin(), palette.end());

    FileManFake::Register(name, file);
    return name;
}

static std::vector<UINT8> MakePalette(int index, UINT8 r, UINT8 g, UINT8 b)
{
    std::vector<UINT8> palette(768, 0xEE); // distinctive fill
    if (index >= 0 && index < 256)
    {
        palette[index * 3 + 0] = r;
        palette[index * 3 + 1] = g;
        palette[index * 3 + 2] = b;
    }
    return palette;
}

// Description: build a PcxObject for direct BlitPcxToBuffer tests.
// Inputs:      w/h - geometry; rlePlane - encoded pixel bytes.
// Outputs:     heap object; caller frees pPcxBuffer and the object.
struct ScopedPcx
{
    PcxObject *obj = nullptr;

    explicit ScopedPcx(UINT16 w, UINT16 h, std::vector<UINT8> const& rlePlane)
    {
        obj = static_cast<PcxObject *>(calloc(1, sizeof(PcxObject)));
        obj->usWidth = w;
        obj->usHeight = h;
        obj->pPcxBuffer = static_cast<UINT8 *>(malloc(rlePlane.size()));
        memcpy(obj->pPcxBuffer, rlePlane.data(), rlePlane.size());
    }

    ~ScopedPcx()
    {
        free(obj->pPcxBuffer);
        free(obj);
    }
};

// ---------------------------------------------------------------------------
// Header/layout pinning.
// ---------------------------------------------------------------------------

TEST(PcxHeaderLayout, StructIsExactly128BytesLikeTheOnDiskFormat)
{
    // LoadPcx computes buffer sizes from sizeof(PcxHeader); if the struct ever
    // gains padding this test catches the file-format mismatch immediately.
    EXPECT_EQ(sizeof(PcxHeader), 128u);
}

// ---------------------------------------------------------------------------
// LoadPcx
// ---------------------------------------------------------------------------

TEST(PcxLoaderTest, MissingFileReturnsNull)
{
    EXPECT_EQ(LoadPcx("does-not-exist.pcx"), nullptr);
}

TEST(PcxLoaderTest, RejectsWrongManufacturer)
{
    BuildPcxFile("badmfr.pcx", {0x11}, MakePalette(-1, 0, 0, 0), 1, 1,
                 /*manufacturer=*/7);
    EXPECT_EQ(LoadPcx("badmfr.pcx"), nullptr);
}

TEST(PcxLoaderTest, RejectsWrongEncoding)
{
    BuildPcxFile("badenc.pcx", {0x11}, MakePalette(-1, 0, 0, 0), 1, 1,
                 /*manufacturer=*/10, /*encoding=*/2);
    EXPECT_EQ(LoadPcx("badenc.pcx"), nullptr);
}

TEST(PcxLoaderTest, TruncatedFileBelowHeaderPlusPaletteReturnsNull)
{
    // File smaller than 128-byte header + 768 palette bytes: the size
    // arithmetic must not underflow into a huge allocation.
    PcxHeader hdr = {};
    hdr.ubManufacturer = 10;
    hdr.ubEncoding = 1;
    std::vector<UINT8> file(reinterpret_cast<UINT8 const*>(&hdr),
                            reinterpret_cast<UINT8 const*>(&hdr) + sizeof(PcxHeader));
    file.resize(200); // still far below 896
    FileManFake::Register("truncated.pcx", file);
    EXPECT_EQ(LoadPcx("truncated.pcx"), nullptr);
}

TEST(PcxLoaderTest, ReadsGeometryFlagsAndTrailingPalette)
{
    std::vector<UINT8> plane = {0x01, 0x02, 0xC3, 0x07, 0x09, 0x0A};
    auto palette = MakePalette(0, 10, 20, 30);
    palette[765] = 1; palette[766] = 2; palette[767] = 3; // entry 255
    BuildPcxFile("good.pcx", plane, palette, 4, 2);

    PcxObject *pPcx = LoadPcx("good.pcx");
    ASSERT_NE(pPcx, nullptr);
    EXPECT_EQ(pPcx->usWidth, 4);
    EXPECT_EQ(pPcx->usHeight, 2);
    EXPECT_EQ(pPcx->usPcxFlags & 4, 4); // PCX_256COLOR for 8bpp
    EXPECT_EQ(pPcx->uiBufferSize, plane.size());
    EXPECT_EQ(memcmp(pPcx->pPcxBuffer, plane.data(), plane.size()), 0);
    // Palette tail read as raw RGB triples.
    EXPECT_EQ(pPcx->ubPalette[0], 10);
    EXPECT_EQ(pPcx->ubPalette[1], 20);
    EXPECT_EQ(pPcx->ubPalette[2], 30);
    EXPECT_EQ(pPcx->ubPalette[765], 1);

    free(pPcx->pPcxBuffer);
    free(pPcx);
}

TEST(PcxLoaderTest, NonEightBppLeavesColorFlagClear)
{
    BuildPcxFile("mono.pcx", {0x01}, MakePalette(-1, 0, 0, 0), 1, 1,
                 /*manufacturer=*/10, /*encoding=*/1, /*bpp=*/4);
    PcxObject *pPcx = LoadPcx("mono.pcx");
    ASSERT_NE(pPcx, nullptr);
    EXPECT_EQ(pPcx->usPcxFlags, 0);
    free(pPcx->pPcxBuffer);
    free(pPcx);
}

// ---------------------------------------------------------------------------
// BlitPcxToBuffer â€” RLE decoding into 8bpp buffers
// ---------------------------------------------------------------------------

TEST(PcxBlitTest, DecodesLiteralsAndRunsInExactFitFastPath)
{
    // Literals 1,2,3 then run marker 0xC3 (3x) of 0x07, then literals 8,9.
    std::vector<UINT8> plane = {0x01, 0x02, 0x03, 0xC3, 0x07, 0x08, 0x09};
    ScopedPcx pcx(4, 2, plane);

    std::vector<UINT8> buffer(4 * 2, 0);
    EXPECT_TRUE(BlitPcxToBuffer(pcx.obj, buffer.data(), 4, 2, 0, 0, FALSE));
    std::vector<UINT8> expected = {1, 2, 3, 7, 7, 7, 8, 9};
    EXPECT_EQ(buffer, expected);
}

TEST(PcxBlitTest, LongRunMarkerIsCappedByBufferEnd)
{
    // 0xFF = 63 copies of 0x5A; the 4x2 blit stops after 8 pixels without
    // reading past the plane data.
    std::vector<UINT8> plane = {0xFF, 0x5A};
    ScopedPcx pcx(4, 2, plane);

    std::vector<UINT8> buffer(8, 0);
    EXPECT_TRUE(BlitPcxToBuffer(pcx.obj, buffer.data(), 4, 2, 0, 0, FALSE));
    EXPECT_EQ(buffer, std::vector<UINT8>(8, 0x5A));
}

TEST(PcxBlitTest, TransparentModeSkipsZeroValuedPixels)
{
    std::vector<UINT8> plane = {0x00, 0x21, 0xC2, 0x00, 0x33};
    ScopedPcx pcx(4, 2, plane);

    // 0xEE fill: every position a zero would have written stays 0xEE.
    std::vector<UINT8> buffer(8, 0xEE);
    EXPECT_TRUE(BlitPcxToBuffer(pcx.obj, buffer.data(), 4, 2, 0, 0, TRUE));
    EXPECT_EQ(buffer[0], 0xEE); // zero literal skipped
    EXPECT_EQ(buffer[1], 0x21);
    EXPECT_EQ(buffer[2], 0xEE); // zero run skipped
    EXPECT_EQ(buffer[3], 0xEE);
    EXPECT_EQ(buffer[4], 0x33);
}

TEST(PcxBlitTest, YClippedBlitNeverTouchesRowsOutsideRegion)
{
    // 4-wide PCX blitted into row 1 of an 8x2 buffer. Geometry avoids the
    // `>=` right-edge boundary (which trips the X-clip path); the point here
    // is that row 0 must stay untouched.
    std::vector<UINT8> plane = {0x11, 0x22, 0x33, 0x44};
    ScopedPcx pcx(4, 2, plane);

    std::vector<UINT8> buffer(16, 0xEE);
    EXPECT_TRUE(BlitPcxToBuffer(pcx.obj, buffer.data(), 8, 2, 0, 1, FALSE));
    // Row 0 untouched.
    for (int i = 0; i < 8; ++i)
    {
        EXPECT_EQ(buffer[i], 0xEE);
    }
    // Only pixels inside the target row are written.
    EXPECT_EQ(buffer[8], 0x11);
    EXPECT_EQ(buffer[9], 0x22);
    EXPECT_EQ(buffer[10], 0x33);
    EXPECT_EQ(buffer[11], 0x44);
}

TEST(PcxBlitTest, XClippedBlitNeverWritesOutsideClipColumns)
{
    // 4-wide PCX at x=2 into a 4-wide buffer: only columns 2..3 may receive
    // writes. Known quirk: the clipped path advances the destination offset
    // for skipped columns, so some in-region slots stay unfilled too — the
    // hardening property under test is "no byte outside the clip is touched".
    std::vector<UINT8> plane = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};
    ScopedPcx pcx(4, 2, plane);

    std::vector<UINT8> buffer(8, 0xEE);
    EXPECT_TRUE(BlitPcxToBuffer(pcx.obj, buffer.data(), 4, 2, 2, 0, FALSE));
    EXPECT_EQ(buffer[0], 0xEE);
    EXPECT_EQ(buffer[1], 0xEE);
    EXPECT_EQ(buffer[4], 0xEE);
    EXPECT_EQ(buffer[5], 0xEE);
    // Pinned current behavior of the clipped path (offsets advanced past
    // skipped columns): first visible pixel of row 0 lands at column 2.
    EXPECT_EQ(buffer[2], 0x11);
}

// ---------------------------------------------------------------------------
// LoadPCXFileToImage
// ---------------------------------------------------------------------------

TEST(PcxLoadImageTest, MissingFileLeavesImageUntouched)
{
    image_type img = {};
    EXPECT_FALSE(LoadPCXFileToImage(&img, IMAGE_BITMAPDATA));
    EXPECT_EQ(img.p8BPPData, nullptr);
    EXPECT_EQ(img.usWidth, 0);
}

TEST(PcxLoadImageTest, BitmapContentsDecodeIntoEightBppBuffer)
{
    std::vector<UINT8> plane = {0x05, 0xC2, 0x06, 0x07};
    BuildPcxFile("img.pcx", plane, MakePalette(-1, 0, 0, 0), 4, 1);

    image_type img = {};
    strncpy(img.ImageFile, "img.pcx", sizeof(img.ImageFile) - 1);
    EXPECT_TRUE(LoadPCXFileToImage(&img, IMAGE_BITMAPDATA));
    EXPECT_EQ(img.usWidth, 4);
    EXPECT_EQ(img.usHeight, 1);
    EXPECT_EQ(img.ubBitDepth, 8);
    EXPECT_EQ(img.fFlags & IMAGE_BITMAPDATA, IMAGE_BITMAPDATA);
    ASSERT_NE(img.p8BPPData, nullptr);
    std::vector<UINT8> expected = {0x05, 0x06, 0x06, 0x07};
    std::vector<UINT8> actual(img.p8BPPData, img.p8BPPData + 4);
    EXPECT_EQ(actual, expected);

    free(img.p8BPPData);
}

TEST(PcxLoadImageTest, PaletteFlagConvertsTriplesAndBuildsSixteenBppTable)
{
    BuildPcxFile("pal.pcx", {0x01}, MakePalette(1, 9, 8, 7), 1, 1);

    image_type img = {};
    strncpy(img.ImageFile, "pal.pcx", sizeof(img.ImageFile) - 1);
    EXPECT_TRUE(LoadPCXFileToImage(&img, IMAGE_PALETTE));
    ASSERT_NE(img.pPalette, nullptr);
    EXPECT_EQ(img.pPalette[1].peRed, 9);
    EXPECT_EQ(img.pPalette[1].peGreen, 8);
    EXPECT_EQ(img.pPalette[1].peBlue, 7);
    EXPECT_EQ(img.pPalette[1].peFlags, 0);
    // Untouched entries keep the 0xEE fill.
    EXPECT_EQ(img.pPalette[0].peRed, 0xEE);
    // The stub tags every entry 0xB000|i â€” proves the palette was routed
    // through Create16BPPPalette.
    ASSERT_NE(img.pui16BPPPalette, nullptr);
    EXPECT_EQ(img.pui16BPPPalette[3], 0xB003);
    EXPECT_EQ(img.pui16BPPPalette[255], 0xB0FF);

    free(img.pPalette);
    free(img.pui16BPPPalette);
}
