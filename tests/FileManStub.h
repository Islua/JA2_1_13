// Shared in-memory FileMan fake for headless unit tests.
//
// FileManStub.cpp implements FileOpen/FileRead/FileSeek/FileClose/FileGetSize/
// FileExists against a name -> bytes registry, so production loaders (PCX,
// TGA, ...) can be tested byte-for-byte without touching disk. Test files
// register synthetic content via FileManFake::Register.
#pragma once

#include <string>
#include <vector>

#include "types.h"

namespace FileManFake
{
	// Description: register file content in the fake filesystem under `name`
	//   (replaces any previous registration of the same name).
	// Inputs:      name - registry key, matched case-exactly against FileOpen
	//              arguments; data - raw file bytes.
	// Outputs:     none (side effect on the registry).
	void Register(std::string const& name, std::vector<UINT8> const& data);

	// Description: wipe registry and all open handles; call between tests that
	//   assert on cross-test state (handle counts, leftover registrations).
	// Inputs/Outputs: none.
	void Reset();
}