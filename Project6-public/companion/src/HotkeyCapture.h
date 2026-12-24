// HotkeyCapture.h
//
// The whole point of this module: nobody using Project 6 should ever
// need to know what a "virtual key code" is, or type "VK_F10" into a
// text field by hand. This translates a real keypress into the token
// 3DMigoto's ini format expects, and back again for display, so the
// entire concept stays invisible to the person using the app.
#pragma once
#include <string>

namespace Project6 {

// Draws a button showing keyLabel (a human-readable current binding,
// e.g. "F10", as produced by DisplayNameForVkToken). Clicking it starts
// listening for the next keypress anywhere in the app; that keypress
// becomes the new binding. Escape cancels listening without changing
// anything. Only one capture can be active at a time - callers pass a
// stable, unique captureId (e.g. the ini key name) so the shared
// listening state knows which control is currently active.
//
// Returns true exactly once, on the frame a new key is actually
// captured, and fills newVkToken with the corresponding 3DMigoto token
// (e.g. "VK_F10"). Returns false every other frame, including every
// frame spent listening.
bool DrawHotkeyCaptureButton(const char* captureId, const char* keyLabel, std::wstring* newVkToken);

// Human-readable label for a 3DMigoto VK_ token (e.g. "VK_F10" -> "F10").
// Falls back to the token with its "VK_" prefix stripped if it's not one
// of the keys this app knows how to translate, rather than showing
// nothing - and to "(unset)" if the token is empty.
std::string DisplayNameForVkToken(const std::wstring& vkToken);

} // namespace Project6
