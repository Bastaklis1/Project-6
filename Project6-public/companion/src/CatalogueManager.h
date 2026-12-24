// CatalogueManager.h
//
// Reads the shader catalogue that the runtime's own recorder writes to
// <FFXIV folder>\Project6\shader-catalogue.tsv. Companion doesn't write
// this file, only reads it - the recorder is the runtime's job, this is
// just the first piece of the desktop app actually consuming real data
// out of a live game session instead of only managing install state.
//
// The file can hold a mix of schema versions in the same run: schema 1
// has no shape data (either recorded before shape reflection existed, or
// a shader that couldn't be reflected); schema 2 and 3 have structural
// shape data with two different (and mutually incomparable) shape-hash
// algorithms; schema 4 adds compiled-behavior data (instruction/texture-
// sample/branch counts from the DXBC STAT chunk) folded into a third,
// again separately-incomparable shape hash; schema 5 appends the runtime's
// portable-flow fingerprint (pf_*: a hash of the shader's instruction flow,
// independent of register allocation and constant values) and schema 6 a
// constants-aware variant of it (pfc_hash). A file that predates any of
// these still has its older rows sitting in it. Every row is read
// according to its own "schema" column, not the file's header line.
#pragma once
#include <string>
#include <vector>
#include <cstdint>

namespace Project6 {

struct CatalogueEntry {
    int schema = 1;
    std::string stage;  // "vs", "ps", "cs", "gs", "hs", "ds"
    std::string hash;   // hex, as the recorder wrote it
    uint64_t bytecodeBytes = 0;
    bool isDxbc = false;
    uint32_t dxbcChunks = 0;

    // Schema 2 only - all zero/false for a schema-1 row, meaning "not
    // recorded", not "genuinely zero of these".
    bool hasShape = false;
    uint32_t smMajor = 0;
    uint32_t smMinor = 0;
    uint32_t cbufferCount = 0;
    uint32_t textureCount = 0;
    uint32_t samplerCount = 0;
    uint32_t uavCount = 0;
    uint32_t inputCount = 0;
    uint32_t outputCount = 0;
    std::string shapeHash; // hex; empty when hasShape is false

    // Schema 4+ only, folded into shapeHash itself - actual compiled
    // behavior (instruction/texture-sample/branch counts from the DXBC
    // STAT chunk), not just declared structure. Zero for anything
    // recorded before schema 4, same "not recorded" convention as the
    // rest of the shape fields above.
    uint32_t instructionCount = 0;
    uint32_t textureInstructionCount = 0;
    uint32_t flowControlCount = 0;

    // Schema 5+ only. pfStatus is "ok" or the walker's failure name; empty
    // means "not recorded" (schema < 5). pfHash is only meaningful when
    // pfStatus == "ok". pfcHash (schema 6 only) is empty when not recorded.
    std::string pfStatus;
    std::string pfHash;
    std::string pfcHash;
    uint32_t pfInstr = 0;

    // Computed by LoadShaderCatalogue after the file is read - NOT stored in
    // the file. Counts include this entry itself; 0 means no flow hash.
    //   flowGroupSize  : entries of the same stage with the same pfHash
    //   exactGroupSize : entries of the same stage with the same shapeHash,
    //                    pfHash and pfcHash (pfcHash empty counts as its own
    //                    value, so schema-5 and schema-6 rows never group)
    uint32_t flowGroupSize = 0;
    uint32_t exactGroupSize = 0;
};

struct LoadedCatalogue {
    bool loaded = false;
    std::wstring loadError;
    std::wstring path;
    // Deduplicated by (stage, hash), first occurrence kept. The
    // recorder's own dedup only covers a single game process, so
    // relaunching FFXIV during testing can leave the same shader logged
    // more than once across a session boundary - this collapses that
    // back down rather than showing an inflated, misleading count.
    std::vector<CatalogueEntry> entries;
    // Total data rows actually present in the file, before the dedup
    // above - kept separately so that gap stays visible instead of
    // silently disappearing.
    size_t rawRowCount = 0;
    // Flow-hash summary (entries with pfStatus == "ok"): how many there are,
    // how many distinct (stage, pfHash) values, and how many of those entries
    // share their flow hash with at least one other entry.
    size_t flowHashedCount = 0;
    size_t flowDistinctCount = 0;
    size_t flowSharedCount = 0;
};

LoadedCatalogue LoadShaderCatalogue(const std::wstring& targetFfxivFolder);

} // namespace Project6
