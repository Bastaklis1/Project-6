#include "InstallManager.h"
#include "StringUtil.h"

#include <Windows.h>
#include <bcrypt.h>
#include <filesystem>
#include <fstream>
#include <set>
#include <algorithm>
#include <cwctype>
#include <ctime>

namespace fs = std::filesystem;

namespace Project6 {

const wchar_t* kManifestFileName = L"project6-companion-manifest.txt";

namespace {

std::wstring CurrentUtcTimestamp() {
    std::time_t t = std::time(nullptr);
    std::tm tmUtc{};
    gmtime_s(&tmUtc, &t);
    wchar_t buf[32];
    swprintf_s(buf, L"%04d-%02d-%02dT%02d:%02d:%02dZ",
        tmUtc.tm_year + 1900, tmUtc.tm_mon + 1, tmUtc.tm_mday,
        tmUtc.tm_hour, tmUtc.tm_min, tmUtc.tm_sec);
    return buf;
}

// Same moment in time as CurrentUtcTimestamp(), but with no ':' - safe to
// use inside a folder name (Windows rejects ':' in path components).
std::wstring FilesystemSafeTimestamp() {
    std::time_t t = std::time(nullptr);
    std::tm tmUtc{};
    gmtime_s(&tmUtc, &t);
    wchar_t buf[24];
    swprintf_s(buf, L"%04d%02d%02d-%02d%02d%02d",
        tmUtc.tm_year + 1900, tmUtc.tm_mon + 1, tmUtc.tm_mday,
        tmUtc.tm_hour, tmUtc.tm_min, tmUtc.tm_sec);
    return buf;
}

// Raw VS build-output extensions - never part of a real 3DMigoto install,
// only present because "source" is a builds\x64\Release-style folder.
bool IsBuildArtifact(const fs::path& p) {
    static const std::set<std::wstring> skip = {
        L".obj", L".pdb", L".lib", L".exp", L".ilk", L".idb",
        L".iobj", L".ipdb", L".tlog", L".log", L".recipe"
    };
    std::wstring ext = p.extension().wstring();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                    [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return skip.count(ext) != 0;
}

// SHA-256 of a file's contents, via Windows' own CNG (bcrypt.dll) -
// ships with the OS since Vista, so this adds no new dependency. Returns
// an empty string on any failure (missing file, can't open it, API
// error) rather than throwing - callers treat "couldn't hash it" as its
// own case, not a crash.
std::wstring Sha256HexOfFile(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return std::wstring();

    BCRYPT_ALG_HANDLE hAlg = nullptr;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0))) {
        return std::wstring();
    }

    DWORD hashObjLen = 0, cbData = 0;
    BCryptGetProperty(hAlg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&hashObjLen), sizeof(hashObjLen), &cbData, 0);
    DWORD hashLen = 0;
    BCryptGetProperty(hAlg, BCRYPT_HASH_LENGTH, reinterpret_cast<PUCHAR>(&hashLen), sizeof(hashLen), &cbData, 0);

    std::vector<UCHAR> hashObj(hashObjLen > 0 ? hashObjLen : 256);
    BCRYPT_HASH_HANDLE hHash = nullptr;
    NTSTATUS createStatus = BCryptCreateHash(hAlg, &hHash, hashObj.data(),
                                              static_cast<ULONG>(hashObj.size()), nullptr, 0, 0);
    if (!BCRYPT_SUCCESS(createStatus)) {
        BCryptCloseAlgorithmProvider(hAlg, 0);
        return std::wstring();
    }

    std::vector<char> buf(1 << 16);
    while (f) {
        f.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        std::streamsize got = f.gcount();
        if (got > 0) {
            BCryptHashData(hHash, reinterpret_cast<PUCHAR>(buf.data()), static_cast<ULONG>(got), 0);
        }
    }

    std::vector<UCHAR> hash(hashLen > 0 ? hashLen : 32);
    NTSTATUS finishStatus = BCryptFinishHash(hHash, hash.data(), static_cast<ULONG>(hash.size()), 0);

    BCryptDestroyHash(hHash);
    BCryptCloseAlgorithmProvider(hAlg, 0);

    if (!BCRYPT_SUCCESS(finishStatus)) return std::wstring();

    static const wchar_t* kHex = L"0123456789abcdef";
    std::wstring out;
    out.reserve(hash.size() * 2);
    for (UCHAR b : hash) {
        out.push_back(kHex[(b >> 4) & 0xF]);
        out.push_back(kHex[b & 0xF]);
    }
    return out;
}

bool WriteManifest(const fs::path& targetDir,
                    const std::wstring& sourceUsed,
                    const std::vector<TrackedItem>& items) {
    std::wofstream out(targetDir / kManifestFileName);
    if (!out) return false;
    out << L"# Project6 Companion install manifest - do not edit by hand\n";
    out << L"# format version: 2\n";
    out << L"installed_at=" << CurrentUtcTimestamp() << L"\n";
    out << L"source=" << sourceUsed << L"\n";
    out << L"[files]\n";
    for (auto& item : items) {
        if (item.isDirectory) {
            out << item.relPath << L"\tDIR\n";
        } else {
            out << item.relPath << L"\tFILE\t" << item.sha256Hex << L"\n";
        }
    }
    return true;
}

// Returns false only on an actual read failure. A manifest that exists but
// is empty/malformed still returns true - the caller distinguishes "not
// installed" from "unreadable manifest" via manifestParseError/empty
// trackedEntries, not via this return value.
bool ReadManifest(const fs::path& targetDir, InstallInfo& info) {
    std::wifstream in(targetDir / kManifestFileName);
    if (!in) return false;

    std::wstring line;
    bool inFiles = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        if (line.empty() || line[0] == L'#') continue;
        if (line == L"[files]") { inFiles = true; continue; }

        if (!inFiles) {
            auto eq = line.find(L'=');
            if (eq == std::wstring::npos) continue;
            std::wstring key = line.substr(0, eq);
            std::wstring val = line.substr(eq + 1);
            if (key == L"installed_at") info.installedAtUtc = val;
            else if (key == L"source") info.sourceUsed = val;
            continue;
        }

        if (line.empty()) continue;

        TrackedItem item;
        size_t firstTab = line.find(L'\t');
        if (firstTab == std::wstring::npos) {
            // Format-version-1 manifest (pre-hash): bare relative path,
            // trailing '/' meant "directory". Handled gracefully rather
            // than treated as corrupt, though these entries have no hash
            // to verify against on Remove.
            if (line.back() == L'/') {
                item.isDirectory = true;
                item.relPath = line.substr(0, line.size() - 1);
            } else {
                item.relPath = line;
            }
        } else {
            item.relPath = line.substr(0, firstTab);
            std::wstring rest = line.substr(firstTab + 1);
            size_t secondTab = rest.find(L'\t');
            std::wstring typeTag = (secondTab == std::wstring::npos) ? rest : rest.substr(0, secondTab);
            if (typeTag == L"DIR") {
                item.isDirectory = true;
            } else if (typeTag == L"FILE" && secondTab != std::wstring::npos) {
                item.sha256Hex = rest.substr(secondTab + 1);
            }
        }
        if (!item.relPath.empty()) info.trackedEntries.push_back(item);
    }
    return true;
}

} // namespace

bool LooksLikeFFXIVFolder(const std::wstring& path) {
    std::error_code ec;
    return fs::exists(fs::path(path) / L"ffxiv_dx11.exe", ec);
}

bool LooksLike3DMigotoBuildOutput(const std::wstring& path) {
    std::error_code ec;
    return fs::exists(fs::path(path) / L"d3d11.dll", ec);
}

InstallInfo DetectInstall(const std::wstring& targetPath) {
    InstallInfo info;
    std::error_code ec;
    fs::path target(targetPath);

    if (!fs::exists(target / kManifestFileName, ec)) {
        return info; // nothing tracked here - not an error, not installed
    }
    if (!ReadManifest(target, info)) {
        info.manifestParseError = true;
        return info;
    }
    if (info.trackedEntries.empty()) {
        // Install refuses to write a manifest with zero tracked entries
        // (see InstallCore) - so a manifest that exists but has none is
        // not "installed with nothing to show for it", it's a manifest
        // that's been hand-edited, truncated, or otherwise gone wrong.
        info.manifestParseError = true;
        return info;
    }
    info.installed = true;
    return info;
}

OpResult InstallCore(const std::wstring& sourcePath,
                      const std::wstring& targetPath,
                      std::vector<std::wstring>* logLines) {
    OpResult result;
    auto log = [&](const std::wstring& s) { if (logLines) logLines->push_back(s); };

    std::error_code ec;
    fs::path source(sourcePath);
    fs::path target(targetPath);

    if (!fs::exists(source, ec) || !fs::is_directory(source, ec)) {
        result.message = L"Source folder does not exist.";
        return result;
    }
    if (!fs::exists(target, ec) || !fs::is_directory(target, ec)) {
        result.message = L"Target folder does not exist.";
        return result;
    }

    // Windows' underlying file-copy silently no-ops when source and
    // destination are literally the same file: no write happens, no
    // error either, and no mtime change - it just looks like a copy that
    // "succeeded" while doing nothing. Refuse this loudly instead.
    std::error_code eqEc;
    if (fs::equivalent(source, target, eqEc) && !eqEc) {
        result.message = L"Source and target are the same folder - refusing to install "
                          L"(this would silently do nothing on Windows, file by file, "
                          L"while still logging as if it worked). Pick a different source folder.";
        return result;
    }

    // A previous Project 6 install here gets cleaned up first, not
    // refused - we tracked exactly what it consists of and can
    // hash-verify it, so this is a "Reinstall", not a fresh unknown.
    InstallInfo existing = DetectInstall(targetPath);
    if (existing.manifestParseError) {
        result.message = std::wstring(L"A manifest exists here but couldn't be read cleanly - ") +
                          L"not installing on top of it. Check " + kManifestFileName + L" by hand.";
        return result;
    }
    if (existing.installed) {
        log(L"Found a previous Project 6 install here - removing it first, then reinstalling.");
        std::vector<std::wstring> removeLog;
        OpResult removeResult = RemoveCore(targetPath, &removeLog);
        for (auto& l : removeLog) log(l);
        if (!removeResult.success) {
            result.message = L"Could not fully remove the previous install, so the new install "
                              L"did not proceed: " + removeResult.message;
            return result;
        }
        log(L"Previous install cleared. Proceeding with a fresh install.");
    }

    fs::path archiveDir;
    bool archiveDirReady = false;
    std::wstring runTimestampSafe = FilesystemSafeTimestamp();
    std::wstring archiveFolderName = L"Project6_PreviousFiles_" + runTimestampSafe;

    auto ensureArchiveDir = [&]() -> bool {
        if (archiveDirReady) return true;
        archiveDir = target / archiveFolderName;
        std::error_code mkEc;
        fs::create_directories(archiveDir, mkEc);
        archiveDirReady = !mkEc;
        if (!archiveDirReady) {
            log(L"Could not create an archive folder for unrecognized existing files: " +
                AnsiToWideDiagnostic(mkEc.message()));
        }
        return archiveDirReady;
    };

    std::vector<TrackedItem> trackedItems;
    std::vector<fs::path> createdDirs;

    for (auto it = fs::recursive_directory_iterator(
             source, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator();
         it.increment(ec)) {

        const fs::path p = it->path();
        std::error_code relEc;
        fs::path rel = fs::relative(p, source, relEc);
        if (relEc) continue;

        std::error_code typeEc;
        bool isDir = it->is_directory(typeEc);
        if (typeEc) continue;

        fs::path destPath = target / rel;

        if (isDir) {
            std::error_code existsEc;
            if (!fs::exists(destPath, existsEc)) {
                std::error_code createEc;
                fs::create_directories(destPath, createEc);
                if (!createEc) createdDirs.push_back(destPath);
                else log(L"Could not create folder " + rel.wstring() + L": " +
                         AnsiToWideDiagnostic(createEc.message()));
            }
            // Directories that already exist are left exactly as-is and
            // never tracked - could well be a real ShaderFixes full of
            // your actual mods, not ours to touch or claim.
            continue;
        }

        if (IsBuildArtifact(p)) continue;

        std::wstring relStr = rel.wstring();
        std::error_code destExistsEc;
        bool destExists = fs::exists(destPath, destExistsEc);

        if (relStr == L"d3dx.ini" && destExists) {
            log(L"Kept your existing d3dx.ini - not overwritten, not archived. "
                L"This is live config, treated differently from everything else on purpose.");
            continue;
        }

        if (destExists) {
            // Any previous Project 6 install was already cleared above,
            // so anything still here is something this app has no record
            // of creating - preserve it rather than guess what it is.
            if (!ensureArchiveDir()) {
                log(L"Leaving existing " + relStr + L" in place and skipping it (could not "
                    L"archive it first, so not overwriting it either).");
                continue;
            }
            fs::path archiveDest = archiveDir / rel;
            std::error_code archMkEc;
            fs::create_directories(archiveDest.parent_path(), archMkEc);
            std::error_code moveEc;
            fs::rename(destPath, archiveDest, moveEc);
            if (moveEc) {
                // rename() can fail across volumes/junctions - fall back
                // to copy-then-delete rather than silently give up.
                std::error_code copyEc2;
                fs::copy_file(destPath, archiveDest, fs::copy_options::overwrite_existing, copyEc2);
                if (copyEc2) {
                    log(L"Could not archive existing " + relStr + L": " +
                        AnsiToWideDiagnostic(copyEc2.message()) +
                        L" - leaving it in place and skipping this file.");
                    continue;
                }
                std::error_code delEc;
                fs::remove(destPath, delEc);
            }
            log(L"Archived an unrecognized existing " + relStr + L" to " +
                archiveFolderName + L"\\" + relStr +
                L" (not something Project 6 put there, so it's kept, not deleted).");
        }

        std::error_code copyEc;
        fs::copy_file(p, destPath, fs::copy_options::overwrite_existing, copyEc);
        if (copyEc) {
            log(L"Failed to copy " + relStr + L": " + AnsiToWideDiagnostic(copyEc.message()));
            continue;
        }

        TrackedItem item;
        item.relPath = relStr;
        item.sha256Hex = Sha256HexOfFile(destPath);
        if (item.sha256Hex.empty()) {
            log(L"Copied " + relStr + L" but could not checksum it - Remove will still "
                L"delete it later, just without the extra verification.");
        }
        trackedItems.push_back(item);
    }
    if (ec) {
        log(L"Stopped walking the source folder early: " + AnsiToWideDiagnostic(ec.message()));
    }

    for (auto& d : createdDirs) {
        std::error_code relEc;
        fs::path rel = fs::relative(d, target, relEc);
        if (relEc) continue;
        std::wstring s = rel.wstring();
        if (s.empty()) continue;
        TrackedItem item;
        item.relPath = s;
        item.isDirectory = true;
        trackedItems.push_back(item);
    }

    if (trackedItems.empty()) {
        result.message = L"Nothing was copied - the source folder looks empty, "
                          L"or contained only build artifacts.";
        return result;
    }

    if (!WriteManifest(target, sourcePath, trackedItems)) {
        result.message = L"Files were copied, but the manifest could not be written. "
                          L"Treat this as NOT cleanly installed - Project 6 Companion "
                          L"won't be able to track or remove what it just did.";
        return result;
    }

    size_t fileCount = 0, dirCount = 0;
    for (auto& t : trackedItems) (t.isDirectory ? dirCount : fileCount)++;

    result.success = true;
    result.message = L"Installed - " + std::to_wstring(fileCount) + L" file(s), " +
                      std::to_wstring(dirCount) + L" new folder(s) tracked.";
    return result;
}

OpResult RemoveCore(const std::wstring& targetPath, std::vector<std::wstring>* logLines) {
    OpResult result;
    auto log = [&](const std::wstring& s) { if (logLines) logLines->push_back(s); };

    fs::path target(targetPath);

    InstallInfo info = DetectInstall(targetPath);
    if (info.manifestParseError) {
        result.message = L"Manifest exists but couldn't be read cleanly - "
                          L"not removing anything automatically. Check "
                          L"project6-companion-manifest.txt by hand.";
        return result;
    }
    if (!info.installed) {
        result.message = L"Nothing tracked as installed here.";
        return result;
    }

    size_t filesRemoved = 0, filesAlreadyMissing = 0, filesFailedToRemove = 0, filesSkippedChanged = 0;
    std::vector<const TrackedItem*> dirEntries;

    for (auto& item : info.trackedEntries) {
        if (item.isDirectory) { dirEntries.push_back(&item); continue; }

        fs::path p = target / item.relPath;
        std::error_code existsEc;
        if (!fs::exists(p, existsEc)) {
            ++filesAlreadyMissing;
            log(L"Already missing, skipped: " + item.relPath);
            continue;
        }

        if (!item.sha256Hex.empty()) {
            std::wstring currentHash = Sha256HexOfFile(p);
            if (currentHash.empty()) {
                // Couldn't verify - e.g. locked by another process.
                // Safer to treat as "not removed" than to delete blind.
                ++filesFailedToRemove;
                log(L"Could not verify " + item.relPath + L" before removing it (couldn't "
                    L"read it to checksum) - leaving it in place. Is it open elsewhere?");
                continue;
            }
            if (currentHash != item.sha256Hex) {
                ++filesSkippedChanged;
                log(L"NOT removing " + item.relPath + L" - its contents no longer match what "
                    L"Project 6 installed. Something else may be using this filename now. "
                    L"Delete it yourself if you're sure it's safe to.");
                continue;
            }
        }
        // Entries with no recorded hash (older manifest format) fall
        // through to a plain existence-based removal, same as before.

        std::error_code removeEc;
        fs::remove(p, removeEc);
        if (removeEc) {
            ++filesFailedToRemove;
            log(L"COULD NOT remove " + item.relPath + L": " + AnsiToWideDiagnostic(removeEc.message()) +
                L" (often means the file is in use - is FFXIV running?)");
        } else {
            ++filesRemoved;
        }
    }

    // Only remove directories Install created, and only if still empty -
    // this is what keeps Remove from ever touching a mod you dropped into
    // ShaderFixes after installing. Two passes so a parent that becomes
    // empty only after its child directory is removed still gets cleaned;
    // a dir removed in pass 0 simply won't exist by pass 1, so this can't
    // double-count.
    size_t dirsRemoved = 0;
    for (int pass = 0; pass < 2; ++pass) {
        for (auto rit = dirEntries.rbegin(); rit != dirEntries.rend(); ++rit) {
            const std::wstring& name = (*rit)->relPath;
            if (name.empty()) continue;

            fs::path p = target / name;
            std::error_code existsEc;
            if (!fs::exists(p, existsEc)) continue;

            std::error_code emptyEc;
            if (fs::is_empty(p, emptyEc) && !emptyEc) {
                std::error_code removeEc;
                fs::remove(p, removeEc);
                if (!removeEc) ++dirsRemoved;
                else log(L"Could not remove folder " + name + L": " +
                         AnsiToWideDiagnostic(removeEc.message()));
            } else if (pass == 1) {
                log(L"Kept " + name + L" - not empty (contains files added after install).");
            }
        }
    }

    // Leave the manifest in place if anything wasn't cleanly removed -
    // that's the honest record of what's still actually sitting in the
    // target folder, and it's what lets a re-run find those same items
    // again instead of losing track of them.
    size_t blockers = filesFailedToRemove + filesSkippedChanged;
    if (blockers == 0) {
        std::error_code removeManifestEc;
        fs::remove(target / kManifestFileName, removeManifestEc);
        if (removeManifestEc) {
            ++blockers;
            log(L"Could not remove the manifest file itself: " +
                AnsiToWideDiagnostic(removeManifestEc.message()));
        }
    } else {
        log(L"Leaving the manifest in place - " + std::to_wstring(blockers) +
            L" item(s) above weren't removed. Close anything that might have them open "
            L"(FFXIV itself, most likely), decide by hand about anything flagged as changed, "
            L"then run Remove again.");
    }

    result.success = (blockers == 0);
    result.message = L"Removed " + std::to_wstring(filesRemoved) + L" file(s), " +
                      std::to_wstring(dirsRemoved) + L" folder(s)";
    if (filesAlreadyMissing > 0) {
        result.message += L", " + std::to_wstring(filesAlreadyMissing) + L" already missing";
    }
    if (filesSkippedChanged > 0) {
        result.message += L", " + std::to_wstring(filesSkippedChanged) + L" left alone (changed since install)";
    }
    if (filesFailedToRemove > 0) {
        result.message += L", " + std::to_wstring(filesFailedToRemove) + L" FAILED";
    }
    result.message += (blockers > 0) ? L" - see log for details." : L".";
    return result;
}

std::wstring GetBundledPayloadDir() {
    wchar_t buf[MAX_PATH];
    DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        // Couldn't resolve the exe's own path (very unlikely) - fall back
        // to a relative path rather than fail outright; App.cpp's
        // validity check will just report "not found" if this is wrong.
        return L"Payload\\3DMigoto";
    }
    fs::path exeDir = fs::path(std::wstring(buf, len)).parent_path();
    return (exeDir / L"Payload" / L"3DMigoto").wstring();
}

void EnsureBundledPayloadDirExists() {
    std::error_code ec;
    fs::path dir(GetBundledPayloadDir());
    if (fs::exists(dir, ec)) return; // never touch it once it exists, populated or not

    fs::create_directories(dir, ec);
    if (ec) return; // best-effort - App.cpp's UI just won't find anything valid there

    std::wofstream readme(dir / L"README.txt");
    if (readme) {
        readme <<
            L"Drop your built 3DMigoto output here - the same files that would be\r\n"
            L"in builds\\x64\\Release after building a 3DMigoto fork - and Project 6\r\n"
            L"Companion will pick this folder up automatically as the install\r\n"
            L"source. No need to use Browse once this is populated.\r\n"
            L"\r\n"
            L"This is a placeholder for now: Project 6 doesn't have a packaged\r\n"
            L"release build to ship here yet, so this folder starts empty. Once it\r\n"
            L"does, a real build will land here as part of the release/repo instead\r\n"
            L"of you needing to do this by hand.\r\n";
    }
}

} // namespace Project6
