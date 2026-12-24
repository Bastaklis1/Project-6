// D3dxIniManager.h
//
// Reads and writes a target folder's actual, live d3dx.ini - the real
// config 3DMigoto reads, not the Payload template. Line-preserving by
// design: the file is kept as a list of raw lines, and editing a known
// setting rewrites exactly that one line. Every other line - every
// comment, every piece of the command-list scripting system, every
// section this app doesn't specifically model - is written back
// unchanged, byte for byte. This app never tries to be the only way to
// edit d3dx.ini; it's a normal text file and stays one, so anyone who
// wants to hand-edit it directly still can, same as always.
#pragma once
#include <string>
#include <vector>

namespace Project6 {

// One line of the file. key/keyOriginal/value are only populated when the
// line - with or without a leading ';' - parses as "key = value"; active
// is false when it's commented out. Every other line (comments, blank
// lines, section headers, anything not shaped like a key) has an empty
// key and is never touched.
struct IniLine {
    std::wstring raw;
    std::wstring key;         // lowercased, for lookups
    std::wstring keyOriginal; // exact spelling/case as it appears in the file
    std::wstring value;
    bool active = false;
};

struct LoadedIni {
    bool loaded = false;
    std::wstring loadError;
    std::wstring path;
    std::vector<IniLine> lines;
};

// Reads targetPath\d3dx.ini. Read-only - never modifies anything on disk.
LoadedIni LoadD3dxIni(const std::wstring& targetPath);

// -1 if the key doesn't appear anywhere in the file, active or commented.
// The first occurrence wins if a key appears more than once - every
// curated key this app actually exposes has been checked against the
// real template to confirm it's unique before being wired up, so this
// ambiguity is a known, accepted limitation for anything added later
// without the same check, not an oversight here.
int FindKeyLine(const LoadedIni& ini, const std::wstring& key);

bool KeyExists(const LoadedIni& ini, const std::wstring& key);
std::wstring GetValue(const LoadedIni& ini, const std::wstring& key);

// Rewrites exactly the one line for `key` (uncommenting it first if it
// was commented out) with a plain "key = value" line, using the file's
// own original spelling/case for the key. Every other line, including
// this line's own original spacing style, is otherwise untouched. No-op
// (returns false) if the key isn't found at all - this never invents a
// new line for a setting the file doesn't already contain.
bool SetValue(LoadedIni& ini, const std::wstring& key, const std::wstring& value);

// 3DMigoto's hotkey values aren't just a single key - they can carry
// modifier/exclusion tokens before the actual trigger key, e.g.
// "NO_MODIFIERS NO_VK_DECIMAL VK_ADD" (the last two tokens disambiguate
// this from a *different* action bound to VK_DECIMAL+VK_ADD together).
// Rebinding "which key does this" should change only that last token and
// leave whatever modifier/exclusion rules were already there alone - a
// naive whole-value replace would silently drop that disambiguation and
// could make two different actions collide. Returns currentValue
// unchanged (with newKeyToken as the only token) if currentValue was
// empty.
std::wstring ReplaceHotkeyToken(const std::wstring& currentValue, const std::wstring& newKeyToken);

// Serializes the current in-memory lines back to text, CRLF-joined,
// matching the file's original line-ending convention.
std::wstring SerializeIni(const LoadedIni& ini);

// Writes SerializeIni(ini) to ini.path.
bool SaveD3dxIni(const LoadedIni& ini);

} // namespace Project6
