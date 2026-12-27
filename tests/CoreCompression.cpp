// Core-game tests: sgp compression layer (sgp/Compression.cpp).
//
// This is the zlib wrapper the engine uses for zlib-compressed STCI payload
// data; it is one of the first "pure logic" units made testable by the
// ja2_core_tests harness (see core_stubs.cpp for the linked stubs).
#include "Compression.h"

#include <gtest/gtest.h>

#include <random>
#include <string>
#include <vector>

namespace {

// Description: drain the Compression API the way engine callers use it
//   (init, single Compress call, fini). Output via reference because gtest
//   forbids ASSERT_* in non-void functions.
// Inputs:      data - uncompressed bytes
// Outputs:     out  - compressed bytes; fails the test if init returns null
void CompressAll(const std::vector<BYTE>& data, std::vector<BYTE>& out)
{
	const PTR handle = CompressInit(const_cast<BYTE*>(data.data()), static_cast<UINT32>(data.size()));
	ASSERT_NE(handle, nullptr);

	out.assign(CompressedBufferSize(static_cast<UINT32>(data.size())), 0);
	const UINT32 written = Compress(handle, out.data(), static_cast<UINT32>(out.size()));
	CompressFini(handle);

	out.resize(written);
}

// Description: decompress a whole stream in one pass (init, pump until the
//   output is full or the stream ends, fini).
// Inputs:      data         - compressed bytes
//              expectedSize - decompressed size in bytes
// Outputs:     out - decompressed bytes actually produced; fails the test
//              if init returns null
void DecompressAll(const std::vector<BYTE>& data, UINT32 expectedSize, std::vector<BYTE>& out)
{
	const PTR handle = DecompressInit(const_cast<BYTE*>(data.data()), static_cast<UINT32>(data.size()));
	ASSERT_NE(handle, nullptr);

	out.assign(expectedSize, 0);
	UINT32 total = 0;
	while (total < expectedSize)
	{
		const UINT32 written = Decompress(handle, out.data() + total, expectedSize - total);
		if (written == 0)
		{
			break;
		}
		total += written;
	}
	DecompressFini(handle);

	out.resize(total);
}

// Description: build highly repetitive test data (compresses well).
// Inputs:      size - desired length in bytes
// Outputs:     vector of pattern bytes
std::vector<BYTE> MakeCompressible(size_t size)
{
	std::vector<BYTE> data(size);
	for (size_t i = 0; i < size; ++i)
	{
		data[i] = static_cast<BYTE>((i / 97) & 0xFF); // repetitive pattern
	}
	return data;
}

// Description: build deterministic pseudo-random (incompressible) test data.
// Inputs:      size - desired length in bytes; seed - PRNG seed
// Outputs:     vector of random bytes
std::vector<BYTE> MakeRandom(size_t size, unsigned seed = 12345)
{
	std::vector<BYTE> data(size);
	std::mt19937 rng(seed);
	for (auto& byte : data)
	{
		byte = static_cast<BYTE>(rng() & 0xFF);
	}
	return data;
}

TEST(Compression, RoundTripCompressible)
{
	const auto original = MakeCompressible(64 * 1024);
	std::vector<BYTE> compressed;
	CompressAll(original, compressed);
	ASSERT_LT(compressed.size(), original.size()) << "pattern data should compress";

	std::vector<BYTE> restored;
	DecompressAll(compressed, static_cast<UINT32>(original.size()), restored);
	EXPECT_EQ(restored, original);
}

TEST(Compression, RoundTripIncompressible)
{
	const auto original = MakeRandom(32 * 1024);
	std::vector<BYTE> compressed;
	CompressAll(original, compressed);

	std::vector<BYTE> restored;
	DecompressAll(compressed, static_cast<UINT32>(original.size()), restored);
	EXPECT_EQ(restored, original);
}

TEST(Compression, CompressedBufferSizeIsWorstCase)
{
	// The documented bound must hold even for incompressible input; the
	// engine sizes destination buffers with it.
	for (size_t size : {size_t(1), size_t(100), size_t(4096), size_t(70000)})
	{
		const auto original = MakeRandom(size);
		std::vector<BYTE> compressed;
		CompressAll(original, compressed);
		EXPECT_LE(compressed.size(), CompressedBufferSize(static_cast<UINT32>(size)))
			<< "size=" << size;
	}
}

TEST(Compression, ChunkedDecompression)
{
	const auto original = MakeCompressible(48 * 1024);
	std::vector<BYTE> compressed;
	CompressAll(original, compressed);

	// Decompress through a tiny window to exercise the resume path.
	const PTR handle = DecompressInit(const_cast<BYTE*>(compressed.data()),
		static_cast<UINT32>(compressed.size()));
	ASSERT_NE(handle, nullptr);

	// Pump through a deliberately tiny window: Decompress() fills what fits
	// and returns the count written; 0 means the stream is exhausted. The
	// engine relies on this resume behavior when the output buffer is sized
	// from the STCI header instead of the true decompressed size.
	std::vector<BYTE> restored;
	restored.reserve(original.size());
	std::vector<BYTE> window(7);
	UINT32 total = Decompress(handle, window.data(), static_cast<UINT32>(window.size()));
	while (total > 0 && restored.size() < original.size())
	{
		restored.insert(restored.end(), window.begin(), window.begin() + total);
		total = Decompress(handle, window.data(), static_cast<UINT32>(window.size()));
	}
	DecompressFini(handle);

	EXPECT_EQ(restored, original);
}

TEST(Compression, EmptyInput)
{
	const std::vector<BYTE> empty;

	const PTR compressHandle = CompressInit(const_cast<BYTE*>(empty.data()), 0);
	ASSERT_NE(compressHandle, nullptr);
	std::vector<BYTE> sink(CompressedBufferSize(0));
	EXPECT_EQ(Compress(compressHandle, sink.data(), static_cast<UINT32>(sink.size())), 0u);
	CompressFini(compressHandle);

	const PTR decompressHandle = DecompressInit(const_cast<BYTE*>(empty.data()), 0);
	ASSERT_NE(decompressHandle, nullptr);
	BYTE byte = 0;
	EXPECT_EQ(Decompress(decompressHandle, &byte, 1), 0u);
	DecompressFini(decompressHandle);
}

TEST(Compression, SingleByte)
{
	const std::vector<BYTE> original = MakeRandom(1);
	std::vector<BYTE> compressed;
	CompressAll(original, compressed);
	std::vector<BYTE> restored;
	DecompressAll(compressed, 1, restored);
	EXPECT_EQ(restored, original);
}

} // namespace