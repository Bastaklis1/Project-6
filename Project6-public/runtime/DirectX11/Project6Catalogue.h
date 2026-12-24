#pragma once

#include <Windows.h>

// Read-only first Project 6 runtime feature. Called at shader creation,
// where 3DMigoto still has the original DXBC bytes and their stable hash.
namespace project6 {
void RecordShaderCatalogueEntry(const wchar_t* stage, UINT64 hash,
	const void* bytecode, SIZE_T bytecodeLength);
}
