// UnifiedOverlay.h
//
// Project 6 — glue code, licensed AGPL-3.0 (see project LICENSE).
// Lives flat in DirectX11/, next to Overlay.h/.cpp, matching this fork's
// existing convention (no subfolders inside DirectX11/).
// Uses Dear ImGui v1.92.9b (MIT License, ocornut/imgui), vendored at
// ThirdPartyLibs/imgui-lib/imgui/ — see NOTICE.md.
//
// Purpose: this is the piece 3DMigoto has never had — a real, interactive,
// in-game UI, as opposed to Overlay.cpp's toast-notification text renderer.
// It hooks the same frame boundary 3DMigoto already intercepts
// (HackerSwapChain::Present, DirectX11/HackerDXGI.cpp, which already calls
// RunFrameActions() every frame, which already calls mOverlay->DrawOverlay())
// and adds an ImGui pass right alongside that, using the *real* underlying
// device/context — obtained via HackerDevice::GetPassThroughOrigDevice1() /
// GetPassThroughOrigContext1(), which already exist in the codebase for
// exactly this "bypass the wrapper, talk to the real D3D11 objects" purpose.
//
// v1 scope, deliberately small:
//   - Toggle key (default: configurable via existing d3dx.ini convention)
//   - Status panel: hunting state, current ini, live hash under cursor
//     (reads from 3DMigoto's existing hunting/globals state, doesn't
//     duplicate it)
//   - RenderDoc panel: wraps RenderDocBridge — start/stop/trigger capture,
//     "Open in RenderDoc" button
//   - Resource/shader browser panel is intentionally NOT in v1 — it depends
//     on whatever the discovery/representation subsystem eventually
//     produces (see project master reference, Section 2.2, Subsystem B);
//     this overlay just needs a slot reserved for it.

#pragma once

#include <d3d11_1.h>
#include <windows.h>
#include <memory>

#include "RenderDocBridge.h"

// Forward declarations to avoid a hard dependency on HackerDevice.h /
// HackerContext.h from this header — the .cpp includes them directly once
// this lives inside the real 3dmigoto tree.
class HackerDevice;
class HackerContext;

namespace project6
{

class UnifiedOverlay
{
public:
    UnifiedOverlay();
    ~UnifiedOverlay();

    UnifiedOverlay(const UnifiedOverlay&) = delete;
    UnifiedOverlay& operator=(const UnifiedOverlay&) = delete;

    // Call once, the first time a swap chain exists — the natural spot is
    // right after HackerDevice/HackerContext/HackerSwapChain are all
    // constructed (see HackerDXGI.cpp's swap chain creation path).
    // `hwnd` should be the game's actual window handle for ImGui's Win32
    // input backend.
    bool Initialize(HackerDevice* hacker_device,
                     HackerContext* hacker_context,
                     IDXGISwapChain* swap_chain,
                     HWND hwnd);

    // Call once, from HackerSwapChain::Present, immediately before the
    // existing `mOrigSwapChain1->Present(...)` call — i.e. after
    // RunFrameActions() but before the frame actually goes to screen.
    // No-ops safely if Initialize() hasn't succeeded yet (e.g. very first
    // frame during device creation).
    void RenderFrame();

    // Call from the game's WndProc (or wherever 3DMigoto already
    // intercepts window messages, if it does) so ImGui can see input while
    // the overlay is open. Returns true if ImGui consumed the message
    // (i.e. don't forward it to the game).
    bool HandleWindowMessage(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

    // Call from the swap chain's ResizeBuffers override before the real
    // resize happens, so ImGui's D3D11 backend can release its own
    // render-target references first.
    void OnPreResize();
    void OnPostResize(IDXGISwapChain* swap_chain);

    void Shutdown();

    bool visible = false; // toggled by hotkey; read by RenderFrame()

private:
    void DrawUI();
    void DrawStatusPanel();
    void DrawRenderDocPanel();

    // 3DMigoto's DirectX11 module has no existing WndProc subclass anywhere
    // in the codebase (checked — only DirectX9/cursor.cpp touches window
    // procs, unrelated). ImGui needs real WM_* messages for mouse/keyboard
    // input, so Initialize()/Shutdown() install and remove a minimal
    // subclass automatically — no changes needed elsewhere for this to
    // work, at the cost of this being new plumbing rather than reuse of
    // something existing.
    static LRESULT CALLBACK WndProcTrampoline(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
    WNDPROC original_wndproc_ = nullptr;

    bool initialized_ = false;
    HWND hwnd_ = nullptr;
    ID3D11Device1* device_ = nullptr;        // via GetPassThroughOrigDevice1()
    ID3D11DeviceContext1* context_ = nullptr; // via GetPassThroughOrigContext1()
    ID3D11RenderTargetView* main_rtv_ = nullptr;

    std::unique_ptr<RenderDocBridge> renderdoc_;

    // Only one HackerSwapChain is expected to own an overlay in v1 (FFXIV
    // doesn't multi-swap-chain in practice); the trampoline needs a way
    // back to the instance since WNDPROC must be a free function.
    static UnifiedOverlay* s_active_instance;
};

} // namespace project6
