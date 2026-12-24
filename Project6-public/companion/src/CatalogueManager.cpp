#include "CatalogueManager.h"

#include <filesystem>
#include <fstream>
#include <unordered_map>
#include <vector>

namespace fs = std::filesystem;

namespace Project6 {

namespace {

// Splits a line into tab-separated fields, however many there are - the
// recorder can write either a 6-column (schema 1) or 15-column
// (schema 2) row, so the field count itself is what tells the parser
// which schema this particular line is, not a fixed expectation.
std::vector<std::string> SplitTsvLine(const std::string& line) {
    std::vector<std::string> fields;
    size_t start = 0;
    while (true) {
        size_t tab = line.find('\t', start);
        if (tab == std::string::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
    return fields;
}

bool ParseU64(const std::string& s, uint64_t& out) {
    try {
        size_t consumed = 0;
        out = std::stoull(s, &consumed);
        return consumed == s.size();
    } catch (...) {
        return false;
    }
}

bool ParseU32(const std::string& s, uint32_t& out) {
    try {
        size_t consumed = 0;
        unsigned long v = std::stoul(s, &consumed);
        if (consumed != s.size()) return false;
        out = static_cast<uint32_t>(v);
        return true;
    } catch (...) {
        return false;
    }
}

// Parses one data row into an entry. Returns false for a row that
// doesn't match either known schema's column count - skipped rather than
// guessed at, same policy as a numeric field that won't parse.
bool ParseRow(const std::vector<std::string>& f, CatalogueEntry& e) {
    if (f.size() < 6) return false;

    uint32_t schema;
    if (!ParseU32(f[0], schema)) return false;
    e.schema = static_cast<int>(schema);

    e.stage = f[1];
    e.hash = f[2];
    if (!ParseU64(f[3], e.bytecodeBytes)) return false;
    e.isDxbc = (f[4] == "1");
    if (!ParseU32(f[5], e.dxbcChunks)) return false;

    if (e.schema >= 2 && f.size() >= 15) {
        bool ok = true;
        ok &= ParseU32(f[6], e.smMajor);
        ok &= ParseU32(f[7], e.smMinor);
        ok &= ParseU32(f[8], e.cbufferCount);
        ok &= ParseU32(f[9], e.textureCount);
        ok &= ParseU32(f[10], e.samplerCount);
        ok &= ParseU32(f[11], e.uavCount);
        ok &= ParseU32(f[12], e.inputCount);
        ok &= ParseU32(f[13], e.outputCount);
        if (ok) {
            e.shapeHash = f[14];
            e.hasShape = true;
        }
        // If any of these failed to parse, the row still counts as a
        // valid (schema 1-equivalent) entry - hasShape just stays false.

        // Schema 4+ only - three more columns after shape_hash. Missing
        // or unparseable just leaves these at their zero default, same
        // "not recorded" convention as everything else here.
        if (e.schema >= 4 && f.size() >= 18) {
            uint32_t instr = 0, texInstr = 0, flow = 0;
            if (ParseU32(f[15], instr) && ParseU32(f[16], texInstr) && ParseU32(f[17], flow)) {
                e.instructionCount = instr;
                e.textureInstructionCount = texInstr;
                e.flowControlCount = flow;
            }
        }

        // Schema 5+ only - columns 18..21: pf_version, pf_status, pf_hash,
        // pf_instr. Schema 6 adds 22..23: pfc_version, pfc_hash. Anything
        // missing or unparseable leaves these empty ("not recorded").
        if (e.schema >= 5 && f.size() >= 22) {
            uint32_t pfInstr = 0;
            if (!f[19].empty() && !f[20].empty() && ParseU32(f[21], pfInstr)) {
                e.pfStatus = f[19];
                e.pfHash = f[20];
                e.pfInstr = pfInstr;
                if (e.schema >= 6 && f.size() >= 24) e.pfcHash = f[23];
            }
        }
    }
    return true;
}

} // namespace

LoadedCatalogue LoadShaderCatalogue(const std::wstring& targetFfxivFolder) {
    LoadedCatalogue result;
    fs::path p = fs::path(targetFfxivFolder) / L"Project6" / L"shader-catalogue.tsv";
    result.path = p.wstring();

    // The file's own content is guaranteed plain ASCII (stage codes, hex
    // hashes, decimal numbers) by the recorder that writes it, so a
    // narrow ifstream is correct here - only the path itself needs wide
    // handling, same as everywhere else in this app.
    std::ifstream in(p, std::ios::binary);
    if (!in) {
        result.loadError = L"No catalogue found yet - run FFXIV at least once with this installed first.";
        return result;
    }

    std::unordered_map<std::string, size_t> indexByKey; // stage|hash -> index into result.entries
    std::string line;
    bool first = true;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        if (first) {
            first = false;
            continue; // always the header line the recorder writes - never data
        }

        std::vector<std::string> fields = SplitTsvLine(line);
        CatalogueEntry e;
        if (!ParseRow(fields, e)) continue;

        ++result.rawRowCount;

        std::string key = e.stage + "|" + e.hash;
        auto it = indexByKey.find(key);
        if (it == indexByKey.end()) {
            indexByKey.emplace(key, result.entries.size());
            result.entries.push_back(std::move(e));
        } else if (e.schema > result.entries[it->second].schema) {
            // Same shader logged again later in the file (a separate
            // game launch, most likely) under a newer schema - upgrade
            // to it rather than keeping the earlier, less informative
            // row just because it came first. Comparing schema numbers
            // directly (not just a hasShape flag) matters here: a
            // schema-2/3 row and a schema-4 row both "have shape" in the
            // coarse sense, but only schema 4 carries the instruction-
            // level data added this pass - without this, the exact same
            // bug fixed last time for schema 1 vs 2/3 would just
            // resurface one level up. A higher schema never gets
            // downgraded by a later lower-schema re-log of the same
            // shader.
            result.entries[it->second] = std::move(e);
        }
    }

    // Group sizes for the flow-hash columns. Computed here, once, so the UI
    // just reads numbers. Only entries whose walker status is "ok" take part.
    std::unordered_map<std::string, uint32_t> flowCount, exactCount;
    for (const CatalogueEntry& e : result.entries) {
        if (e.pfStatus != "ok") continue;
        ++flowCount[e.stage + "|" + e.pfHash];
        ++exactCount[e.stage + "|" + e.shapeHash + "|" + e.pfHash + "|" + e.pfcHash];
    }
    for (CatalogueEntry& e : result.entries) {
        if (e.pfStatus != "ok") continue;
        e.flowGroupSize = flowCount[e.stage + "|" + e.pfHash];
        e.exactGroupSize = exactCount[e.stage + "|" + e.shapeHash + "|" + e.pfHash + "|" + e.pfcHash];
        ++result.flowHashedCount;
        if (e.flowGroupSize > 1) ++result.flowSharedCount;
    }
    result.flowDistinctCount = flowCount.size();

    result.loaded = true;
    return result;
}

} // namespace Project6
