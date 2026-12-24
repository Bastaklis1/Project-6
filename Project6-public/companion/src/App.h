// App.h - the actual UI. Everything install-related is delegated to
// InstallManager; this file only owns widget state and layout.
#pragma once

namespace Project6 {

// Called once, after the ImGui context and both backends are initialized.
void InitUI();

// Called every frame. hwnd is passed through as the owner window for the
// native folder-picker dialogs.
void DrawUI(void* hwnd);

} // namespace Project6
