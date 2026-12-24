#include "Project6Catalogue.h"

#include <set>
#include <vector>
#include <string>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <algorithm>

// BinaryDecompiler's own DXBC reflection - the exact same LoadShaderInfo
// that DecodeDXBC() calls before full instruction decoding. Reused here
// rather than re-parsing RDEF/ISGN/OSGN by hand: this is proven, already-
// working code for reading resource bindings and I/O signatures out of a
// shader's DXBC blob. Only reflection is used - the much heavier
// instruction-level Decode() step (building a full IR for decompiling to
// HLSL text) is deliberately skipped; nothing here needs it.
#include "reflect.h"

// Schema 5: standalone bounded DXBC token walker (portable-flow v1). Unlike
// reflect.h above it builds no IR and allocates nothing; see
// Project 6/files/p6_portable_flow/DESIGN.md for the specification and the
// acceptance results.
#include "Project6PortableFingerprint.h"

extern HINSTANCE migoto_handle;

namespace {

INIT_ONCE g_initOnce = INIT_ONCE_STATIC_INIT;
CRITICAL_SECTION g_lock;
std::set<std::wstring> g_seen;
std::wstring g_cataloguePath;
std::wstring g_dxbcDumpDirectory;
std::set<UINT64> g_dxbcDumpRequests;

void LoadDxbcDumpRequests(const wchar_t* project6Directory) {
	// Deliberately opt-in. A full game run can encounter tens of thousands of
	// shaders, so raw bytecode is collected only for the hashes explicitly
	// requested by the owner/research tool. One 16-hex-digit hash per line.
	wchar_t requestPath[MAX_PATH] = {};
	swprintf_s(requestPath, L"%s\\dump-dxbc.txt", project6Directory);
	FILE* requestFile = nullptr;
	if (_wfopen_s(&requestFile, requestPath, L"rt") != 0 || !requestFile)
		return;
	wchar_t line[128] = {};
	while (fgetws(line, static_cast<int>(_countof(line)), requestFile)) {
		unsigned long long hash = 0;
		if (swscanf_s(line, L"%llx", &hash) == 1)
			g_dxbcDumpRequests.insert(static_cast<UINT64>(hash));
	}
	fclose(requestFile);

	if (!g_dxbcDumpRequests.empty()) {
		wchar_t dumpDirectory[MAX_PATH] = {};
		swprintf_s(dumpDirectory, L"%s\\shader-dxbc", project6Directory);
		CreateDirectoryW(dumpDirectory, NULL);
		g_dxbcDumpDirectory = dumpDirectory;
	}
}

BOOL CALLBACK InitializeCatalogue(PINIT_ONCE, PVOID, PVOID*) {
	wchar_t path[MAX_PATH] = {};
	DWORD length = GetModuleFileNameW(migoto_handle, path, MAX_PATH);
	if (length == 0 || length >= MAX_PATH)
		return FALSE;
	wchar_t* slash = wcsrchr(path, L'\\');
	if (!slash)
		return FALSE;
	*slash = L'\0';
	wcscat_s(path, L"\\Project6");
	CreateDirectoryW(path, NULL); // Existing directory is expected after first use.
	// Keep the Project6 root separately: the catalogue and optional raw-DXBC
	// capture both live beside the installed proxy DLL, never beside source.
	std::wstring project6Directory = path;
	LoadDxbcDumpRequests(project6Directory.c_str());
	project6Directory += L"\\shader-catalogue.tsv";
	g_cataloguePath = project6Directory;
	InitializeCriticalSection(&g_lock);
	return TRUE;
}

unsigned ReadU32(const unsigned char* bytes) {
	return static_cast<unsigned>(bytes[0]) |
		(static_cast<unsigned>(bytes[1]) << 8) |
		(static_cast<unsigned>(bytes[2]) << 16) |
		(static_cast<unsigned>(bytes[3]) << 24);
}

void WriteRequestedDxbc(const wchar_t* stage, UINT64 hash,
	const unsigned char* bytes, SIZE_T bytecodeLength) {
	if (g_dxbcDumpDirectory.empty() ||
		g_dxbcDumpRequests.find(hash) == g_dxbcDumpRequests.end() ||
		bytecodeLength == 0)
		return;

	wchar_t outputPath[MAX_PATH] = {};
	swprintf_s(outputPath, L"%s\\%s-%016llx.bin", g_dxbcDumpDirectory.c_str(),
		stage, static_cast<unsigned long long>(hash));

	// CREATE_NEW makes a second creation of the same requested shader a
	// no-op and prevents this observation feature from overwriting evidence.
	HANDLE output = CreateFileW(outputPath, GENERIC_WRITE, FILE_SHARE_READ,
		NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
	if (output == INVALID_HANDLE_VALUE)
		return;

	SIZE_T writtenTotal = 0;
	while (writtenTotal < bytecodeLength) {
		const SIZE_T remaining = bytecodeLength - writtenTotal;
		const DWORD chunk = static_cast<DWORD>(
			std::min<SIZE_T>(remaining, static_cast<SIZE_T>(0x7fffffff)));
		DWORD written = 0;
		if (!WriteFile(output, bytes + writtenTotal, chunk, &written, NULL) || written != chunk)
			break;
		writtenTotal += written;
	}
	CloseHandle(output);
}

// The DXBC container format itself - stable, publicly documented, used
// only to locate chunks by FourCC and hand their pointers to
// LoadShaderInfo. Deliberately NOT pulling in BinaryDecompiler's
// decode.h/structs.h for this - those bring in the complete instruction-
// level IR used for actual decompilation, which none of this needs.
// Layout and FourCC values below match BinaryDecompiler/decode.cpp's own
// DecodeDXBC exactly, checked directly against that file before writing
// this rather than assumed from memory of the DXBC format in general.
#pragma pack(push, 1)
struct DxbcContainerHeader {
	uint32_t fourcc;
	uint32_t checksum[4];
	uint32_t one;
	uint32_t totalSize;
	uint32_t chunkCount;
};
struct DxbcChunkHeader {
	uint32_t fourcc;
	uint32_t size;
};
#pragma pack(pop)

constexpr uint32_t Fourcc(char a, char b, char c, char d) {
	return static_cast<uint32_t>(static_cast<uint8_t>(a)) |
		(static_cast<uint32_t>(static_cast<uint8_t>(b)) << 8) |
		(static_cast<uint32_t>(static_cast<uint8_t>(c)) << 16) |
		(static_cast<uint32_t>(static_cast<uint8_t>(d)) << 24);
}

constexpr uint32_t kFourccRdef = Fourcc('R', 'D', 'E', 'F');
constexpr uint32_t kFourccIsgn = Fourcc('I', 'S', 'G', 'N');
constexpr uint32_t kFourccIsg1 = Fourcc('I', 'S', 'G', '1');
constexpr uint32_t kFourccOsgn = Fourcc('O', 'S', 'G', 'N');
constexpr uint32_t kFourccOsg1 = Fourcc('O', 'S', 'G', '1');
constexpr uint32_t kFourccOsg5 = Fourcc('O', 'S', 'G', '5');
constexpr uint32_t kFourccPsgn = Fourcc('P', 'C', 'S', 'G');
constexpr uint32_t kFourccShdr = Fourcc('S', 'H', 'D', 'R');
constexpr uint32_t kFourccShex = Fourcc('S', 'H', 'E', 'X');
constexpr uint32_t kFourccStat = Fourcc('S', 'T', 'A', 'T');

// Standard FNV-1a 64-bit. Not cryptographic and doesn't need to be -
// this only needs to be a stable, deterministic fingerprint over a
// canonical description of a shader's structure, not defend against
// anyone deliberately trying to produce a collision.
uint64_t Fnv1aHash64(const std::string& s) {
	uint64_t h = 0xcbf29ce484222325ULL;
	for (unsigned char c : s) {
		h ^= c;
		h *= 0x100000001b3ULL;
	}
	return h;
}

// Buckets the full ResourceType enum (which distinguishes e.g. structured
// vs byte-address buffers) down into four broad categories for the shape
// fingerprint. Precise enough to matter for matching, coarse enough to
// stay a handful of columns instead of one per resource subtype.
const char* ResourceBucket(ResourceType t) {
	switch (t) {
		case RTYPE_CBUFFER:
		case RTYPE_TBUFFER:
			return "cbuffer";
		case RTYPE_TEXTURE:
		case RTYPE_STRUCTURED:
		case RTYPE_BYTEADDRESS:
			return "texture";
		case RTYPE_SAMPLER:
			return "sampler";
		default:
			return "uav";
	}
}

struct ShapeSummary {
	bool valid = false;
	uint32_t smMajor = 0;
	uint32_t smMinor = 0;
	uint32_t cbufferCount = 0;
	uint32_t textureCount = 0;
	uint32_t samplerCount = 0;
	uint32_t uavCount = 0;
	uint32_t inputCount = 0;
	uint32_t outputCount = 0;
	// From the STAT chunk - actual compiled behavior, not just declared
	// structure. Added because the structure-only fingerprint (resources
	// + I/O + cbuffer layout) was measured against a real 155,000-row
	// capture and still produced a single shape hash shared by 1,841
	// genuinely different shaders: FFXIV's standard material shader
	// interface is reused across a huge number of pixel shaders that all
	// bind the same resource/cbuffer schema but do completely different
	// things inside. These three numbers are the cheapest available
	// signal for "completely different things inside" - no disassembly,
	// just reading a few more fixed offsets from a chunk that's already
	// being walked.
	uint32_t instructionCount = 0;
	uint32_t textureInstructionCount = 0;
	uint32_t flowControlCount = 0;
	uint64_t shapeHash = 0;
};

// STAT chunk layout (offsets relative to the start of the chunk's data,
// i.e. right after its own 8-byte fourcc+size header) is not part of any
// Microsoft-published spec - unlike SHDR/SHEX, which has a documented
// format in the Windows Driver Kit. This layout is cross-referenced
// against a public, independently reverse-engineered write-up (SlimShader
// / timjones.io, "Parsing Direct3D shader bytecode"), and the specific
// offsets used below were confirmed self-consistent there (a 116-byte
// SM4.0 STAT chunk holds exactly 29 consecutive uint32 fields, matching
// its own declared length exactly). Only the fields actually used here
// are named; the rest of that chunk is intentionally left unread. SM5.0
// (what FFXIV's shaders use) is expected to only ever append additional
// fields after this point for newer shader stages (hull/domain/compute
// specific counts) the same way D3D11_SHADER_DESC extends D3D10_SHADER_
// DESC by appending fields, not inserting them - so this prefix should
// stay valid - but that expectation itself is reasoned, not confirmed
// against Microsoft's own source.
struct StatFields {
	bool valid = false;
	uint32_t instructionCount = 0;
	uint32_t textureInstructionCount = 0;
	uint32_t flowControlCount = 0;
};

StatFields ParseStatChunk(const uint32_t* chunkData, uint32_t chunkSizeBytes) {
	StatFields result;
	// Need through offset 76 (texture gradient instructions, the last
	// field this reads) - anything shorter isn't a STAT chunk shaped the
	// way this code understands.
	if (chunkSizeBytes < 76) return result;

	auto dword = [&](uint32_t byteOffset) { return chunkData[byteOffset / 4]; };

	result.instructionCount = dword(0);
	const uint32_t staticFlowControl = dword(28);
	const uint32_t dynamicFlowControl = dword(32);
	result.flowControlCount = staticFlowControl + dynamicFlowControl;
	const uint32_t texNormal = dword(56);
	const uint32_t texLoad = dword(60);
	const uint32_t texComp = dword(64);
	const uint32_t texBias = dword(68);
	const uint32_t texGradient = dword(72);
	result.textureInstructionCount = texNormal + texLoad + texComp + texBias + texGradient;
	result.valid = true;
	return result;
}

// Walks the DXBC chunk directory, locates the reflection chunks (RDEF,
// ISGN/ISG1, OSGN/OSG1/OSG5, PCSG) and the actual shader bytecode chunk
// (SHDR/SHEX), then calls BinaryDecompiler's LoadShaderInfo to reflect
// them - same function real decompilation uses, just without the
// instruction-decode step afterward. Every offset is bounds-checked
// against the buffer before being trusted; a chunk that claims to run
// past the end of the bytecode is skipped rather than read.
ShapeSummary ReflectShape(const unsigned char* bytes, size_t length) {
	ShapeSummary result;
	if (length < sizeof(DxbcContainerHeader)) return result;

	const DxbcContainerHeader* header = reinterpret_cast<const DxbcContainerHeader*>(bytes);
	// 64 is a generous sane ceiling - real DXBC shaders have a handful of
	// chunks. A wildly larger value here means something is corrupt or
	// this isn't really DXBC despite the magic matching; bail rather than
	// walk an unbounded/garbage offset table.
	if (header->chunkCount == 0 || header->chunkCount > 64) return result;

	const size_t offsetTableBytes = static_cast<size_t>(header->chunkCount) * sizeof(uint32_t);
	if (sizeof(DxbcContainerHeader) + offsetTableBytes > length) return result;
	const uint32_t* chunkOffsets = reinterpret_cast<const uint32_t*>(bytes + sizeof(DxbcContainerHeader));

	ReflectionChunks refChunks = {};
	const uint32_t* shaderChunk = nullptr;
	const uint32_t* statChunk = nullptr;
	uint32_t statChunkSize = 0;

	for (uint32_t i = 0; i < header->chunkCount; ++i) {
		const uint64_t offset = chunkOffsets[i];
		if (offset + sizeof(DxbcChunkHeader) > length) continue;
		const DxbcChunkHeader* chunk = reinterpret_cast<const DxbcChunkHeader*>(bytes + offset);
		const uint64_t dataStart = offset + sizeof(DxbcChunkHeader);
		if (dataStart + chunk->size > length) continue;
		const uint32_t* chunkData = reinterpret_cast<const uint32_t*>(bytes + dataStart);

		if (chunk->fourcc == kFourccIsgn) refChunks.pui32Inputs = const_cast<uint32_t*>(chunkData);
		else if (chunk->fourcc == kFourccIsg1) refChunks.pui32Inputs11 = const_cast<uint32_t*>(chunkData);
		else if (chunk->fourcc == kFourccRdef) refChunks.pui32Resources = const_cast<uint32_t*>(chunkData);
		else if (chunk->fourcc == kFourccOsgn) refChunks.pui32Outputs = const_cast<uint32_t*>(chunkData);
		else if (chunk->fourcc == kFourccOsg1) refChunks.pui32Outputs11 = const_cast<uint32_t*>(chunkData);
		else if (chunk->fourcc == kFourccOsg5) refChunks.pui32OutputsWithStreams = const_cast<uint32_t*>(chunkData);
		else if (chunk->fourcc == kFourccPsgn) refChunks.pui32PatchConstants = const_cast<uint32_t*>(chunkData);
		else if (chunk->fourcc == kFourccShdr || chunk->fourcc == kFourccShex) shaderChunk = chunkData;
		else if (chunk->fourcc == kFourccStat) { statChunk = chunkData; statChunkSize = chunk->size; }
	}

	if (!shaderChunk) return result; // no actual bytecode chunk found - nothing to reflect

	result.smMajor = (shaderChunk[0] & 0x000000f0) >> 4;
	result.smMinor = (shaderChunk[0] & 0x0000000f);

	StatFields stat = statChunk ? ParseStatChunk(statChunk, statChunkSize) : StatFields{};
	if (stat.valid) {
		result.instructionCount = stat.instructionCount;
		result.textureInstructionCount = stat.textureInstructionCount;
		result.flowControlCount = stat.flowControlCount;
	}

	ShaderInfo info;
	LoadShaderInfo(result.smMajor, result.smMinor, &refChunks, &info);

	std::string canonical;
	canonical += "sm" + std::to_string(result.smMajor) + "." + std::to_string(result.smMinor) + ";";
	// Actual compiled behavior, not declared structure - see the comment
	// on ShapeSummary's instructionCount field for why this matters. A
	// missing/unparseable STAT chunk contributes zeros here rather than
	// failing the whole shape (reflection can still be useful on its
	// own), which is why this is folded into the string explicitly
	// rather than left for the caller to remember to include.
	canonical += "stat:" + std::to_string(result.instructionCount) + ":" +
		std::to_string(result.textureInstructionCount) + ":" +
		std::to_string(result.flowControlCount) + ";";

	// Resources: bucket + bind point/count as before, now also dimension
	// (2D/cube/array/etc) and return type (float/int/uint/etc) - two
	// textures bound at the same point are not the same shape if one is
	// a cube map and the other a 2D array. Sorted by (bucket, bind point)
	// so binding *order* in the file has no effect - only what's bound
	// does. Unlike inputs/outputs below, resource declaration order isn't
	// part of a shader's meaningful shape.
	struct ResEntry {
		std::string bucket;
		uint32_t bindPoint;
		uint32_t bindCount;
		uint32_t dimension;
		uint32_t returnType;
	};
	std::vector<ResEntry> resources;
	resources.reserve(info.ui32NumResourceBindings);
	for (uint32_t i = 0; i < info.ui32NumResourceBindings; ++i) {
		const ResourceBinding& rb = info.psResourceBindings[i];
		std::string bucket = ResourceBucket(rb.eType);
		if (bucket == "cbuffer") ++result.cbufferCount;
		else if (bucket == "texture") ++result.textureCount;
		else if (bucket == "sampler") ++result.samplerCount;
		else ++result.uavCount;
		resources.push_back({ std::move(bucket), rb.ui32BindPoint, rb.ui32BindCount,
			static_cast<uint32_t>(rb.eDimension), rb.ui32ReturnType });
	}
	std::sort(resources.begin(), resources.end(), [](const ResEntry& a, const ResEntry& b) {
		if (a.bucket != b.bucket) return a.bucket < b.bucket;
		return a.bindPoint < b.bindPoint;
	});
	for (auto& r : resources) {
		canonical += r.bucket + ":" + std::to_string(r.bindPoint) + ":" + std::to_string(r.bindCount) + ":" +
			std::to_string(r.dimension) + ":" + std::to_string(r.returnType) + ",";
	}
	canonical += ";";

	// Constant buffers: size AND a full per-member layout (name, byte
	// offset, size, type shape), not just how many buffers and how big.
	// The coarser count-and-size-only version of this was measured
	// against a real 155,000-row capture and produced a single shape
	// hash shared by 1,843 genuinely unrelated shaders - "a few textures
	// plus a couple same-sized buffers" turns out to be an extremely
	// common shape across totally different shaders. A real recompile of
	// the *same* shader preserves member names/offsets/types; two
	// unrelated shaders coincidentally matching a full member-level
	// layout is far less likely than matching a bare count and size.
	struct CbufEntry { uint32_t size; std::string layout; };
	std::vector<CbufEntry> cbufs;
	cbufs.reserve(info.ui32NumConstantBuffers);
	for (uint32_t i = 0; i < info.ui32NumConstantBuffers; ++i) {
		const ConstantBuffer& cb = info.psConstantBuffers[i];
		std::vector<const ShaderVar*> vars;
		vars.reserve(cb.asVars.size());
		for (auto& v : cb.asVars) vars.push_back(&v);
		std::sort(vars.begin(), vars.end(), [](const ShaderVar* a, const ShaderVar* b) {
			return a->ui32StartOffset < b->ui32StartOffset;
		});
		std::string layout;
		for (auto* v : vars) {
			layout += v->Name + ":" + std::to_string(v->ui32StartOffset) + ":" +
				std::to_string(v->ui32Size) + ":" + std::to_string(static_cast<int>(v->sType.Type)) + ":" +
				std::to_string(v->sType.Rows) + "x" + std::to_string(v->sType.Columns) + ":" +
				std::to_string(v->sType.Elements) + ",";
		}
		cbufs.push_back({ cb.ui32TotalSizeInBytes, std::move(layout) });
	}
	std::sort(cbufs.begin(), cbufs.end(), [](const CbufEntry& a, const CbufEntry& b) {
		if (a.size != b.size) return a.size < b.size;
		return a.layout < b.layout;
	});
	for (auto& c : cbufs) canonical += std::to_string(c.size) + "[" + c.layout + "],";
	canonical += ";";

	// Input/output signatures IN ORDER - unlike resources above, order
	// here is part of the shape: the same semantics in a different order
	// is a materially different shader, not an equivalent one.
	result.inputCount = info.ui32NumInputSignatures;
	for (uint32_t i = 0; i < info.ui32NumInputSignatures; ++i) {
		const InOutSignature& s = info.psInputSignatures[i];
		canonical += s.SemanticName + ":" + std::to_string(s.ui32SemanticIndex) + ":" +
			std::to_string(s.ui32Mask) + ",";
	}
	canonical += ";";

	result.outputCount = info.ui32NumOutputSignatures;
	for (uint32_t i = 0; i < info.ui32NumOutputSignatures; ++i) {
		const InOutSignature& s = info.psOutputSignatures[i];
		canonical += s.SemanticName + ":" + std::to_string(s.ui32SemanticIndex) + ":" +
			std::to_string(s.ui32Mask) + ",";
	}

	result.shapeHash = Fnv1aHash64(canonical);
	result.valid = true;

	FreeShaderInfo(&info);
	return result;
}

} // namespace

namespace project6 {
void RecordShaderCatalogueEntry(const wchar_t* stage, UINT64 hash,
	const void* bytecode, SIZE_T bytecodeLength)
{
	if (!stage || !bytecode || !InitOnceExecuteOnce(&g_initOnce, InitializeCatalogue, NULL, NULL))
		return;

	const unsigned char* bytes = static_cast<const unsigned char*>(bytecode);
	const bool isDxbc = bytecodeLength >= 32 && memcmp(bytes, "DXBC", 4) == 0;
	const unsigned chunkCount = isDxbc ? ReadU32(bytes + 28) : 0;

	ShapeSummary shape;
	if (isDxbc) {
		shape = ReflectShape(bytes, static_cast<size_t>(bytecodeLength));
	}

	wchar_t key[160] = {};
	swprintf_s(key, L"%s|%016llx|%llu", stage,
		static_cast<unsigned long long>(hash), static_cast<unsigned long long>(bytecodeLength));

	EnterCriticalSection(&g_lock);
	if (!g_seen.insert(key).second) {
		LeaveCriticalSection(&g_lock);
		return;
	}
	if (isDxbc)
		WriteRequestedDxbc(stage, hash, bytes, bytecodeLength);

	// Schema 5: portable-flow fingerprint. Computed here, after the dedupe
	// above, so it runs once per unique shader rather than once per create
	// call. A failure is not fatal: the row is still written, carrying the
	// status name and a zero hash, so a shader the walker could not read is
	// visible in the catalogue instead of silently missing.
	PortableFlowResult pf;
	if (isDxbc && shape.valid)
		pf = ComputePortableFlow(bytes, static_cast<size_t>(bytecodeLength));

	const bool newFile = GetFileAttributesW(g_cataloguePath.c_str()) == INVALID_FILE_ATTRIBUTES;
	FILE* file = NULL;
	if (_wfopen_s(&file, g_cataloguePath.c_str(), L"ab") == 0 && file) {
		if (newFile) {
			// Header reflects the current row shape (24 columns since
			// schema 6: schema 5's 22 plus pfc_version, pfc_hash; schema 5
			// was schema 4's 18 plus pf_version, pf_status, pf_hash,
			// pf_instr). Rows written under an earlier schema have fewer
			// columns than this header describes; a reader needs to go
			// by each row's own schema field, not trust this line's
			// column count for every row in the file. Schema bumped 3->4
			// to add instruction_count/texture_instr_count/flow_control_
			// count (from the STAT chunk - actual compiled behavior, not
			// declared structure) and folded them into shape_hash itself,
			// so shape hashes from schema 4 are not comparable to those
			// from schema 2 or 3, only within the same schema number.
			fputs("schema\tstage\thash\tbytecode_bytes\tdxbc\tdxbc_chunks\t"
				"sm_major\tsm_minor\tcbuffer_count\ttexture_count\tsampler_count\t"
				"uav_count\tinput_count\toutput_count\tshape_hash\t"
				"instruction_count\ttexture_instr_count\tflow_control_count\t"
				"pf_version\tpf_status\tpf_hash\tpf_instr\tpfc_version\tpfc_hash\n", file);
		}
		if (shape.valid) {
			// Schema 6 = the schema-4 columns, unchanged and in the same
			// positions (so schema-4 readers still work), then the portable-
			// flow columns, then the constants-aware variant of the same
			// walk (pfc: exact immediates and constant-buffer element
			// indices). pf_hash and pfc_hash are 0000000000000000 unless
			// pf_status is ok.
			fprintf(file, "6\t%ls\t%016llx\t%llu\t%d\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%u\t%016llx\t%u\t%u\t%u\t%u\t%s\t%016llx\t%u\t%u\t%016llx\n",
				stage, static_cast<unsigned long long>(hash), static_cast<unsigned long long>(bytecodeLength),
				isDxbc ? 1 : 0, chunkCount,
				shape.smMajor, shape.smMinor, shape.cbufferCount, shape.textureCount,
				shape.samplerCount, shape.uavCount, shape.inputCount, shape.outputCount,
				static_cast<unsigned long long>(shape.shapeHash),
				shape.instructionCount, shape.textureInstructionCount, shape.flowControlCount,
				static_cast<unsigned>(kPortableFlowVersion), PortableFlowStatusName(pf.status),
				static_cast<unsigned long long>(pf.hash), pf.instructionCount,
				static_cast<unsigned>(kPortableFlowConstsVersion), static_cast<unsigned long long>(pf.hashConsts));
		} else {
			// Not DXBC, or reflection couldn't complete (e.g. no
			// SHDR/SHEX chunk actually found) - still record what's
			// known at schema 1's level rather than dropping the shader
			// from the catalogue entirely.
			fprintf(file, "1\t%ls\t%016llx\t%llu\t%d\t%u\n",
				stage, static_cast<unsigned long long>(hash), static_cast<unsigned long long>(bytecodeLength),
				isDxbc ? 1 : 0, chunkCount);
		}
		fclose(file);
	}
	LeaveCriticalSection(&g_lock);
}
}
