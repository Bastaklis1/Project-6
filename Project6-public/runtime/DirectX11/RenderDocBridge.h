// RenderDocBridge.h
//
// Project 6 — glue code, licensed AGPL-3.0 (see project LICENSE).
// Depends on ThirdPartyLibs/renderdoc-app-lib/renderdoc_app.h, which is
// Copyright (c) Baldur Karlsson, MIT License. See NOTICE.md.
//
// Purpose: let the unified tool trigger RenderDoc captures and pop open
// RenderDoc's own replay UI, from inside the same process 3DMigoto is
// already hooking. This does NOT link against RenderDoc's replay/analysis
// engine — it only talks to whatever renderdoc.dll is loaded in-process
// (or optionally loads it itself), via the small function-pointer table
// RenderDoc publishes for exactly this purpose.
//
// All calls are safe to make even when RenderDoc is not present/loaded:
// every public method checks IsAvailable() internally and no-ops if not.

#pragma once

#include <windows.h>
#include <string>

// Pulled in from ThirdPartyLibs/renderdoc-app-lib/renderdoc_app.h (MIT, unmodified).
#include "renderdoc_app.h"

namespace project6
{

// Thin, defensive wrapper around RENDERDOC_API_1_6_0 (or whatever version
// resolves at runtime — see kMinApiVersion below). One instance is meant to
// live for the lifetime of the process, owned by the overlay module.
class RenderDocBridge
{
public:
    RenderDocBridge() = default;
    ~RenderDocBridge() = default;

    // Non-copyable: this owns a raw API pointer table from a DLL we may or
    // may not have loaded ourselves.
    RenderDocBridge(const RenderDocBridge&) = delete;
    RenderDocBridge& operator=(const RenderDocBridge&) = delete;

    // Attempts to find or load renderdoc.dll and resolve the API table.
    //
    // - If RenderDoc already injected itself into this process (i.e. the
    //   game was launched *through* RenderDoc, or another tool loaded it
    //   first), GetModuleHandleA("renderdoc.dll") will find it and no new
    //   DLL load happens.
    // - Otherwise, if `renderdoc_dll_path` is non-empty, attempts
    //   LoadLibraryW on that path.
    // - Otherwise, falls back to the two common RenderDoc install
    //   locations (Program Files / Program Files (x86)) so this works with
    //   zero configuration for the common case.
    //
    // Returns true if the API table was resolved successfully. Safe to call
    // multiple times; subsequent calls are no-ops if already initialized.
    bool Initialize(const std::wstring& renderdoc_dll_path = L"");

    // True once Initialize() has successfully resolved the API table.
    bool IsAvailable() const { return api_ != nullptr; }

    // --- Capture control -----------------------------------------------

    // Starts a capture immediately for the given device/window handle pair.
    // Pass nullptr/nullptr to let RenderDoc capture the active device.
    void StartFrameCapture(void* device = nullptr, void* hwnd = nullptr);

    // Ends the capture started above. Returns true if a capture was
    // actually saved to disk.
    bool EndFrameCapture(void* device = nullptr, void* hwnd = nullptr);

    // Convenience: capture exactly the next N frames without manually
    // straddling Start/End across Present calls yourself.
    void TriggerCapture(unsigned num_frames = 1);

    bool IsFrameCapturing() const;

    // --- Viewing captures -------------------------------------------------

    // Launches RenderDoc's own replay UI (qrenderdoc) pointed at a capture.
    // If capture_file is empty, looks up the most recent capture via
    // GetNumCaptures()/GetCapture() and passes its real path — RenderDoc's
    // LaunchReplayUI does NOT default to "most recent" on its own; an empty
    // command line just opens a blank window. (First version of this code
    // assumed otherwise without checking — this is the corrected behavior.)
    // This is the actual integration point for "RenderDoc's advanced
    // features" — full pixel history, mesh viewer, pipeline state
    // inspection, etc. all run in RenderDoc's own already-built UI, not
    // reimplemented here.
    //
    // Returns the PID of the launched replay UI process, or 0 on failure
    // (including "no captures exist yet" when capture_file is empty).
    unsigned LaunchReplayUI(const std::string& capture_file = "");

    // --- Bookkeeping --------------------------------------------------

    // Where RenderDoc is currently configured to write captures.
    std::string GetCaptureFilePathTemplate() const;
    void SetCaptureFilePathTemplate(const std::string& path_template);

    // Ground truth from RenderDoc itself — how many captures exist this
    // session, and the absolute path to the most recent one (empty string
    // if none yet). Query RenderDoc directly rather than keeping our own
    // counter: TriggerCapture() (used by the "Capture next frame" button)
    // completes a capture entirely inside RenderDoc without ever going
    // through our own StartFrameCapture/EndFrameCapture wrappers, so a
    // locally-kept counter would never see it.
    unsigned GetNumCaptures() const;
    std::string GetLatestCapturePath() const;

    // Human-readable status for the overlay's RenderDoc panel, e.g.
    // "not loaded", "ready (3 captures this session)".
    std::string GetStatusString() const;

private:
    RENDERDOC_API_1_6_0* api_ = nullptr;
    HMODULE loaded_module_ = nullptr; // only set if *we* called LoadLibrary
};

} // namespace project6
