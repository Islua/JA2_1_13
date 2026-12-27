/**
 * KeyMapStringToEnumStub.cpp — Minimal StringToEnum replacement for KeyMap tests.
 *
 * KeyMap.cpp needs StringToEnum, but the real implementation lives in
 * Utils/Text Utils.cpp which drags in game globals (gGameSettings, Item, etc.)
 * that are unavailable in the headless test harness. This file re-implements
 * only the STR8/Str8 table variant (all KeyMap uses) with identical logic:
 * case-insensitive table lookup, falling back to strtol for numeric values.
 * The STR16 overloads are unused by KeyMap and stubbed to return 0.
 */

#include <windows.h>
#include <stdlib.h>
#include <types.h>
#include "Text.h"

int StringToEnum(STR8 value, const Str8EnumLookupType *table)
{
	if (NULL == value || 0 == *value)
		return 0;

	for (const Str8EnumLookupType *itr = table; itr->name != NULL; ++itr)
	{
		if (0 == _stricmp(value, itr->name))
			return itr->value;
	}
	// No name match: fall back to parsing a number (dec/hex) as the code.
	STR end = NULL;
	return (int)strtol(value, &end, 0);
}

int StringToEnum(STR16 value, const Str16EnumLookupType *table)
{
	(void)value;
	(void)table;
	return 0;
}