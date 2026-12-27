// Link stubs that let first-party engine units run headless in tests.
//
// The game's core units normally rely on the sgp runtime (custom memory
// manager, assert handler). For unit tests we provide the minimum symbols
// they reference, backed by the CRT. Keep this file tiny: every stub here is
// a place where test behavior can drift from game behavior.
#include "types.h"
#include "DEBUG.H"

#include <cstdio>
#include <cstdlib>
#include <stdexcept>

// Test stub for the engine's assert handler.
// Description: throws instead of terminating, so a failed engine Assert()
//   surfaces as a gtest failure without killing the test process.
// Inputs:      message - assert text (may be null); lineNum - source line;
//              functionName/sourceFileName - context (may be null)
// Outputs:     never returns; throws std::runtime_error with the formatted
//              message. C4297 is expected: deliberately throws.
#pragma warning(push)
#pragma warning(disable: 4297)
void _FailMessage(const char* message, unsigned lineNum,
                  const char* functionName, const char* sourceFileName)
{
	// In the game a failed assert terminates; in tests it must surface as a
	// test failure without killing the process, so gtest can report it.
	char buffer[1024];
	snprintf(buffer, sizeof(buffer),
		"engine assert failed at %s:%u in %s: %s",
		sourceFileName ? sourceFileName : "?",
		lineNum,
		functionName ? functionName : "?",
		message ? message : "(no message)");
	throw std::runtime_error(buffer);
}
#pragma warning(pop)

// Referenced by enhanced-assert macros in DEBUG.H.
CHAR8 gubAssertString[512];

// MemMan.h redirects MemAlloc/MemFree/MemRealloc depending on configuration
// (EXTREME_MEMORY_DEBUGGING -> *XDebug, _DEBUG -> *Real, release -> CRT).
// Provide both variants so the test target links in any configuration;
// all backed by the CRT (description/inputs/outputs per function below).
// MemMan.h declares them inside extern "C", so the definitions must have
// C linkage too.
extern "C" {

// Description: allocate zero-initialized-enough heap memory for tests.
// Inputs:      size - bytes to allocate; szCodeString/iLineNum/pSpecial -
//              debug context, ignored.
// Outputs:     pointer to the allocation (never null; size 0 -> 1 byte).

PTR MemAllocXDebug(UINT32 size, const STR8 szCodeString, INT32 iLineNum, void* pSpecial)
{
	(void)szCodeString;
	(void)iLineNum;
	(void)pSpecial;
	return malloc(size ? size : 1);
}

// Description: release a MemAllocXDebug allocation.
// Inputs:      ptr - allocation to free; debug context ignored.
// Outputs:     none.
void MemFreeXDebug(PTR ptr, const STR8 szCodeString, INT32 iLineNum, void* pSpecial)
{
	(void)szCodeString;
	(void)iLineNum;
	(void)pSpecial;
	free(ptr);
}

// Description: resize a MemAllocXDebug allocation.
// Inputs:      ptr - allocation (may be null); size - new size in bytes;
//              debug context ignored.
// Outputs:     pointer to the (possibly moved) allocation.
PTR MemReallocXDebug(PTR ptr, UINT32 size, const STR8 szCodeString, INT32 iLineNum, void* pSpecial)
{
	(void)szCodeString;
	(void)iLineNum;
	(void)pSpecial;
	return realloc(ptr, size ? size : 1);
}

// Description/inputs/outputs: same as MemAllocXDebug, _DEBUG configuration.
PTR MemAllocReal(UINT32 size, const STR8 szCodeString, INT32 iLineNum)
{
	(void)szCodeString;
	(void)iLineNum;
	return malloc(size ? size : 1);
}

// Description/inputs/outputs: same as MemFreeXDebug, _DEBUG configuration.
void MemFreeReal(PTR ptr, const STR8 szCodeString, INT32 iLineNum)
{
	(void)szCodeString;
	(void)iLineNum;
	free(ptr);
}

// Description/inputs/outputs: same as MemReallocXDebug, _DEBUG configuration.
PTR MemReallocReal(PTR ptr, UINT32 size, const STR8 szCodeString, INT32 iLineNum)
{
	(void)szCodeString;
	(void)iLineNum;
	return realloc(ptr, size ? size : 1);
}

} // extern "C"