// Project6PortableFingerprint.h
//
// "Portable-flow v1": a bounded, allocation-free walker over a DXBC shader's SHEX/SHDR token stream that produces a
// canonical, register-allocation-independent instruction-flow text and its FNV-1a 64 hash.
//
// STANDALONE: no Windows headers, no BinaryDecompiler, no D3D. Safe to call on every CreateShader.
// NOT YET wired into Project6Catalogue.cpp (schema 5 does not exist yet) - see DESIGN.md.
//
// Contract: every byte read is bounds-checked against the buffer, the container, the chunk, the program and the
// current instruction. Malformed input never crashes or reads out of range; it yields a non-Ok status and hash 0.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace project6 {

constexpr uint32_t kPortableFlowVersion = 1;        // rules for hash (pf)
constexpr uint32_t kPortableFlowConstsVersion = 1;  // rules for hashConsts (pfc): pf + exact immediates + exact constant-buffer element indices

enum class PortableFlowStatus : uint32_t {
	Ok = 0,
	Truncated,         // fewer than 32 bytes
	NotDxbc,           // missing 'DXBC' magic
	TooManyChunks,     // chunk count > 256
	BadContainerSize,  // header size field > buffer, or too small for the chunk table
	BadChunkOffset,    // chunk offset outside the container / inside the header
	BadChunkSize,      // chunk runs past the container
	NoShaderChunk,     // no SHEX/SHDR chunk
	BadProgramLength,  // program length dword inconsistent with the chunk, or not a multiple of 4
	BadInstruction,    // zero/overrunning instruction length, bad extended-opcode chain, bad customdata
	BadOperand,        // operand overruns its instruction, invalid component count/index representation, ...
	Internal           // should not happen (buffer overflow guard, allocation failure while building test text)
};

// Stable lower-case names, identical to the Python reference ("ok", "not_dxbc", "bad_operand", ...).
const char* PortableFlowStatusName(PortableFlowStatus s);

struct PortableFlowResult {
	PortableFlowStatus status = PortableFlowStatus::Internal;
	uint64_t hash = 0;              // pf: 0 unless status == Ok
	uint64_t hashConsts = 0;        // pfc: same walk, but immediates and cb/icb/x element indices are exact; 0 unless status == Ok
	uint32_t instructionCount = 0;  // non-declaration instructions that contributed to the hash
	uint32_t declarationCount = 0;  // dcl_* and customdata blocks skipped
	uint32_t programType = 0;       // 0 = pixel, 1 = vertex, 2 = geometry, 3 = hull, 4 = domain, 5 = compute
	uint32_t versionMajor = 0;
	uint32_t versionMinor = 0;
};

// bytes/length: the complete DXBC container exactly as passed to ID3D11Device::Create*Shader.
// canonicalText / constsText: optional (tests/diagnostics only). When non-null they receive the exact text that was hashed
//                for hash / hashConsts. Leave null in the live recorder: with both null the walker performs no heap allocation.
PortableFlowResult ComputePortableFlow(const void* bytes, size_t length, std::string* canonicalText = nullptr,
	std::string* constsText = nullptr) noexcept;

// Names used in the canonical text, exposed so tests can verify the tables against the reference.
const char* PortableFlowOpcodeName(uint32_t opcode);        // nullptr when opcode >= 217 (canonical text prints "op<N>")
const char* PortableFlowOperandKindName(uint32_t kindId);   // nullptr when kindId >= 41 (canonical text prints "op<N>")

} // namespace project6
