// Reads a 3DMigoto FrameAnalysis folder and ShaderCache exports, correlating
// them solely by the hashes 3DMigoto already emits in filenames.
#pragma once

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

namespace Project6 {

struct CaptureResource {
    std::string ownerStage;
    std::string slot;
    std::string flag;
    std::string resourceHash;
    std::wstring fileName;
};

struct CaptureDrawCall {
    std::string drawNumber;
    std::unordered_map<std::string, std::string> shaderHashes;
    std::vector<CaptureResource> resources;
};

struct LoadedCapture {
    bool loaded = false;
    std::wstring loadError;
    std::wstring folderPath;
    std::vector<CaptureDrawCall> drawCalls;
    std::unordered_map<std::string, std::vector<size_t>> drawCallsByShaderHash;
    size_t dedupedResourceCount = 0;
};

std::wstring FindMostRecentFrameAnalysisFolder(const std::wstring& targetFfxivFolder);
LoadedCapture LoadFrameAnalysisCapture(const std::wstring& folderPath);
bool HasShaderCacheExport(const std::wstring& targetFfxivFolder,
    const std::string& hash, const std::string& stage, std::wstring* outPath);
std::vector<std::string> GetPeerShaders(const std::wstring& folder, const std::string& hash);

} // namespace Project6
