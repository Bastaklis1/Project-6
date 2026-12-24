// InstallManager.h
//
// Owns the actual install/detect/remove logic for 3DMigoto's core files.
// Deliberately source-folder -> target-folder, not "bundled inside the
// app": Project 6 Companion doesn't embed a prebuilt d3d11.dll (this app
// can't produce a compiled Windows binary itself), so it asks for the
// folder your own 3DMigoto build already put its output in, and mirrors
// that into the FFXIV game folder. See README.md for the reasoning.
//
// Two different kinds of "there's already a file here" get handled
// differently, on purpose:
//   - A previous Project 6 install (we have a manifest, we know exactly
//     what we put there, and can hash-verify it's still what we put
//     there) - Install cleans that up itself and proceeds, rather than
//     making you run Remove by hand first.
//   - An unrecognized file with no manifest behind it - could be a
//     leftover from a manual install, could be an unrelated program using
//     the same filename (a renamed ReShade DLL is a real example of
//     this). Never silently overwritten or deleted: it gets archived
//     aside first. d3dx.ini is the one exception to this - see below.
#pragma once
#include <string>
#include <vector>

namespace Project6 {

// One thing Install tracked as its own, relative to the target folder.
// Files carry a SHA-256 of what was actually written, checked again by
// Remove before deletion - if the file on disk no longer matches, Remove
// leaves it alone rather than assuming it's still safe to delete just
// because the path matches. sha256Hex is empty for directories, and for
// file entries read from an older manifest that predates hashing.
struct TrackedItem {
    std::wstring relPath;
    bool isDirectory = false;
    std::wstring sha256Hex;
};

// What DetectInstall() reports about a target folder.
struct InstallInfo {
    bool installed = false;
    bool manifestParseError = false;
    std::wstring installedAtUtc;
    std::wstring sourceUsed;
    std::vector<TrackedItem> trackedEntries;
};

struct OpResult {
    bool success = false;
    std::wstring message;
};

// Cheap sanity checks, not full validation - just enough to warn early if
// a picked folder is obviously the wrong one.
bool LooksLikeFFXIVFolder(const std::wstring& path);          // has ffxiv_dx11.exe
bool LooksLike3DMigotoBuildOutput(const std::wstring& path);  // has d3d11.dll

// Reads the manifest (if any) from targetPath. installed == false and all
// other fields default-empty means "nothing tracked here" - NOT the same
// as manifestParseError, which means "something's there but unreadable,
// go look by hand before trusting Install/Remove on this folder."
InstallInfo DetectInstall(const std::wstring& targetPath);

// Copies 3DMigoto's core files from sourcePath into targetPath, skipping
// raw build artifacts (.obj/.pdb/.lib/etc.) and never overwriting an
// existing d3dx.ini (your live settings are preserved, not tracked, not
// touched by Remove either - this is deliberately different from how
// every other file collision is handled, since overwriting or archiving
// away a config file you're actively tuning is a real loss in a way that
// archiving a binary isn't).
//
// If targetPath already has a Project 6 manifest, this performs an
// internal Remove of that previous install first (hash-verified, same as
// a manual Remove) and only then proceeds - a "Reinstall" in effect,
// rather than refusing outright. If that internal removal can't fully
// complete (a locked file, most likely), Install stops before writing
// anything new and reports exactly what blocked it.
//
// Any other pre-existing file this would overwrite - one Install has no
// record of ever having created - gets moved into a timestamped
// Project6_PreviousFiles_<...>\ folder at the target root first, rather
// than being silently replaced. This is a one-way archive: Remove will
// never look inside it or restore from it automatically.
//
// Every file actually written and every directory actually created gets
// recorded in a manifest dropped into targetPath, files with a SHA-256 of
// what was written, so Remove can undo exactly this and verify it's still
// safe to.
OpResult InstallCore(const std::wstring& sourcePath,
                      const std::wstring& targetPath,
                      std::vector<std::wstring>* logLines);

// Deletes what the manifest in targetPath says Install put there - but
// only after confirming each file's current SHA-256 still matches what
// was recorded at install time. A mismatch means something else has
// touched or replaced that file since - Remove leaves it alone and says
// so, rather than deleting it just because the path matches. (Entries
// from an older, pre-hash manifest have no recorded hash to check against
// and fall back to the old path-only behavior.) Directories are only
// removed if they're still empty - anything you or a mod dropped into
// ShaderFixes/ShaderCache afterward is left alone on purpose. The
// manifest itself is only deleted once everything else it lists has
// actually been removed or confirmed already gone.
OpResult RemoveCore(const std::wstring& targetPath,
                     std::vector<std::wstring>* logLines);

extern const wchar_t* kManifestFileName;

// Where this app looks for a pre-packaged 3DMigoto build, once Project 6
// actually ships one alongside the exe: <folder containing this exe>\
// Payload\3DMigoto. Nothing is bundled there yet - today this is just an
// empty folder (created on first run) to drop a build into for testing,
// so Install has somewhere sensible to default to instead of requiring
// Browse every time. Computed from the running exe's own path via
// GetModuleFileNameW, not the current working directory, so it's correct
// regardless of how/where the exe gets launched from.
std::wstring GetBundledPayloadDir();

// Creates GetBundledPayloadDir() (with a short explanatory README.txt
// inside) if it doesn't exist yet. Never touches it if it already exists,
// whether populated or still empty - safe to call on every startup.
void EnsureBundledPayloadDirExists();

} // namespace Project6
