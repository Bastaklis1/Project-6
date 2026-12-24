// RenderDocBridge.cpp
//
// Project 6 — glue code, licensed AGPL-3.0. See RenderDocBridge.h for the
// scope/rationale of this module and NOTICE.md for the third-party header
// it depends on.

#include "RenderDocBridge.h"

// The 3DMigoto logging facility (log.h at repo root) — swap this for
// whatever the merged tool's actual logging call ends up being once this
// lands inside the real build; kept generic here so this file compiles
// standalone for review.
#ifdef PROJECT6_USE_3DMIGOTO_LOG
#include "log.h"
#define P6_LOG(...) LogInfo(__VA_ARGS__)
#else
#include <cstdio>
#define P6_LOG(...) do { std::printf(__VA_ARGS__); std::printf("\n"); } while (0)
#endif

namespace project6
{

bool RenderDocBridge::Initialize(const std::wstring& renderdoc_dll_path)
{
    if (api_ != nullptr)
        return true; // already initialized

    HMODULE mod = GetModuleHandleA("renderdoc.dll");

    if (!mod && !renderdoc_dll_path.empty())
    {
        mod = LoadLibraryW(renderdoc_dll_path.c_str());
        if (mod)
            loaded_module_ = mod; // remember: we own this handle
    }

    // No explicit path given (or it didn't resolve) — try the handful of
    // places a RenderDoc install actually lands, so this works with zero
    // configuration for the common case. This deliberately avoids touching
    // IniHandler.cpp/d3dx.ini for v1; add a proper [RenderDoc] dll_path=
    // ini option later if the default locations aren't enough.
    if (!mod)
    {
        static const wchar_t* kDefaultPaths[] = {
            L"C:\\Program Files\\RenderDoc\\renderdoc.dll",
            L"C:\\Program Files (x86)\\RenderDoc\\renderdoc.dll",
        };
        for (const wchar_t* candidate : kDefaultPaths)
        {
            mod = LoadLibraryW(candidate);
            if (mod)
            {
                loaded_module_ = mod;
                break;
            }
        }
    }

    if (!mod)
    {
        P6_LOG("[RenderDocBridge] renderdoc.dll not found in-process, at no "
               "configured path, or at either default install location — "
               "RenderDoc integration disabled for this session. This is "
               "not fatal: the rest of the overlay still works.");
        return false;
    }

    auto RENDERDOC_GetAPI =
        reinterpret_cast<pRENDERDOC_GetAPI>(GetProcAddress(mod, "RENDERDOC_GetAPI"));

    if (!RENDERDOC_GetAPI)
    {
        P6_LOG("[RenderDocBridge] renderdoc.dll loaded but RENDERDOC_GetAPI "
               "export missing — unexpected build, disabling integration.");
        return false;
    }

    // eRENDERDOC_API_Version_1_6_0 is the version this header was pulled
    // from baldurk/renderdoc at scaffold time. RenderDoc's API is
    // backward compatible within a major version, so requesting 1.6.0
    // against a newer installed RenderDoc is expected to keep working;
    // re-check this constant if the vendored header is ever updated.
    void* api_ptr = nullptr;
    const int ok = RENDERDOC_GetAPI(eRENDERDOC_API_Version_1_6_0, &api_ptr);

    if (!ok || !api_ptr)
    {
        P6_LOG("[RenderDocBridge] RENDERDOC_GetAPI call failed — installed "
               "RenderDoc version may be too old for API 1.6.0.");
        return false;
    }

    api_ = reinterpret_cast<RENDERDOC_API_1_6_0*>(api_ptr);
    P6_LOG("[RenderDocBridge] RenderDoc API resolved successfully.");
    return true;
}

void RenderDocBridge::StartFrameCapture(void* device, void* hwnd)
{
    if (!IsAvailable())
        return;
    api_->StartFrameCapture(device, hwnd);
}

bool RenderDocBridge::EndFrameCapture(void* device, void* hwnd)
{
    if (!IsAvailable())
        return false;

    return api_->EndFrameCapture(device, hwnd) != 0;
}

void RenderDocBridge::TriggerCapture(unsigned num_frames)
{
    if (!IsAvailable())
        return;

    if (num_frames <= 1)
        api_->TriggerCapture();
    else
        api_->TriggerMultiFrameCapture(num_frames);
}

bool RenderDocBridge::IsFrameCapturing() const
{
    if (!IsAvailable())
        return false;
    return api_->IsFrameCapturing() != 0;
}

unsigned RenderDocBridge::GetNumCaptures() const
{
    if (!IsAvailable())
        return 0;
    return api_->GetNumCaptures();
}

std::string RenderDocBridge::GetLatestCapturePath() const
{
    if (!IsAvailable())
        return {};

    const unsigned int count = api_->GetNumCaptures();
    if (count == 0)
        return {};

    // GetCapture's documented two-step pattern: call once with filename
    // NULL to get the required buffer length via pathlength, then call
    // again with a buffer of that size to actually fill it in.
    const uint32_t idx = count - 1; // captures are appended, so newest is last
    uint32_t pathlength = 0;
    if (!api_->GetCapture(idx, nullptr, &pathlength, nullptr) || pathlength == 0)
        return {};

    std::string path(pathlength, '\0');
    if (!api_->GetCapture(idx, &path[0], &pathlength, nullptr))
        return {};

    // pathlength includes the null terminator per RenderDoc's convention;
    // trim it so the std::string's own length is correct.
    if (!path.empty() && path.back() == '\0')
        path.pop_back();

    return path;
}

unsigned RenderDocBridge::LaunchReplayUI(const std::string& capture_file)
{
    if (!IsAvailable())
        return 0;

    // LaunchReplayUI does NOT default to "most recent capture" when given
    // an empty command line - it just opens a blank window (confirmed
    // against RenderDoc's own header docs). Look up the real path
    // ourselves when the caller didn't specify one.
    std::string path = capture_file;
    if (path.empty())
    {
        path = GetLatestCapturePath();
        if (path.empty())
        {
            P6_LOG("[RenderDocBridge] LaunchReplayUI: no captures exist yet, "
                   "nothing to open.");
            return 0;
        }
    }

    return api_->LaunchReplayUI(1, path.c_str());
}

std::string RenderDocBridge::GetCaptureFilePathTemplate() const
{
    if (!IsAvailable())
        return {};
    return api_->GetCaptureFilePathTemplate();
}

void RenderDocBridge::SetCaptureFilePathTemplate(const std::string& path_template)
{
    if (!IsAvailable())
        return;
    api_->SetCaptureFilePathTemplate(path_template.c_str());
}

std::string RenderDocBridge::GetStatusString() const
{
    if (!IsAvailable())
        return "RenderDoc: not loaded";

    const unsigned int count = GetNumCaptures();
    char buf[128];
    std::snprintf(buf, sizeof(buf), "RenderDoc: ready (%u capture%s this session)",
                  count, count == 1 ? "" : "s");
    return buf;
}

} // namespace project6
