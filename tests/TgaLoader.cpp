// Tests for sgp/impTGA.cpp — the TGA importer behind LoadTGAFileToImage:
// header dispatch, id/colour-map skipping via FileSeek, and the uncompressed
// 24bpp (BGR -> RGB swap, bottom-up row flip) and 16bpp (raw row flip) paths.
//
// File access goes through the shared in-memory FileMan fake (FileManStub).

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "FileManStub.h"
#include "MemMan.h"
#include "types.h"
#include "himage.h"
#include "impTGA.h"

// ---------------------------------------------------------------------------
// TGA builders.
// ---------------------------------------------------------------------------

static void AppendU8(std::vector<UINT8>& v, UINT8 x)
{
	v.push_back(x);
}

static void AppendU16(std::vector<UINT8>& v, UINT16 x)
{
	v.push_back(static_cast<UINT8>(x & 0xFF));
	v.push_back(static_cast<UINT8>((x >> 8) & 0xFF));
}

// Description: assemble an uncompressed-RGB (type 2) TGA byte stream.
// Inputs:      imgId - id-length field skipped after the header; colMap -
//              colour-map flag (loader skips colMapLength*(bpp/8) bytes when
//              set, so callers keep colMapLength == 1); w/h - pixel geometry;
//              bpp - 16 or 24; pixels - raw file-order rows (BGR for 24bpp).
// Outputs:     complete file bytes ready for FileManFake::Register.
static std::vector<UINT8> BuildTga(UINT8 imgId, UINT8 type, UINT16 w, UINT16 h,
                                   UINT8 bpp, std::vector<UINT8> const& pixels,
                                   UINT8 colMap = 0)
{
	std::vector<UINT8> f;
	AppendU8(f, imgId);
	AppendU8(f, colMap);
	AppendU8(f, type);
	if (type != 2)
	{
		return f; // dispatch-only stubs need nothing past the first 3 bytes
	}
	AppendU16(f, 0); // colmap origin
	AppendU16(f, 1); // colmap length (1 entry when colMap is set)
	AppendU8(f, 0);  // colmap entry size
	AppendU16(f, 0); // x origin
	AppendU16(f, 0); // y origin
	AppendU16(f, w);
	AppendU16(f, h);
	AppendU8(f, bpp);
	AppendU8(f, 0); // image descriptor
	for (UINT8 i = 0; i < imgId; ++i) // skip-me id bytes
	{
		AppendU8(f, 0xFF);
	}
	if (colMap) // skip-me colour map: colMapLength * (bpp/8) bytes
	{
		for (UINT32 i = 0; i < bpp / 8; ++i)
		{
			AppendU8(f, 0xAA);
		}
	}
	f.insert(f.end(), pixels.begin(), pixels.end());
	return f;
}

// ---------------------------------------------------------------------------
// Fixture.
// ---------------------------------------------------------------------------

class TgaLoaderTest : public ::testing::Test
{
protected:
	void SetUp() override
	{
		FileManFake::Reset();
		img = static_cast<image_type*>(calloc(1, sizeof(image_type)));
	}

	void TearDown() override
	{
		// A load that failed after a partial allocation already freed the
		// buffer inside impTGA (freeEnd path) and left the union pointer
		// dangling; such tests null it out before returning, so freeing here
		// is always safe.
		if (img != nullptr)
		{
			if (img->pImageData != nullptr)
			{
				MemFree(img->pImageData);
			}
			free(img);
			img = nullptr;
		}
		FileManFake::Reset();
	}

	// Description: load a registered TGA under `name` with given contents mask.
	// Inputs:      name - registry key; fContents - loader content flags.
	// Outputs:     loader return value.
	BOOLEAN LoadRegistered(std::string const& name, UINT16 fContents = IMAGE_BITMAPDATA)
	{
		memcpy(img->ImageFile, name.c_str(), name.size() + 1);
		return LoadTGAFileToImage(img, fContents);
	}

	image_type* img = nullptr;
};

// ---------------------------------------------------------------------------
// Dispatch and error paths.
// ---------------------------------------------------------------------------

TEST_F(TgaLoaderTest, MissingFileReturnsFalse)
{
	memcpy(img->ImageFile, "no-such-file.tga", 15);
	EXPECT_FALSE(LoadTGAFileToImage(img, IMAGE_BITMAPDATA));
}

TEST_F(TgaLoaderTest, TruncatedPreambleReturnsFalse)
{
	FileManFake::Register("trunc.tga", { 0x00, 0x00 }); // only 2 of 3 header bytes
	EXPECT_FALSE(LoadRegistered("trunc.tga"));
}

TEST_F(TgaLoaderTest, UnknownTypeReturnsFalseAndTouchesNothing)
{
	FileManFake::Register("weird.tga", BuildTga(0, 7, 1, 1, 24, {}));
	EXPECT_FALSE(LoadRegistered("weird.tga"));
	EXPECT_EQ(img->usWidth, 0);
 EXPECT_EQ(img->pImageData, nullptr);
}

TEST_F(TgaLoaderTest, ColormapImageTypesAreUnsupported)
{
	// Types 1 and 9 (uncompressed / RLE colour-map) are declared but stubbed
	// out; pin that they fail rather than pretend success.
	FileManFake::Register("cm1.tga", BuildTga(0, 1, 1, 1, 8, {}));
	EXPECT_FALSE(LoadRegistered("cm1.tga"));
	FileManFake::Register("cm9.tga", BuildTga(0, 9, 1, 1, 8, {}));
	EXPECT_FALSE(LoadRegistered("cm9.tga"));
}

TEST_F(TgaLoaderTest, PixelReadFailureAfterHeaderReturnsFalse)
{
	// Claims 2x2 pixels but supplies only one row: the read must fail cleanly.
	// The loader frees its buffer internally on this path and leaves the
	// union pointer dangling, so clear it to keep the fixture from double-free.
	std::vector<UINT8> pixels(1 * 3, 0x10); // one BGR triple instead of four
	FileManFake::Register("short.tga", BuildTga(0, 2, 2, 2, 24, pixels));
	EXPECT_FALSE(LoadRegistered("short.tga"));
	img->pImageData = nullptr; // freed by impTGA's freeEnd path
}

// ---------------------------------------------------------------------------
// Header geometry and skipping.
// ---------------------------------------------------------------------------

TEST_F(TgaLoaderTest, GeometryIsSetEvenWhenBitmapNotRequested)
{
	std::vector<UINT8> pixels(2 * 1 * 3, 0x30);
	FileManFake::Register("hdr.tga", BuildTga(0, 2, 2, 1, 24, pixels));
	EXPECT_TRUE(LoadRegistered("hdr.tga", 0)); // no IMAGE_BITMAPDATA
	EXPECT_EQ(img->usWidth, 2);
	EXPECT_EQ(img->usHeight, 1);
	EXPECT_EQ(img->ubBitDepth, 24);
	EXPECT_EQ(img->fFlags & IMAGE_BITMAPDATA, 0);
}

TEST_F(TgaLoaderTest, IdLengthBytesAreSkippedBeforePixels)
{
	// 4 id bytes of junk must not bleed into pixel decode.
	std::vector<UINT8> pixels = { 10, 20, 30 };
	FileManFake::Register("idlen.tga", BuildTga(4, 2, 1, 1, 24, pixels));
	EXPECT_TRUE(LoadRegistered("idlen.tga"));
	std::vector<UINT8> got(3, 0);
	memcpy(got.data(), img->p8BPPData, 3);
	EXPECT_EQ(got, std::vector<UINT8>({ 30, 20, 10 })); // swapped to RGB
}

TEST_F(TgaLoaderTest, ColourMapBlockIsSkippedWhenFlagSet)
{
	// colMap set + colMapLength 1 -> loader seeks (pixelSize/8) bytes past it.
	std::vector<UINT8> pixels = { 1, 2, 3 };
	FileManFake::Register("colmap.tga", BuildTga(0, 2, 1, 1, 24, pixels, /*colMap=*/1));
	EXPECT_TRUE(LoadRegistered("colmap.tga"));
	std::vector<UINT8> got(3, 0);
	memcpy(got.data(), img->p8BPPData, 3);
	EXPECT_EQ(got, std::vector<UINT8>({ 3, 2, 1 }));
}

// ---------------------------------------------------------------------------
// 24bpp pixel decode: BGR -> RGB swap and bottom-up storage.
// ---------------------------------------------------------------------------

TEST_F(TgaLoaderTest, BgrTriplesBecomeRgb)
{
	// File order pixel0 = (B=10,G=20,R=30), pixel1 = (B=50,G=100,R=200).
	std::vector<UINT8> pixels = { 10, 20, 30, 50, 100, 200 };
	FileManFake::Register("swap.tga", BuildTga(0, 2, 2, 1, 24, pixels));
	EXPECT_TRUE(LoadRegistered("swap.tga"));
	EXPECT_EQ(img->fFlags & IMAGE_BITMAPDATA, IMAGE_BITMAPDATA);
	std::vector<UINT8> got(6, 0);
	memcpy(got.data(), img->p8BPPData, 6);
	std::vector<UINT8> expected = { 30, 20, 10, 200, 100, 50 };
	EXPECT_EQ(got, expected);
}

TEST_F(TgaLoaderTest, RowsAreStoredBottomRowFirst)
{
	// 1x2: file row0 = red, row1 = green. SGP wants the bottom row first,
	// so the buffer must start with the green triple.
	std::vector<UINT8> pixels = { 0, 0, 255, 0, 255, 0 };
	FileManFake::Register("flip.tga", BuildTga(0, 2, 1, 2, 24, pixels));
	EXPECT_TRUE(LoadRegistered("flip.tga"));
	std::vector<UINT8> got(6, 0);
	memcpy(got.data(), img->p8BPPData, 6);
	std::vector<UINT8> expected = { 0, 255, 0, 255, 0, 0 };
	EXPECT_EQ(got, expected);
}

TEST_F(TgaLoaderTest, AllocatesExactlyWidthTimesHeightTimesThree)
{
	// Single pixel: any off-by-one in the allocation arithmetic would show up
	// here when the decode writes the third byte.
	std::vector<UINT8> pixels = { 111, 222, 133 };
	FileManFake::Register("px1.tga", BuildTga(0, 2, 1, 1, 24, pixels));
	EXPECT_TRUE(LoadRegistered("px1.tga"));
	std::vector<UINT8> got(3, 0);
	memcpy(got.data(), img->p8BPPData, 3);
	EXPECT_EQ(got, std::vector<UINT8>({ 133, 222, 111 }));
}

// ---------------------------------------------------------------------------
// 16bpp pixel decode (raw, unconverted) and buffer sizing.
// ---------------------------------------------------------------------------

TEST_F(TgaLoaderTest, SixteenBppRowsFlipWithoutConversion)
{
	// 1x2, exact-fit buffer of width*height*2 bytes. Rows are read top-down
	// from the end of the buffer, so buffer = [file row1, file row0], raw.
	// p16BPPData/p8BPPData union members alias, so reading via either is fine.
	std::vector<UINT8> pixels = { 0x34, 0x12, 0xCD, 0xAB }; // row0: 0x1234, row1: 0xABCD
	FileManFake::Register("raw16.tga", BuildTga(0, 2, 1, 2, 16, pixels));
	EXPECT_TRUE(LoadRegistered("raw16.tga"));
	EXPECT_EQ(img->fFlags & IMAGE_BITMAPDATA, IMAGE_BITMAPDATA);
	EXPECT_EQ(img->p16BPPData[0], 0xABCD); // last file row lands first
	EXPECT_EQ(img->p16BPPData[1], 0x1234);
}