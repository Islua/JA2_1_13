/*
 * shade math.cpp — implementation of the pure shading primitives declared in
 * shade math.h. Extracted verbatim from ShadesCalculatePalette() in
 * sgp/shading.cpp (identical integer arithmetic) so both the shipped render
 * path and the unit tests use the same code.
 */

#include "types.h"
#include "shade math.h"

UINT32 ShadeComputeLuminance( UINT8 red, UINT8 green, UINT8 blue )
{
	// Truncating per-term weights keeps results identical to the original
	// in-shading.cpp arithmetic (do not reassociate the divisions).
	return ( red * 299 / 1000 ) + ( green * 587 / 1000 ) + ( blue * 114 / 1000 );
}

UINT8 ShadeScaleChannel( UINT8 channel, UINT16 scale )
{
	UINT32 scaled = ( (UINT32)scale * channel ) / 255;
	return (UINT8)( scaled > 255 ? 255 : scaled );
}