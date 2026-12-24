#include "D3dxIniManager.h"

#include <Windows.h>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <cwctype>

namespace fs = std::filesystem;

namespace Project6 {

namespace {

IniLine ParseLine(const std::wstring& rawIn) {
    IniLine l;
    l.raw = rawIn;
    if (!l.raw.empty() && l.raw.back() == L'\r') l.raw.pop_back();

    const std::wstring& s = l.raw;
    size_t i = 0;
    while (i < s.size() && iswspace(static_cast<wint_t>(s[i]))) ++i;

    bool active = true;
    if (i < s.size() && s[i] == L';') {
        active = false;
        ++i;
        while (i < s.size() && iswspace(static_cast<wint_t>(s[i]))) ++i;
    }

    // Blank (after stripping a possible ';') or a section header - not a
    // key line either way.
    if (i >= s.size() || s[i] == L'[') return l;

    std::wstring rest = s.substr(i);
    size_t eq = rest.find(L'=');
    if (eq == std::wstring::npos) return l; // plain comment/documentation text

    std::wstring key = rest.substr(0, eq);
    while (!key.empty() && iswspace(static_cast<wint_t>(key.back()))) key.pop_back();
    if (key.empty()) return l;

    // Keys look like identifiers. Anything else (stray '=' inside a
    // documentation sentence, a URL, etc.) is left as plain, unparsed text
    // rather than misread as a setting.
    for (wchar_t c : key) {
        if (!iswalnum(static_cast<wint_t>(c)) && c != L'_') return l;
    }

    std::wstring value = rest.substr(eq + 1);
    while (!value.empty() && iswspace(static_cast<wint_t>(value.front()))) value.erase(value.begin());
    while (!value.empty() && iswspace(static_cast<wint_t>(value.back()))) value.pop_back();

    l.keyOriginal = key;
    l.key = key;
    std::transform(l.key.begin(), l.key.end(), l.key.begin(),
                    [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
    l.value = value;
    l.active = active;
    return l;
}

} // namespace

LoadedIni LoadD3dxIni(const std::wstring& targetPath) {
    LoadedIni result;
    fs::path p = fs::path(targetPath) / L"d3dx.ini";
    result.path = p.wstring();

    std::wifstream in(p);
    if (!in) {
        result.loadError = L"Could not open d3dx.ini in that folder.";
        return result;
    }

    std::wstring line;
    while (std::getline(in, line)) {
        result.lines.push_back(ParseLine(line));
    }
    result.loaded = true;
    return result;
}

int FindKeyLine(const LoadedIni& ini, const std::wstring& key) {
    std::wstring lowerKey = key;
    std::transform(lowerKey.begin(), lowerKey.end(), lowerKey.begin(),
                    [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
    for (size_t i = 0; i < ini.lines.size(); ++i) {
        if (ini.lines[i].key == lowerKey) return static_cast<int>(i);
    }
    return -1;
}

bool KeyExists(const LoadedIni& ini, const std::wstring& key) {
    return FindKeyLine(ini, key) >= 0;
}

std::wstring GetValue(const LoadedIni& ini, const std::wstring& key) {
    int idx = FindKeyLine(ini, key);
    if (idx < 0) return std::wstring();
    return ini.lines[idx].value;
}

bool SetValue(LoadedIni& ini, const std::wstring& key, const std::wstring& value) {
    int idx = FindKeyLine(ini, key);
    if (idx < 0) return false;

    IniLine& l = ini.lines[idx];
    l.raw = l.keyOriginal + L" = " + value;
    l.value = value;
    l.active = true;
    return true;
}

std::wstring ReplaceHotkeyToken(const std::wstring& currentValue, const std::wstring& newKeyToken) {
    size_t end = currentValue.find_last_not_of(L" \t");
    if (end == std::wstring::npos) return newKeyToken; // no existing tokens at all
    size_t lastSpace = currentValue.find_last_of(L" \t", end);
    if (lastSpace == std::wstring::npos) return newKeyToken; // only one token existed
    return currentValue.substr(0, lastSpace + 1) + newKeyToken;
}

std::wstring SerializeIni(const LoadedIni& ini) {
    std::wstring out;
    for (auto& l : ini.lines) {
        out += l.raw;
        out += L"\r\n";
    }
    return out;
}

bool SaveD3dxIni(const LoadedIni& ini) {
    std::wofstream out(ini.path);
    if (!out) return false;
    out << SerializeIni(ini);
    return true;
}

} // namespace Project6
