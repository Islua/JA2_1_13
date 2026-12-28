// Tests for sgp/STCI.cpp — the ST(C)I loader behind LoadSTCIFileToImage:
// 64-byte header dispatch (RGB vs indexed vs unknown flags), indexed palette
// conversion, ETRLE subimage-structure loading, app-data sections, truncation
// handling, IsSTCIETRLEFile probing, and the 565-bit RGB distribution
// mismatch routing inside STCILoadRGB.
//
// File access goes through the shared in-memory FileMan fake (FileManStub),
// so synthetic STCI files can be built byte-for-byte. The 16bpp hardware
// masks (gusRedMask/...) and the ConvertRGBDistribution565To* converters
// live in himage.cpp/video.cpp in the game; this translation unit supplies
// stubs that record which converter the loader picked.
// ---------------------------------------------------------------------------

#include <gtest/gtest.h>

#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

#include "FileManStub.h"
#include "types.h"
#include "himage.h"
#include "imgfmt.h" // STCI format defines (header layout, flag bits)
#include "STCI.h"   // LoadSTCIFileToImage / IsSTCIETRLEFile prototypes (needs HIMAGE from himage.h)

// ---------------------------------------------------------------------------
// Stubs for the hardware pixel format + converters (real home: himage.cpp).
// ---------------------------------------------------------------------------
UINT16 gusAlphaMask = 0;
UINT16 gusRedMask = 0;
UINT16 gusGreenMask = 0;
UINT16 gusBlueMask = 0;

namespace
{
	// Which ConvertRGBDistribution565To* stub ran last (0 = none).
	enum ConverterId
	{
		ConvNone = 0,
		Conv555,
		Conv655,
		Conv556,
		ConvAny,
	};
	int g_lastConverter = ConvNone;
	UINT32 g_lastConverterPixels = 0;
}

// Description: reset converter bookkeeping and the hardware masks to a
//   neutral 565 layout; call from the fixture before every test.
// Inputs/Outputs: none (global side effect).
static void ResetPixelFormat()
{
	gusAlphaMask = 0;
	gusRedMask = 0xF800;   // 5 bits
	gusGreenMask = 0x7E0;  // 6 bits
	gusBlueMask = 0x1F;    // 5 bits
	g_lastConverter = ConvNone;
	g_lastConverterPixels = 0;
}

extern "C"
{
	void ConvertRGBDistribution565To555(UINT16*, UINT32 uiNumberOfPixels)
	{
		g_lastConverter = Conv555;
		g_lastConverterPixels = uiNumberOfPixels;
	}
	void ConvertRGBDistribution565To655(UINT16*, UINT32 uiNumberOfPixels)
	{
		g_lastConverter = Conv655;
		g_lastConverterPixels = uiNumberOfPixels;
	}
	void ConvertRGBDistribution565To556(UINT16*, UINT32 uiNumberOfPixels)
	{
		g_lastConverter = Conv556;
		g_lastConverterPixels = uiNumberOfPixels;
	}
	void ConvertRGBDistribution565ToAny(UINT16*, UINT32 uiNumberOfPixels)
	{
		g_lastConverter = ConvAny;
		g_lastConverterPixels = uiNumberOfPixels;
	}
}

// ---------------------------------------------------------------------------
// STCI file builder helpers.
//
// The on-disk header is the 64 bytes the loader reads into STCIHeader; the
// struct grows past 64 bytes through padding + trailing cUnused, so the file
// is serialized field-by-field at the offsets pinned by the layout test below.
// ---------------------------------------------------------------------------

static void PutU16(std::vector<UINT8>& dst, size_t offset, UINT16 value)
{
	dst[offset] = static_cast<UINT8>(value & 0xFF);
	dst[offset + 1] = static_cast<UINT8>((value >> 8) & 0xFF);
}

static void PutU32(std::vector<UINT8>& dst, size_t offset, UINT32 value)
{
	for (int i = 0; i < 4; ++i)
	{
		dst[offset + i] = static_cast<UINT8>((value >> (8 * i)) & 0xFF);
	}
}

struct StciFileSpec
{
	UINT32 storedSize = 0;              // bytes of (possibly zlib) image payload
	UINT32 flags = STCI_INDEXED;        // STCI_RGB | STCI_INDEXED | STCI_ZLIB... | STCI_ETRLE...
	UINT16 width = 1;
	UINT16 height = 1;
	UINT8 depth = 8;
	// RGB-variant header fields (union with the indexed ones):
	UINT32 redMask = 0;
	UINT32 greenMask = 0;
	UINT32 blueMask = 0;
	// Indexed-variant header fields:
	UINT32 colours = 0;                 // must be 256 when the palette is read
	UINT16 subImages = 0;               // ETRLE subimage count
	// Shared tail:
	UINT32 appDataSize = 0;
};

// Description: serialize the 64-byte STCI header for `spec`.
// Inputs:      spec - field values.
// Outputs:     64 raw bytes, ID string "STCI" and uiOriginalSize = 0.
static std::vector<UINT8> BuildStciHeader(StciFileSpec const& spec)
{
	std::vector<UINT8> hdr(64, 0);
	hdr[0] = 'S'; hdr[1] = 'T'; hdr[2] = 'C'; hdr[3] = 'I';
	PutU32(hdr, 4, 0);                  // uiOriginalSize (unused by the loader)
	PutU32(hdr, 8, spec.storedSize);    // uiStoredSize
	PutU32(hdr, 12, 0);                 // uiTransparentValue
	PutU32(hdr, 16, spec.flags);        // fFlags
	PutU16(hdr, 20, spec.height);       // usHeight
	PutU16(hdr, 22, spec.width);        // usWidth
	// Union at offset 24: RGB masks / indexed colour bookkeeping.
	PutU32(hdr, 24, spec.redMask);
	PutU32(hdr, 28, spec.greenMask);
	PutU32(hdr, 32, spec.blueMask);
	PutU32(hdr, 36, 0);                 // uiAlphaMask / (indexed: unused)
	if (spec.flags & STCI_INDEXED)
	{
		// Indexed layout: uiNumberOfColours@24, usNumberOfSubImages@28.
		PutU32(hdr, 24, spec.colours);
		PutU16(hdr, 28, spec.subImages);
	}
	hdr[44] = spec.depth;               // ubDepth
	PutU32(hdr, 48, spec.appDataSize);  // uiAppDataSize
	return hdr;
}

// Description: register a header-only STCI file (no payload) in the fake FS.
// Inputs:      name - registry key; spec - header fields.
// Outputs:     name via reference.
static std::string RegisterStciFile(std::string const& name, StciFileSpec const& spec,
                                    std::vector<UINT8> const& payload = {})
{
	std::vector<UINT8> file = BuildStciHeader(spec);
	file.insert(file.end(), payload.begin(), payload.end());
	FileManFake::Register(name, file);
	return name;
}

// Description: open an image_type rooted at `name` with everything zeroed.
// Inputs:      name - registered STCI file name.
// Outputs:     value-ready image_type for LoadSTCIFileToImage.
static image_type MakeImage(std::string const& name)
{
	image_type img = {};
	strncpy(img.ImageFile, name.c_str(), sizeof(img.ImageFile) - 1);
	return img;
}

// Frees everything a successful indexed load may have allocated.
static void FreeImage(image_type& img)
{
	free(img.pPalette);
	free(img.pImageData);
	free(img.pETRLEObject);
	free(img.pAppData);
	img = {};
}

// ---------------------------------------------------------------------------
// Header layout pinning.
// ---------------------------------------------------------------------------

TEST(StciHeaderLayout, FieldOffsetsMatchWhatTheLoaderReads)
{
	// The loader reads 64 bytes into STCIHeader; every field the loader
	// interprets must live inside those 64 bytes at these offsets.
	EXPECT_EQ(STCI_HEADER_SIZE, 64);
	EXPECT_EQ(offsetof(STCIHeader, cID), 0u);
	EXPECT_EQ(offsetof(STCIHeader, uiStoredSize), 8u);
	EXPECT_EQ(offsetof(STCIHeader, fFlags), 16u);
	EXPECT_EQ(offsetof(STCIHeader, usHeight), 20u);
	EXPECT_EQ(offsetof(STCIHeader, usWidth), 22u);
	EXPECT_EQ(offsetof(STCIHeader, Indexed), 24u);
	EXPECT_EQ(offsetof(STCIHeader, Indexed.uiNumberOfColours), 24u);
	EXPECT_EQ(offsetof(STCIHeader, Indexed.usNumberOfSubImages), 28u);
	EXPECT_EQ(offsetof(STCIHeader, ubDepth), 44u);
	EXPECT_EQ(offsetof(STCIHeader, uiAppDataSize), 48u);
	// All interpreted fields fit in the 64 bytes actually read:
	EXPECT_LE(offsetof(STCIHeader, uiAppDataSize) + sizeof(UINT32), 64u);
	EXPECT_EQ(sizeof(STCIPaletteElement), STCI_PALETTE_ELEMENT_SIZE);
	EXPECT_EQ(STCI_8BIT_PALETTE_SIZE, 256u * STCI_PALETTE_ELEMENT_SIZE);
	EXPECT_EQ(sizeof(ETRLEObject), STCI_SUBIMAGE_SIZE);
}

// ---------------------------------------------------------------------------
// LoadSTCIFileToImage — header dispatch
// ---------------------------------------------------------------------------

TEST(StciLoaderTest, MissingFileReturnsFalse)
{
	image_type img = MakeImage("does-not-exist.sti");
	EXPECT_FALSE(LoadSTCIFileToImage(&img, IMAGE_ALLIMAGEDATA));
	EXPECT_EQ(img.pImageData, nullptr);
}

TEST(StciLoaderTest, RejectsWrongIdString)
{
	std::vector<UINT8> file(64, 0);
	memcpy(file.data(), "XXXX", 4);
	FileManFake::Register("badid.sti", file);
	image_type img = MakeImage("badid.sti");
	EXPECT_FALSE(LoadSTCIFileToImage(&img, IMAGE_ALLIMAGEDATA));
}

TEST(StciLoaderTest, TruncatedHeaderFails)
{
	// Fewer than 64 bytes: the header read comes up short.
	std::vector<UINT8> file(32, 0);
	memcpy(file.data(), "STCI", 4);
	FileManFake::Register("short.sti", file);
	image_type img = MakeImage("short.sti");
	EXPECT_FALSE(LoadSTCIFileToImage(&img, IMAGE_ALLIMAGEDATA));
}

TEST(StciLoaderTest, UnknownDataOrganizationReturnsFalse)
{
	// Neither STCI_RGB nor STCI_INDEXED set: unsupported organization.
	StciFileSpec spec;
	spec.flags = 0;
	RegisterStciFile("noflags.sti", spec);
	image_type img = MakeImage("noflags.sti");
	EXPECT_FALSE(LoadSTCIFileToImage(&img, IMAGE_ALLIMAGEDATA));
}

// ---------------------------------------------------------------------------
// LoadSTCIFileToImage — RGB variant
// ---------------------------------------------------------------------------

TEST(StciRgbTest, BitmapDataLoadsPixelsAndGeometry)
{
	StciFileSpec spec;
	spec.flags = STCI_RGB;
	spec.depth = 8;
	spec.width = 3;
	spec.height = 2;
	spec.storedSize = 6;
	std::vector<UINT8> pixels = {1, 2, 3, 4, 5, 6};
	RegisterStciFile("rgb8.sti", spec, pixels);

	image_type img = MakeImage("rgb8.sti");
	EXPECT_TRUE(LoadSTCIFileToImage(&img, IMAGE_BITMAPDATA));
	EXPECT_EQ(img.usWidth, 3);
	EXPECT_EQ(img.usHeight, 2);
	EXPECT_EQ(img.ubBitDepth, 8);
	EXPECT_EQ(img.fFlags & IMAGE_BITMAPDATA, IMAGE_BITMAPDATA);
	ASSERT_NE(img.pImageData, nullptr);
	std::vector<UINT8> actual(img.p8BPPData, img.p8BPPData + 6);
	EXPECT_EQ(actual, pixels);
	free(img.pImageData);
}

TEST(StciRgbTest, PaletteRequestsSucceedWithoutLoadingAnything)
{
	// Pinned current behaviour: STCILoadRGB's palette-rejection guard is
	// unreachable — it asks for IMAGE_PALETTE set AND IMAGE_ALLIMAGEDATA
	// clear, but IMAGE_ALLIMAGEDATA (0xC) contains IMAGE_PALETTE (0x4), so
	// the clauses contradict. A palette request on an RGB file therefore
	// falls through the (bitmap-only) body and "succeeds" loading nothing.
	StciFileSpec spec;
	spec.flags = STCI_RGB;
	RegisterStciFile("rgbpal.sti", spec, {0, 0});

	image_type img = MakeImage("rgbpal.sti");
	EXPECT_TRUE(LoadSTCIFileToImage(&img, IMAGE_PALETTE));
	EXPECT_EQ(img.pImageData, nullptr);
	EXPECT_EQ(img.fFlags & (IMAGE_BITMAPDATA | IMAGE_PALETTE), 0);
}

TEST(StciRgbTest, TruncatedBitmapPayloadFails)
{
	StciFileSpec spec;
	spec.flags = STCI_RGB;
	spec.depth = 16;
	spec.storedSize = 100; // more than the file provides
	RegisterStciFile("rgbsmall.sti", spec, {7, 7});
	image_type img = MakeImage("rgbsmall.sti");
	EXPECT_FALSE(LoadSTCIFileToImage(&img, IMAGE_BITMAPDATA));
}

TEST(StciRgbTest, SixteenBppMatchingMasksSkipConversion)
{
	// The fixture's default hardware masks are 565; a file declaring the
	// same layout must not invoke any converter.
	StciFileSpec spec;
	spec.flags = STCI_RGB;
	spec.depth = 16;
	spec.width = 2;
	spec.height = 1;
	spec.storedSize = 4;
	spec.redMask = 0xF800;
	spec.greenMask = 0x07E0;
	spec.blueMask = 0x001F;
	RegisterStciFile("rgbmatch.sti", spec, {0, 0, 0, 0});

	ResetPixelFormat();
	image_type img = MakeImage("rgbmatch.sti");
	EXPECT_TRUE(LoadSTCIFileToImage(&img, IMAGE_BITMAPDATA));
	EXPECT_EQ(g_lastConverter, ConvNone);
	free(img.pImageData);
}

TEST(StciRgbTest, MismatchedMasksRoute565To555)
{
	StciFileSpec spec;
	spec.flags = STCI_RGB;
	spec.depth = 16;
	spec.width = 4;
	spec.height = 2;
	spec.storedSize = 16;
	spec.redMask = 0xF800;
	spec.greenMask = 0x07E0;
	spec.blueMask = 0x001F;
	RegisterStciFile("rgb555.sti", spec, std::vector<UINT8>(16, 0));

	// Hardware wants 555: red 0x7C00 > green 0x03E0 > blue 0x001F.
	ResetPixelFormat();
	gusRedMask = 0x7C00;
	gusGreenMask = 0x03E0;
	g_lastConverter = ConvNone;
	image_type img = MakeImage("rgb555.sti");
	EXPECT_TRUE(LoadSTCIFileToImage(&img, IMAGE_BITMAPDATA));
	EXPECT_EQ(g_lastConverter, Conv555);
	EXPECT_EQ(g_lastConverterPixels, 8u); // width * height
	free(img.pImageData);
}

TEST(StciRgbTest, MismatchedMasksRoute565To655)
{
	StciFileSpec spec;
	spec.flags = STCI_RGB;
	spec.depth = 16;
	spec.storedSize = 2;
	RegisterStciFile("rgb655.sti", spec, {0, 0});

	ResetPixelFormat();
	gusRedMask = 0xFC00;
	gusGreenMask = 0x03E0;
	gusBlueMask = 0x001F;
	g_lastConverter = ConvNone;
	image_type img = MakeImage("rgb655.sti");
	EXPECT_TRUE(LoadSTCIFileToImage(&img, IMAGE_BITMAPDATA));
	EXPECT_EQ(g_lastConverter, Conv655);
	free(img.pImageData);
}

TEST(StciRgbTest, MismatchedMasksRoute565To556)
{
	StciFileSpec spec;
	spec.flags = STCI_RGB;
	spec.depth = 16;
	spec.storedSize = 2;
	RegisterStciFile("rgb556.sti", spec, {0, 0});

	ResetPixelFormat();
	gusRedMask = 0xF800;
	gusGreenMask = 0x07C0;
	gusBlueMask = 0x003F;
	g_lastConverter = ConvNone;
	image_type img = MakeImage("rgb556.sti");
	EXPECT_TRUE(LoadSTCIFileToImage(&img, IMAGE_BITMAPDATA));
	EXPECT_EQ(g_lastConverter, Conv556);
	free(img.pImageData);
}

TEST(StciRgbTest, NonDescendingHardwareOrderTakesTheLongRoute)
{
	// BGR-style hardware (red below green below blue) fails the R>G>B
	// ordering check and must go through ConvertRGBDistribution565ToAny,
	// regardless of any specific mask pattern.
	StciFileSpec spec;
	spec.flags = STCI_RGB;
	spec.depth = 16;
	spec.storedSize = 2;
	RegisterStciFile("rgbbgr.sti", spec, {0, 0});

	ResetPixelFormat();
	gusRedMask = 0x001F;
	gusGreenMask = 0x07E0;
	gusBlueMask = 0xF800;
	g_lastConverter = ConvNone;
	image_type img = MakeImage("rgbbgr.sti");
	EXPECT_TRUE(LoadSTCIFileToImage(&img, IMAGE_BITMAPDATA));
	EXPECT_EQ(g_lastConverter, ConvAny);
	free(img.pImageData);
}

TEST(StciRgbTest, ZlibFlagSurvivesIntoImageFlags)
{
	StciFileSpec spec;
	spec.flags = STCI_RGB | STCI_ZLIB_COMPRESSED;
	spec.depth = 8;
	spec.storedSize = 4;
	RegisterStciFile("rgbz.sti", spec, std::vector<UINT8>(4, 0xAB));

	ResetPixelFormat();
	image_type img = MakeImage("rgbz.sti");
	EXPECT_TRUE(LoadSTCIFileToImage(&img, IMAGE_BITMAPDATA));
	EXPECT_EQ(img.fFlags & IMAGE_COMPRESSED, IMAGE_COMPRESSED);
	free(img.pImageData);
}

// ---------------------------------------------------------------------------
// LoadSTCIFileToImage — indexed variant
// ---------------------------------------------------------------------------

TEST(StciIndexedTest, PaletteIsConvertedTo256Entries)
{
	StciFileSpec spec;
	spec.flags = STCI_INDEXED;
	spec.colours = 256;
	std::vector<UINT8> palette(768, 0x11);
	// Entry 0: RGB (10, 20, 30); entry 255: (200, 100, 50).
	palette[0] = 10; palette[1] = 20; palette[2] = 30;
	palette[765] = 200; palette[766] = 100; palette[767] = 50;
	RegisterStciFile("pal.sti", spec, palette);

	image_type img = MakeImage("pal.sti");
	EXPECT_TRUE(LoadSTCIFileToImage(&img, IMAGE_PALETTE));
	ASSERT_NE(img.pPalette, nullptr);
	EXPECT_EQ(img.fFlags & IMAGE_PALETTE, IMAGE_PALETTE);
	EXPECT_EQ(img.pPalette[0].peRed, 10);
	EXPECT_EQ(img.pPalette[0].peGreen, 20);
	EXPECT_EQ(img.pPalette[0].peBlue, 30);
	EXPECT_EQ(img.pPalette[255].peRed, 200);
	EXPECT_EQ(img.pPalette[255].peGreen, 100);
	EXPECT_EQ(img.pPalette[255].peBlue, 50);
	EXPECT_EQ(img.pPalette[0].peFlags, 0);
	free(img.pPalette);
}

TEST(StciIndexedTest, PaletteWithBadColourCountIsRejected)
{
	StciFileSpec spec;
	spec.flags = STCI_INDEXED;
	spec.colours = 64; // loader demands exactly 256 for indexed palettes
	RegisterStciFile("badpal.sti", spec, std::vector<UINT8>(768, 0));
	image_type img = MakeImage("badpal.sti");
	EXPECT_FALSE(LoadSTCIFileToImage(&img, IMAGE_PALETTE));
}

TEST(StciIndexedTest, TruncatedPaletteFails)
{
	StciFileSpec spec;
	spec.flags = STCI_INDEXED;
	spec.colours = 256;
	RegisterStciFile("shortpal.sti", spec, std::vector<UINT8>(700, 0));
	image_type img = MakeImage("shortpal.sti");
	EXPECT_FALSE(LoadSTCIFileToImage(&img, IMAGE_PALETTE));
}

TEST(StciIndexedTest, BitmapOnlySeeksPastPaletteThenReadsPixels)
{
	// No IMAGE_PALETTE flag: the loader must skip colours*3 bytes of palette
	// data by seeking, then read exactly uiStoredSize pixel bytes.
	StciFileSpec spec;
	spec.flags = STCI_INDEXED;
	spec.colours = 256;
	spec.width = 2;
	spec.height = 1;
	spec.storedSize = 3;
	std::vector<UINT8> payload(768, 0xEE); // skipped palette region
	payload.insert(payload.end(), {0xAA, 0xBB, 0xCC});
	RegisterStciFile("idxbmp.sti", spec, payload);

	image_type img = MakeImage("idxbmp.sti");
	EXPECT_TRUE(LoadSTCIFileToImage(&img, IMAGE_BITMAPDATA));
	EXPECT_EQ(img.fFlags & IMAGE_BITMAPDATA, IMAGE_BITMAPDATA);
	EXPECT_EQ(img.fFlags & IMAGE_PALETTE, 0); // palette was never loaded
	ASSERT_NE(img.pImageData, nullptr);
	std::vector<UINT8> actual(img.p8BPPData, img.p8BPPData + 3);
	EXPECT_EQ(actual, std::vector<UINT8>({0xAA, 0xBB, 0xCC}));
	EXPECT_EQ(g_lastConverter, ConvNone); // indexed data never converts RGB
	free(img.pImageData);
}

TEST(StciIndexedTest, EtrleFlagsLoadSubimageStructuresAndStoredSize)
{
	// Palette + ETRLE subimage structures + pixel data in one file.
	StciFileSpec spec;
	spec.flags = STCI_INDEXED | STCI_ETRLE_COMPRESSED;
	spec.colours = 256;
	spec.subImages = 3;
	spec.storedSize = 10;
	std::vector<UINT8> payload(768, 0);            // palette
	for (int i = 0; i < 3; ++i)                    // three 16-byte subimages
	{
		size_t at = payload.size();
		payload.resize(at + 16);                   // room for one subimage struct
		PutU32(payload, at, static_cast<UINT32>(100 + i)); // uiDataOffset
		PutU32(payload, at + 4, static_cast<UINT32>(i + 1)); // uiDataLength
		// offsets/geometry fields past this stay zero
	}
	payload.insert(payload.end(), 10, 0x5A);       // zipped pixel data
	RegisterStciFile("etrle.sti", spec, payload);

	image_type img = MakeImage("etrle.sti");
	EXPECT_TRUE(LoadSTCIFileToImage(&img, IMAGE_ALLIMAGEDATA));
	EXPECT_EQ(img.pPalette ? img.pPalette[0].peRed : 0, 0);
	ASSERT_NE(img.pETRLEObject, nullptr);
	EXPECT_EQ(img.usNumberOfObjects, 3);
	EXPECT_EQ(img.pETRLEObject[0].uiDataOffset, 100u);
	EXPECT_EQ(img.pETRLEObject[1].uiDataLength, 2u);
	EXPECT_EQ(img.pETRLEObject[2].uiDataOffset, 102u);
	EXPECT_EQ(img.uiSizePixData, 10u);
	EXPECT_EQ(img.fFlags & IMAGE_TRLECOMPRESSED, IMAGE_TRLECOMPRESSED);
	EXPECT_EQ(img.fFlags & IMAGE_BITMAPDATA, IMAGE_BITMAPDATA);
	ASSERT_NE(img.pImageData, nullptr);
	std::vector<UINT8> actual(img.p8BPPData, img.p8BPPData + 10);
	EXPECT_EQ(actual, std::vector<UINT8>(10, 0x5A));
	FreeImage(img);
}

TEST(StciIndexedTest, TruncatedSubimageStructuresFail)
{
	StciFileSpec spec;
	spec.flags = STCI_INDEXED | STCI_ETRLE_COMPRESSED;
	spec.colours = 256;
	spec.subImages = 2;              // wants 32 bytes of structures
	spec.storedSize = 1;
	std::vector<UINT8> payload(768 + 10, 0); // palette + short structure area
	RegisterStciFile("shortetr.sti", spec, payload);
	image_type img = MakeImage("shortetr.sti");
	EXPECT_FALSE(LoadSTCIFileToImage(&img, IMAGE_ALLIMAGEDATA));
}

TEST(StciIndexedTest, AppDataOnlySeeksPastPaletteAndImageData)
{
	// IMAGE_APPDATA path: skip colours*3 palette bytes, then uiStoredSize
	// image bytes by seeking, then read the app-data tail.
	StciFileSpec spec;
	spec.flags = STCI_INDEXED;
	spec.colours = 256;
	spec.storedSize = 10;
	spec.appDataSize = 4;
	std::vector<UINT8> payload(768 + 10, 0);
	payload.insert(payload.end(), {1, 2, 3, 4});
	RegisterStciFile("app.sti", spec, payload);

	image_type img = MakeImage("app.sti");
	EXPECT_TRUE(LoadSTCIFileToImage(&img, IMAGE_APPDATA));
	EXPECT_EQ(img.fFlags & IMAGE_APPDATA, IMAGE_APPDATA);
	EXPECT_EQ(img.uiAppDataSize, 4u);
	ASSERT_NE(img.pAppData, nullptr);
	std::vector<UINT8> actual(img.pAppData, img.pAppData + 4);
	EXPECT_EQ(actual, std::vector<UINT8>({1, 2, 3, 4}));
	free(img.pAppData);
}

TEST(StciIndexedTest, TruncatedAppDataFails)
{
	StciFileSpec spec;
	spec.flags = STCI_INDEXED;
	spec.colours = 256;
	spec.storedSize = 2;
	spec.appDataSize = 8; // more than provided
	std::vector<UINT8> payload(768 + 2, 0);
	payload.insert(payload.end(), {1, 2});
	RegisterStciFile("shortapp.sti", spec, payload);
	image_type img = MakeImage("app2.sti");
	EXPECT_FALSE(LoadSTCIFileToImage(&img, IMAGE_APPDATA));
}

TEST(StciIndexedTest, ZeroAppDataSizeLeavesAppDataNull)
{
	StciFileSpec spec;
	spec.flags = STCI_INDEXED;
	spec.colours = 256;
	RegisterStciFile("noapp.sti", spec, std::vector<UINT8>(768, 0));

	image_type img = MakeImage("noapp.sti");
	EXPECT_TRUE(LoadSTCIFileToImage(&img, IMAGE_APPDATA));
	EXPECT_EQ(img.pAppData, nullptr);
	EXPECT_EQ(img.uiAppDataSize, 0u);
}

// ---------------------------------------------------------------------------
// LoadImageData dispatches STCI through CreateImage in the game; here the
// loader contract under test is IsSTCIETRLEFile's header probe.
// ---------------------------------------------------------------------------

TEST(StciEtrleProbeTest, DetectsEtrleCompressedFiles)
{
	StciFileSpec spec;
	spec.flags = STCI_INDEXED | STCI_ETRLE_COMPRESSED;
	RegisterStciFile("probe1.sti", spec);
	EXPECT_TRUE(IsSTCIETRLEFile(const_cast<CHAR8*>("probe1.sti")));
}

TEST(StciEtrleProbeTest, UncompressedIndexedFileIsNotEtrle)
{
	StciFileSpec spec;
	spec.flags = STCI_INDEXED;
	RegisterStciFile("probe2.sti", spec);
	EXPECT_FALSE(IsSTCIETRLEFile(const_cast<CHAR8*>("probe2.sti")));
}

TEST(StciEtrleProbeTest, WrongIdStringIsRejected)
{
	std::vector<UINT8> file(64, 0);
	memcpy(file.data(), "XXXX", 4);
	FileManFake::Register("probe3.sti", file);
	EXPECT_FALSE(IsSTCIETRLEFile(const_cast<CHAR8*>("probe3.sti")));
}

TEST(StciEtrleProbeTest, MissingFileIsRejected)
{
	EXPECT_FALSE(IsSTCIETRLEFile(const_cast<CHAR8*>("probe-missing.sti")));
}