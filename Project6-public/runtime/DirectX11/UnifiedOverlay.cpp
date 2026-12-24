// UnifiedOverlay.cpp
//
// Project 6 — glue code, licensed AGPL-3.0. See UnifiedOverlay.h for scope
// and the exact 3DMigoto integration points this relies on.
//
// NOTE ON BUILD STATE: written against the real HackerDevice/HackerContext
// accessor names confirmed in bo3b/3Dmigoto (GetPassThroughOrigDevice1,
// GetPassThroughOrigContext1) and the real Present()/constructor/destructor
// bodies in DirectX11/HackerDXGI.cpp. Not yet compiled — this environment
// has no Windows SDK/D3D11/GPU, so the actual compile-and-link pass has to
// happen in Visual Studio. Treat this as a correct-by-construction first
// draft, not a verified one.

#include "UnifiedOverlay.h"

// These two are the real 3DMigoto headers this file depends on once it's
// dropped into the actual DirectX11/ folder:
#include "HackerDevice.h"
#include "HackerContext.h"

// Dear ImGui — add via submodule/vcpkg; not vendored in this skeleton.
#include "imgui.h"
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_dx11.h"

// ImGui's Win32 backend exposes this for WndProc integration.
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(
    HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace project6
{

UnifiedOverlay* UnifiedOverlay::s_active_instance = nullptr;

UnifiedOverlay::UnifiedOverlay() : renderdoc_(std::make_unique<RenderDocBridge>()) {}

UnifiedOverlay::~UnifiedOverlay()
{
    Shutdown();
}

bool UnifiedOverlay::Initialize(HackerDevice* hacker_device,
                                 HackerContext* hacker_context,
                                 IDXGISwapChain* swap_chain,
                                 HWND hwnd)
{
    if (initialized_)
        return true;

    if (!hacker_device || !swap_chain || !hwnd)
        return false;

    // Deliberately use the pass-through (real) device/context, not the
    // HackerDevice/HackerContext wrappers themselves — ImGui's D3D11
    // backend issues real draw calls every frame, and routing those through
    // 3DMigoto's own hunting/shader-override machinery would be both
    // wasteful and a likely source of feedback-loop bugs (the overlay's own
    // draw calls getting hashed/hunted/overridden like game content).
    device_ = hacker_device->GetPassThroughOrigDevice1();
    context_ = hacker_context->GetPassThroughOrigContext1();
    hwnd_ = hwnd;

    if (!device_ || !context_)
        return false;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();

    if (!ImGui_ImplWin32_Init(hwnd_))
        return false;

    if (!ImGui_ImplDX11_Init(device_, context_))
    {
        ImGui_ImplWin32_Shutdown();
        return false;
    }

    // Grab the swap chain's back buffer RTV so ImGui has somewhere to draw.
    ID3D11Texture2D* back_buffer = nullptr;
    if (SUCCEEDED(swap_chain->GetBuffer(0, __uuidof(ID3D11Texture2D),
                                         reinterpret_cast<void**>(&back_buffer))))
    {
        device_->CreateRenderTargetView(back_buffer, nullptr, &main_rtv_);
        back_buffer->Release();
    }

    if (!main_rtv_)
    {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        return false;
    }

    // Best-effort: RenderDoc integration is optional. If it's not present
    // this just leaves the panel showing "not loaded" — never blocks
    // overlay init.
    renderdoc_->Initialize();

    // Install the WndProc subclass so ImGui actually receives mouse/
    // keyboard input. Only one active instance is supported in v1 — see
    // the comment on s_active_instance in the header.
    s_active_instance = this;
    original_wndproc_ = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(hwnd_, GWLP_WNDPROC,
                           reinterpret_cast<LONG_PTR>(&UnifiedOverlay::WndProcTrampoline)));

    initialized_ = true;
    return true;
}

LRESULT CALLBACK UnifiedOverlay::WndProcTrampoline(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    UnifiedOverlay* self = s_active_instance;

    if (self && self->HandleWindowMessage(hwnd, msg, wparam, lparam))
        return true; // ImGui consumed it — don't forward to the game

    if (self && self->original_wndproc_)
        return CallWindowProcW(self->original_wndproc_, hwnd, msg, wparam, lparam);

    // Should be unreachable in practice (we only install this once we have
    // a valid original_wndproc_), but fall back safely rather than crash.
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

void UnifiedOverlay::RenderFrame()
{
    if (!initialized_ || !visible)
        return;

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    DrawUI();

    ImGui::Render();
    context_->OMSetRenderTargets(1, &main_rtv_, nullptr);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
}

void UnifiedOverlay::DrawUI()
{
    ImGui::Begin("Project 6");
    DrawStatusPanel();
    ImGui::Separator();
    DrawRenderDocPanel();
    // Reserved: discovery/resource browser panel lands here once Subsystem
    // B (representation) has something to display. See master reference
    // Section 2.2 and Section 6 item 2 — the unmatched-shader inventory is
    // a prerequisite for this panel being meaningful rather than a raw
    // hash dump.
    ImGui::End();
}

void UnifiedOverlay::DrawStatusPanel()
{
    ImGui::Text("3DMigoto core: hooked");
    // TODO once wired into the real Globals.h / Hunting.cpp state:
    //   - current hunting mode / substate
    //   - active d3dx.ini path
    //   - hash of shader currently under the cursor, if hunting is active
    // Deferring these to whoever has the actual G-> global state in scope
    // when this file moves into the real tree, so this stays a compile-
    // able stub rather than guessing field names that may not exist.
    ImGui::TextDisabled("(hunting/hash status wiring: TODO — see comment)");
}

void UnifiedOverlay::DrawRenderDocPanel()
{
    ImGui::Text("%s", renderdoc_->GetStatusString().c_str());

    if (!renderdoc_->IsAvailable())
    {
        ImGui::TextDisabled("Set renderdoc.dll path in config to enable.");
        return;
    }

    if (renderdoc_->IsFrameCapturing())
    {
        ImGui::TextColored(ImVec4(1, 0.6f, 0.2f, 1), "Capturing...");
    }
    else
    {
        if (ImGui::Button("Capture next frame"))
            renderdoc_->TriggerCapture(1);

        ImGui::SameLine();

        if (ImGui::Button("Open latest capture in RenderDoc"))
            renderdoc_->LaunchReplayUI();
    }
}

bool UnifiedOverlay::HandleWindowMessage(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (!initialized_ || !visible)
        return false;

    // ImGui_ImplWin32_WndProcHandler's return value is NOT a reliable
    // "block this from the game" signal - it exists to update ImGui's
    // internal input state, and largely returns 0 regardless of whether
    // ImGui actually wants the input. Relying on it alone meant mouse
    // drags on our title bar were ALSO reaching the game's own camera
    // control unfiltered, which is what caused the click-through/stutter
    // behavior. The correct, standard technique (same one ReShade/Special K
    // use) is: let ImGui update its IO state from the message, then
    // separately check WantCaptureMouse/WantCaptureKeyboard to decide
    // whether to swallow it. Those flags are only true while the cursor is
    // actually over/interacting with an ImGui window, so this doesn't
    // change anything about input passing through freely everywhere else.
    ImGui_ImplWin32_WndProcHandler(hwnd, msg, wparam, lparam);

    const ImGuiIO& io = ImGui::GetIO();

    const bool is_mouse_msg = (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST);
    const bool is_kb_msg = (msg >= WM_KEYFIRST && msg <= WM_KEYLAST);

    // WM_INPUT (raw input) is a real, separate concern from the classic
    // message range above. Games with a free-look camera very commonly
    // read mouse deltas via raw input specifically because it's
    // unfiltered by OS pointer acceleration/clamping - exactly what a
    // camera needs, and exactly why it's a different code path than the
    // WM_MOUSEMOVE messages ImGui itself relies on. First attempt at this
    // fix only covered the classic message range and evidently did
    // nothing for this game, which is the expected result if this is
    // what FFXIV is actually doing for camera look. Blocking it here
    // whenever the overlay wants any input at all - not narrowing to
    // "only if the raw device is a mouse" via GetRawInputData, since that
    // adds real complexity for a case (wanting raw keyboard input while
    // also wanting to type into the overlay) that doesn't come up here.
    if (msg == WM_INPUT && (io.WantCaptureMouse || io.WantCaptureKeyboard))
        return true;

    if (is_mouse_msg && io.WantCaptureMouse)
        return true;
    if (is_kb_msg && io.WantCaptureKeyboard)
        return true;

    return false;
}

void UnifiedOverlay::OnPreResize()
{
    if (!initialized_)
        return;

    if (main_rtv_)
    {
        main_rtv_->Release();
        main_rtv_ = nullptr;
    }
    ImGui_ImplDX11_InvalidateDeviceObjects();
}

void UnifiedOverlay::OnPostResize(IDXGISwapChain* swap_chain)
{
    if (!initialized_ || !device_)
        return;

    ID3D11Texture2D* back_buffer = nullptr;
    if (SUCCEEDED(swap_chain->GetBuffer(0, __uuidof(ID3D11Texture2D),
                                         reinterpret_cast<void**>(&back_buffer))))
    {
        device_->CreateRenderTargetView(back_buffer, nullptr, &main_rtv_);
        back_buffer->Release();
    }

    ImGui_ImplDX11_CreateDeviceObjects();
}

void UnifiedOverlay::Shutdown()
{
    if (!initialized_)
        return;

    // Restore the original WndProc before anything else — leaving the
    // trampoline installed after this object is destroyed would be a
    // dangling-callback crash waiting to happen.
    if (hwnd_ && original_wndproc_)
    {
        SetWindowLongPtrW(hwnd_, GWLP_WNDPROC,
                           reinterpret_cast<LONG_PTR>(original_wndproc_));
        original_wndproc_ = nullptr;
    }
    if (s_active_instance == this)
        s_active_instance = nullptr;

    if (main_rtv_)
    {
        main_rtv_->Release();
        main_rtv_ = nullptr;
    }

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();

    initialized_ = false;
}

} // namespace project6
