#include "CaptureIndex.h"

#include <algorithm>
#include <cctype>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <regex>

namespace fs = std::filesystem;

namespace Project6 {
namespace {

const std::regex kDrawCallFileRegex(
    R"(^(\d+)-(?:([a-z]{2})-)?([a-z]+\d+)(?:=(![A-Za-z]!))?(?:=([0-9a-f]+))?((?:-[a-z]+=[0-9a-f]+)+)\.(\w+)$)");
const std::regex kStageHashPairRegex(R"(([a-z]+)=([0-9a-f]+))");

std::string Lowercase(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(tolower(c));
    });
    return value;
}
} // namespace

std::wstring FindMostRecentFrameAnalysisFolder(const std::wstring& targetFfxivFolder) {
    std::error_code ec;
    fs::path target(targetFfxivFolder);
    std::wstring best;
    fs::file_time_type bestTime{};
    bool found = false;
    for (const auto& entry : fs::directory_iterator(target, ec)) {
        if (ec) break;
        std::error_code dirEc;
        if (!entry.is_directory(dirEc) || dirEc || entry.path().filename().wstring().rfind(L"FrameAnalysis-", 0) != 0) continue;
        std::error_code timeEc;
        const auto time = entry.last_write_time(timeEc);
        if (!timeEc && (!found || time > bestTime)) {
            bestTime = time;
            best = entry.path().wstring();
            found = true;
        }
    }
    return best;
}

LoadedCapture LoadFrameAnalysisCapture(const std::wstring& folderPath) {
    LoadedCapture result;
    result.folderPath = folderPath;
    std::error_code ec;
    const fs::path folder(folderPath);
    if (folderPath.empty() || !fs::exists(folder, ec) || !fs::is_directory(folder, ec)) {
        result.loadError = L"No FrameAnalysis folder found or selected.";
        return result;
    }

    std::unordered_map<std::string, size_t> drawIndexByNumber;
    for (const auto& entry : fs::directory_iterator(folder, ec)) {
        if (ec) break;
        std::error_code typeEc;
        if (entry.is_directory(typeEc) && !typeEc) {
            if (Lowercase(entry.path().filename().string()) == "deduped") {
                std::error_code dedupEc;
                for (const auto& deduped : fs::directory_iterator(entry.path(), dedupEc)) {
                    std::error_code fileEc;
                    if (!dedupEc && deduped.is_regular_file(fileEc) && !fileEc) ++result.dedupedResourceCount;
                }
            }
            continue;
        }
        std::smatch match;
        const std::string name = entry.path().filename().string();
        if (!std::regex_match(name, match, kDrawCallFileRegex)) continue;

        const std::string drawNumber = match[1].str();
        size_t drawIndex;
        auto existing = drawIndexByNumber.find(drawNumber);
        if (existing == drawIndexByNumber.end()) {
            drawIndex = result.drawCalls.size();
            drawIndexByNumber.emplace(drawNumber, drawIndex);
            result.drawCalls.push_back({ drawNumber, {}, {} });
        } else {
            drawIndex = existing->second;
        }
        CaptureDrawCall& draw = result.drawCalls[drawIndex];
        draw.resources.push_back({ match[2].str(), match[3].str(), match[4].str(), match[5].str(), entry.path().filename().wstring() });
        const std::string tail = match[6].str();
        for (auto it = std::sregex_iterator(tail.begin(), tail.end(), kStageHashPairRegex); it != std::sregex_iterator(); ++it) {
            const std::string stage = (*it)[1].str();
            const std::string hash = (*it)[2].str();
            draw.shaderHashes[stage] = hash;
            auto& draws = result.drawCallsByShaderHash[hash];
            if (std::find(draws.begin(), draws.end(), drawIndex) == draws.end()) draws.push_back(drawIndex);
        }
    }
    result.loaded = true;
    return result;
}

bool HasShaderCacheExport(const std::wstring& targetFfxivFolder, const std::string& hash,
    const std::string& stage, std::wstring* outPath) {
    const std::wstring hashW(hash.begin(), hash.end());
    const std::wstring stageW(stage.begin(), stage.end());
    const fs::path path = fs::path(targetFfxivFolder) / L"ShaderCache" / (hashW + L"-" + stageW + L"_replace.txt");
    std::error_code ec;
    if (!fs::exists(path, ec)) return false;
    if (outPath) *outPath = path.wstring();
    return true;
}

std::vector<std::string> GetPeerShaders(const std::wstring& folder, const std::string& hash) {
    std::vector<std::string> result;
    std::wifstream input(fs::path(folder) / L"ShaderUsage.txt");
    if (!input) return result;
    const std::wregex openTag(LR"rx(<\w+Shader hash="([0-9a-fA-F]+)">)rx");
    const std::wregex peerLine(LR"(<PeerShaders>([^<]*)</PeerShaders>)");
    const std::wstring target(hash.begin(), hash.end());
    bool inTarget = false;
    std::wstring line;
    while (std::getline(input, line)) {
        std::wsmatch match;
        if (std::regex_search(line, match, openTag)) { inTarget = (match[1].str() == target); continue; }
        if (!inTarget || !std::regex_search(line, match, peerLine)) continue;
        std::wstring token;
        for (wchar_t c : match[1].str()) {
            if (iswspace(c)) {
                if (!token.empty()) {
                    std::string peer;
                    for (wchar_t hashChar : token) peer.push_back(static_cast<char>(hashChar)); // peer hashes are ASCII hex
                    result.push_back(std::move(peer));
                    token.clear();
                }
            }
            else token.push_back(c);
        }
        if (!token.empty()) {
            std::string peer;
            for (wchar_t hashChar : token) peer.push_back(static_cast<char>(hashChar));
            result.push_back(std::move(peer));
        }
        break;
    }
    return result;
}

} // namespace Project6
