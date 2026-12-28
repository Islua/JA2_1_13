// In-memory FileMan implementation shared by all test translation units.
// See FileManStub.h for the fake's contract. Reads/clamps/seek arithmetic
// mirror the real FileMan closely enough for loader unit tests; malformed
// handles simply fail with FALSE instead of throwing.

#include "FileManStub.h"

#include <cstring>
#include <map>

#include "FileMan.h"

namespace
{
	std::map<std::string, std::vector<UINT8>> sRegistry;
	std::map<HWFILE, std::vector<UINT8>> sOpenContents;
	std::map<HWFILE, size_t> sOpenPos;
	HWFILE sNextHandle = 1;

	// Description: resolve an open-handle record pair for stub bookkeeping.
	// Inputs:      hFile - handle from FileOpen.
	// Outputs:     true and out-params filled on success; false if unknown/closed.
	bool Resolve(HWFILE hFile, std::vector<UINT8> **ppContents, size_t **ppPos)
	{
		auto itC = sOpenContents.find(hFile);
		auto itP = sOpenPos.find(hFile);
		if (itC == sOpenContents.end() || itP == sOpenPos.end())
		{
			return false;
		}
		*ppContents = &itC->second;
		*ppPos = &itP->second;
		return true;
	}
}

void FileManFake::Register(std::string const& name, std::vector<UINT8> const& data)
{
	sRegistry[name] = data;
}

void FileManFake::Reset()
{
	sRegistry.clear();
	sOpenContents.clear();
	sOpenPos.clear();
	sNextHandle = 1;
}

BOOLEAN FileExists(STR strFilename)
{
	return sRegistry.find(strFilename) != sRegistry.end() ? TRUE : FALSE;
}

HWFILE FileOpen(STR strFilename, UINT32 /*uiOptions*/, BOOLEAN /*fDeleteOnClose*/, STR /*strProfilename*/)
{
	auto it = sRegistry.find(strFilename);
	if (it == sRegistry.end())
	{
		return 0;
	}
	HWFILE h = sNextHandle++;
	sOpenContents[h] = it->second;
	sOpenPos[h] = 0;
	return h;
}

UINT32 FileGetSize(HWFILE hFile)
{
	std::vector<UINT8>* pContents = nullptr;
	size_t* pPos = nullptr;
	if (!Resolve(hFile, &pContents, &pPos))
	{
		return 0;
	}
	return static_cast<UINT32>(pContents->size());
}

BOOLEAN FileRead(HWFILE hFile, PTR pDest, UINT32 uiBytesToRead, UINT32 *puiBytesRead)
{
	std::vector<UINT8>* pContents = nullptr;
	size_t* pPos = nullptr;
	if (!Resolve(hFile, &pContents, &pPos))
	{
		return FALSE;
	}
	size_t remaining = pContents->size() - *pPos;
	size_t toCopy = (uiBytesToRead < remaining) ? uiBytesToRead : remaining;
	memcpy(pDest, pContents->data() + *pPos, toCopy);
	*pPos += toCopy;
	if (puiBytesRead)
	{
		*puiBytesRead = static_cast<UINT32>(toCopy);
	}
	// Real FileMan returns FALSE when fewer bytes arrived than asked for
	// (short read at EOF); the partial copy still happened.
	return toCopy == uiBytesToRead ? TRUE : FALSE;
}

BOOLEAN FileSeek(HWFILE hFile, UINT32 uiDistance, UINT8 uiHow)
{
	std::vector<UINT8>* pContents = nullptr;
	size_t* pPos = nullptr;
	if (!Resolve(hFile, &pContents, &pPos))
	{
		return FALSE;
	}
	size_t target = *pPos;
	// Clamp like the real FileMan: seeks past EOF land on EOF, negative
	// results clamp to 0 rather than wrapping.
	if (uiHow == FILE_SEEK_FROM_START)
	{
		target = uiDistance;
	}
	else if (uiHow == FILE_SEEK_FROM_CURRENT)
	{
		target = *pPos + uiDistance;
	}
	else if (uiHow == FILE_SEEK_FROM_END)
	{
		target = (uiDistance > pContents->size()) ? 0 : pContents->size() - uiDistance;
	}
	if (target > pContents->size())
	{
		target = pContents->size();
	}
	*pPos = target;
	return TRUE;
}

void FileClose(HWFILE hFile)
{
	sOpenContents.erase(hFile);
	sOpenPos.erase(hFile);
}