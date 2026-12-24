#include "HotkeyCapture.h"
#include "StringUtil.h"

#include "../ThirdPartyLibs/imgui-lib/imgui/imgui.h"

#include <cwctype>

namespace Project6 {

namespace {

struct KeyMapping {
    ImGuiKey key;
    const wchar_t* vkToken; // the exact Win32 VK_ macro name 3DMigoto's ini parser expects
};

// Deliberately not exhaustive: gamepad buttons, mouse buttons, and the
// couple of keypad keys with no real standalone Win32 VK_ constant
// (Keypad Enter and Keypad Equal) are left out entirely rather than
// mapped to something approximate - if a key isn't listed here, this app
// simply never treats it as a valid capture.
const KeyMapping kKeyMap[] = {
    { ImGuiKey_Tab, L"VK_TAB" },
    { ImGuiKey_LeftArrow, L"VK_LEFT" }, { ImGuiKey_RightArrow, L"VK_RIGHT" },
    { ImGuiKey_UpArrow, L"VK_UP" }, { ImGuiKey_DownArrow, L"VK_DOWN" },
    { ImGuiKey_PageUp, L"VK_PRIOR" }, { ImGuiKey_PageDown, L"VK_NEXT" },
    { ImGuiKey_Home, L"VK_HOME" }, { ImGuiKey_End, L"VK_END" },
    { ImGuiKey_Insert, L"VK_INSERT" }, { ImGuiKey_Delete, L"VK_DELETE" },
    { ImGuiKey_Backspace, L"VK_BACK" }, { ImGuiKey_Space, L"VK_SPACE" }, { ImGuiKey_Enter, L"VK_RETURN" },
    { ImGuiKey_LeftCtrl, L"VK_LCONTROL" }, { ImGuiKey_RightCtrl, L"VK_RCONTROL" },
    { ImGuiKey_LeftShift, L"VK_LSHIFT" }, { ImGuiKey_RightShift, L"VK_RSHIFT" },
    { ImGuiKey_LeftAlt, L"VK_LMENU" }, { ImGuiKey_RightAlt, L"VK_RMENU" },
    { ImGuiKey_LeftSuper, L"VK_LWIN" }, { ImGuiKey_RightSuper, L"VK_RWIN" },
    { ImGuiKey_Menu, L"VK_APPS" },
    { ImGuiKey_0, L"VK_0" }, { ImGuiKey_1, L"VK_1" }, { ImGuiKey_2, L"VK_2" }, { ImGuiKey_3, L"VK_3" },
    { ImGuiKey_4, L"VK_4" }, { ImGuiKey_5, L"VK_5" }, { ImGuiKey_6, L"VK_6" }, { ImGuiKey_7, L"VK_7" },
    { ImGuiKey_8, L"VK_8" }, { ImGuiKey_9, L"VK_9" },
    { ImGuiKey_A, L"VK_A" }, { ImGuiKey_B, L"VK_B" }, { ImGuiKey_C, L"VK_C" }, { ImGuiKey_D, L"VK_D" },
    { ImGuiKey_E, L"VK_E" }, { ImGuiKey_F, L"VK_F" }, { ImGuiKey_G, L"VK_G" }, { ImGuiKey_H, L"VK_H" },
    { ImGuiKey_I, L"VK_I" }, { ImGuiKey_J, L"VK_J" }, { ImGuiKey_K, L"VK_K" }, { ImGuiKey_L, L"VK_L" },
    { ImGuiKey_M, L"VK_M" }, { ImGuiKey_N, L"VK_N" }, { ImGuiKey_O, L"VK_O" }, { ImGuiKey_P, L"VK_P" },
    { ImGuiKey_Q, L"VK_Q" }, { ImGuiKey_R, L"VK_R" }, { ImGuiKey_S, L"VK_S" }, { ImGuiKey_T, L"VK_T" },
    { ImGuiKey_U, L"VK_U" }, { ImGuiKey_V, L"VK_V" }, { ImGuiKey_W, L"VK_W" }, { ImGuiKey_X, L"VK_X" },
    { ImGuiKey_Y, L"VK_Y" }, { ImGuiKey_Z, L"VK_Z" },
    { ImGuiKey_F1, L"VK_F1" }, { ImGuiKey_F2, L"VK_F2" }, { ImGuiKey_F3, L"VK_F3" }, { ImGuiKey_F4, L"VK_F4" },
    { ImGuiKey_F5, L"VK_F5" }, { ImGuiKey_F6, L"VK_F6" }, { ImGuiKey_F7, L"VK_F7" }, { ImGuiKey_F8, L"VK_F8" },
    { ImGuiKey_F9, L"VK_F9" }, { ImGuiKey_F10, L"VK_F10" }, { ImGuiKey_F11, L"VK_F11" }, { ImGuiKey_F12, L"VK_F12" },
    { ImGuiKey_F13, L"VK_F13" }, { ImGuiKey_F14, L"VK_F14" }, { ImGuiKey_F15, L"VK_F15" }, { ImGuiKey_F16, L"VK_F16" },
    { ImGuiKey_F17, L"VK_F17" }, { ImGuiKey_F18, L"VK_F18" }, { ImGuiKey_F19, L"VK_F19" }, { ImGuiKey_F20, L"VK_F20" },
    { ImGuiKey_F21, L"VK_F21" }, { ImGuiKey_F22, L"VK_F22" }, { ImGuiKey_F23, L"VK_F23" }, { ImGuiKey_F24, L"VK_F24" },
    { ImGuiKey_Apostrophe, L"VK_OEM_7" }, { ImGuiKey_Comma, L"VK_OEM_COMMA" }, { ImGuiKey_Minus, L"VK_OEM_MINUS" },
    { ImGuiKey_Period, L"VK_OEM_PERIOD" }, { ImGuiKey_Slash, L"VK_OEM_2" }, { ImGuiKey_Semicolon, L"VK_OEM_1" },
    { ImGuiKey_Equal, L"VK_OEM_PLUS" }, { ImGuiKey_LeftBracket, L"VK_OEM_4" }, { ImGuiKey_Backslash, L"VK_OEM_5" },
    { ImGuiKey_RightBracket, L"VK_OEM_6" }, { ImGuiKey_GraveAccent, L"VK_OEM_3" }, { ImGuiKey_Oem102, L"VK_OEM_102" },
    { ImGuiKey_CapsLock, L"VK_CAPITAL" }, { ImGuiKey_ScrollLock, L"VK_SCROLL" }, { ImGuiKey_NumLock, L"VK_NUMLOCK" },
    { ImGuiKey_PrintScreen, L"VK_SNAPSHOT" }, { ImGuiKey_Pause, L"VK_PAUSE" },
    { ImGuiKey_Keypad0, L"VK_NUMPAD0" }, { ImGuiKey_Keypad1, L"VK_NUMPAD1" }, { ImGuiKey_Keypad2, L"VK_NUMPAD2" },
    { ImGuiKey_Keypad3, L"VK_NUMPAD3" }, { ImGuiKey_Keypad4, L"VK_NUMPAD4" }, { ImGuiKey_Keypad5, L"VK_NUMPAD5" },
    { ImGuiKey_Keypad6, L"VK_NUMPAD6" }, { ImGuiKey_Keypad7, L"VK_NUMPAD7" }, { ImGuiKey_Keypad8, L"VK_NUMPAD8" },
    { ImGuiKey_Keypad9, L"VK_NUMPAD9" },
    { ImGuiKey_KeypadDecimal, L"VK_DECIMAL" }, { ImGuiKey_KeypadDivide, L"VK_DIVIDE" },
    { ImGuiKey_KeypadMultiply, L"VK_MULTIPLY" }, { ImGuiKey_KeypadSubtract, L"VK_SUBTRACT" },
    { ImGuiKey_KeypadAdd, L"VK_ADD" },
    { ImGuiKey_AppBack, L"VK_BROWSER_BACK" }, { ImGuiKey_AppForward, L"VK_BROWSER_FORWARD" },
};

std::string g_activeCaptureId; // empty = nothing currently listening

std::wstring UpperCopy(const std::wstring& s) {
    std::wstring out = s;
    for (auto& c : out) c = static_cast<wchar_t>(towupper(static_cast<wint_t>(c)));
    return out;
}

} // namespace

std::string DisplayNameForVkToken(const std::wstring& vkTokenIn) {
    if (vkTokenIn.empty()) return "(unset)";
    std::wstring upperToken = UpperCopy(vkTokenIn);
    for (auto& m : kKeyMap) {
        if (UpperCopy(m.vkToken) == upperToken) {
            const char* name = ImGui::GetKeyName(m.key);
            if (name && *name) return std::string(name);
        }
    }
    std::string raw = WideToUtf8(vkTokenIn);
    if (raw.rfind("VK_", 0) == 0) return raw.substr(3);
    return raw;
}

bool DrawHotkeyCaptureButton(const char* captureId, const char* keyLabel, std::wstring* newVkToken) {
    bool listening = !g_activeCaptureId.empty() && g_activeCaptureId == captureId;
    bool captured = false;

    if (listening) {
        ImGui::TextColored(ImVec4(0.85f, 0.65f, 0.25f, 1.0f), "Press a key... (Esc to cancel)");
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            g_activeCaptureId.clear();
        } else {
            for (auto& m : kKeyMap) {
                if (ImGui::IsKeyPressed(m.key, false)) {
                    *newVkToken = m.vkToken;
                    g_activeCaptureId.clear();
                    captured = true;
                    break;
                }
            }
        }
    } else {
        if (ImGui::Button(keyLabel)) {
            g_activeCaptureId = captureId;
        }
    }
    return captured;
}

} // namespace Project6
