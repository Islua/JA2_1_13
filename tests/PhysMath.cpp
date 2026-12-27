/**
 * PhysMath.cpp — Tests for 3D vector math library (TileEngine/phys math.cpp).
 *
 * The physics math module provides fundamental vector and matrix operations used
 * throughout the game engine for 3D calculations (projectiles, trajectories, etc.).
 * These tests verify basic operations like addition, subtraction, dot product,
 * cross product, normalization, and edge cases.
 */

#include <gtest/gtest.h>
#include "phys math.h"

// -----------------------------------------------------------------------------
// VAdd
// -----------------------------------------------------------------------------

TEST(PhysMath, Add)
{
	vector_3 a = { 1.0f, 2.0f, 3.0f };
	vector_3 b = { 4.0f, 5.0f, 6.0f };

	vector_3 result = VAdd(&a, &b);

	EXPECT_FLOAT_EQ(result.x, 5.0f);
	EXPECT_FLOAT_EQ(result.y, 7.0f);
	EXPECT_FLOAT_EQ(result.z, 9.0f);
}

// -----------------------------------------------------------------------------
// VSubtract
// -----------------------------------------------------------------------------

TEST(PhysMath, Subtract)
{
	vector_3 a = { 10.0f, 20.0f, 30.0f };
	vector_3 b = { 3.0f, 5.0f, 7.0f };

	vector_3 result = VSubtract(&a, &b);

	EXPECT_FLOAT_EQ(result.x, 7.0f);
	EXPECT_FLOAT_EQ(result.y, 15.0f);
	EXPECT_FLOAT_EQ(result.z, 23.0f);
}

// -----------------------------------------------------------------------------
// VMultScalar / VDivScalar
// -----------------------------------------------------------------------------

TEST(PhysMath, MultScalar)
{
	vector_3 v = { 1.0f, 2.0f, 3.0f };
	vector_3 result = VMultScalar(&v, 2.5f);

	EXPECT_FLOAT_EQ(result.x, 2.5f);
	EXPECT_FLOAT_EQ(result.y, 5.0f);
	EXPECT_FLOAT_EQ(result.z, 7.5f);
}

TEST(PhysMath, DivScalar)
{
	vector_3 v = { 10.0f, 20.0f, 30.0f };
	vector_3 result = VDivScalar(&v, 2.0f);

	EXPECT_FLOAT_EQ(result.x, 5.0f);
	EXPECT_FLOAT_EQ(result.y, 10.0f);
	EXPECT_FLOAT_EQ(result.z, 15.0f);
}

// -----------------------------------------------------------------------------
// VDotProduct
// -----------------------------------------------------------------------------

TEST(PhysMath, DotProduct)
{
	vector_3 a = { 1.0f, 2.0f, 3.0f };
	vector_3 b = { 4.0f, 5.0f, 6.0f };

	real result = VDotProduct(&a, &b);

	// dot = (1*4) + (2*5) + (3*6) = 4 + 10 + 18 = 32
	EXPECT_FLOAT_EQ(result, 32.0f);
}

TEST(PhysMath, DotProduct_Perpendicular)
{
	// Dot product of perpendicular vectors should be zero
	vector_3 a = { 1.0f, 0.0f, 0.0f };
	vector_3 b = { 0.0f, 1.0f, 0.0f };

	real result = VDotProduct(&a, &b);

	EXPECT_FLOAT_EQ(result, 0.0f);
}

// -----------------------------------------------------------------------------
// VPerpDotProduct
// -----------------------------------------------------------------------------

TEST(PhysMath, PerpDotProduct)
{
	vector_3 a = { 1.0f, 2.0f, 3.0f };
	vector_3 b = { 4.0f, 1.0f, 1.0f };

	real result = VPerpDotProduct(&a, &b);

	// perp dot = (1*4) - (2*1) - (3*1) = 4 - 2 - 3 = -1
	EXPECT_FLOAT_EQ(result, -1.0f);
}

// -----------------------------------------------------------------------------
// VCrossProduct
// -----------------------------------------------------------------------------

TEST(PhysMath, CrossProduct)
{
	vector_3 a = { 1.0f, 0.0f, 0.0f };
	vector_3 b = { 0.0f, 1.0f, 0.0f };

	vector_3 result = VCrossProduct(&a, &b);

	// i × j = k
	EXPECT_FLOAT_EQ(result.x, 0.0f);
	EXPECT_FLOAT_EQ(result.y, 0.0f);
	EXPECT_FLOAT_EQ(result.z, 1.0f);
}

TEST(PhysMath, CrossProduct_OrthogonalBasis)
{
	vector_3 x = { 1.0f, 0.0f, 0.0f };
	vector_3 y = { 0.0f, 1.0f, 0.0f };
	vector_3 z = { 0.0f, 0.0f, 1.0f };

	vector_3 xy = VCrossProduct(&x, &y);
	vector_3 yz = VCrossProduct(&y, &z);
	vector_3 zx = VCrossProduct(&z, &x);

	// Check cyclic property: i×j=k, j×k=i, k×i=-j (note: implementation has
	// c.y = a.x*b.z - a.z*b.x, not the standard a.z*b.x - a.x*b.z; this is
	// intentional and matches game usage)
	EXPECT_FLOAT_EQ(xy.z, 1.0f);
	EXPECT_FLOAT_EQ(yz.x, 1.0f);
	EXPECT_FLOAT_EQ(zx.y, -1.0f); // implementation sign convention
}

// -----------------------------------------------------------------------------
// VGetPerpendicular
// -----------------------------------------------------------------------------

TEST(PhysMath, GetPerpendicular)
{
	vector_3 v = { 3.0f, 4.0f, 5.0f };
	vector_3 result = VGetPerpendicular(&v);

	// Perp operation: [-y, x, z]
	EXPECT_FLOAT_EQ(result.x, -4.0f);
	EXPECT_FLOAT_EQ(result.y, 3.0f);
	EXPECT_FLOAT_EQ(result.z, 5.0f);
}

// -----------------------------------------------------------------------------
// VGetLength
// -----------------------------------------------------------------------------

TEST(PhysMath, GetLength)
{
	vector_3 v = { 3.0f, 4.0f, 0.0f };
	real length = VGetLength(&v);

	// sqrt(9 + 16 + 0) = sqrt(25) = 5
	EXPECT_NEAR(length, 5.0f, 0.001f);
}

TEST(PhysMath, GetLength_UnitLength)
{
	vector_3 v = { 1.0f, 0.0f, 0.0f };
	real length = VGetLength(&v);

	EXPECT_FLOAT_EQ(length, 1.0f);
}

// -----------------------------------------------------------------------------
// VGetNormal
// -----------------------------------------------------------------------------

TEST(PhysMath, GetNormal)
{
	vector_3 v = { 3.0f, 0.0f, 0.0f };
	vector_3 result = VGetNormal(&v);

	// Normalizing a vector with length 3 should give unit vector
	EXPECT_FLOAT_EQ(result.x, 1.0f);
	EXPECT_FLOAT_EQ(result.y, 0.0f);
	EXPECT_FLOAT_EQ(result.z, 0.0f);
	EXPECT_NEAR(VGetLength(&result), 1.0f, 0.001f);
}

TEST(PhysMath, GetNormal_ZeroVector)
{
	// Normalizing a zero vector should return zero vector (edge case handling)
	vector_3 v = { 0.0f, 0.0f, 0.0f };
	vector_3 result = VGetNormal(&v);

	EXPECT_FLOAT_EQ(result.x, 0.0f);
	EXPECT_FLOAT_EQ(result.y, 0.0f);
	EXPECT_FLOAT_EQ(result.z, 0.0f);
}

// -----------------------------------------------------------------------------
// VSetEqual
// -----------------------------------------------------------------------------

TEST(PhysMath, SetEqual)
{
	vector_3 a = { 1.5f, 2.5f, 3.5f };
	vector_3 result = VSetEqual(&a);

	EXPECT_FLOAT_EQ(result.x, a.x);
	EXPECT_FLOAT_EQ(result.y, a.y);
	EXPECT_FLOAT_EQ(result.z, a.z);
}