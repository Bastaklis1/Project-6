// StringUtil.h
//
// Project 6 Companion talks to two different "string worlds" at once:
//   - ImGui's text buffers, which it treats as UTF-8 char*.
//   - Windows filesystem/COM APIs (std::filesystem, IFileOpenDialog),
//     which want native UTF-16 wchar_t* / std::wstring.
//
// InstallManager and FolderPicker use std::wstring internally end to end
// (the correct, codepage-safe choice for real filesystem paths). These two
// helpers are the only place UTF-8 <-> UTF-16 conversion happens, right at
// the ImGui UI boundary in App.cpp.
#pragma once
#include <string>
#include <Windows.h>

namespace Project6 {

inline std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    if (len <= 0) return std::wstring();
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), out.data(), len);
    return out;
}

inline std::string WideToUtf8(const std::wstring& s) {
    if (s.empty()) return std::string();
    int len = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return std::string();
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), out.data(), len, nullptr, nullptr);
    return out;
}

// Narrow-to-wide widen used only for diagnostic text that's already in the
// OS's ANSI codepage (std::error_code::message() — NOT UTF-8). Good enough
// for the English/ASCII system error strings this actually receives; see
// README "known rough edges" if this ever needs to be codepage-correct.
inline std::wstring AnsiToWideDiagnostic(const std::string& s) {
    return std::wstring(s.begin(), s.end());
}

} // namespace Project6
