# NOTICE — Third-Party Code and License Compatibility

| Component | Source | License | Used as |
|---|---|---|---|
| 3DMigoto core (everything except the files listed below) | `bo3b/3Dmigoto` | GPLv3 (`COPYING.txt`, `LICENSE.GPL.txt`) | Host process — unmodified except the five call sites in `HackerDXGI.h`/`.cpp` in that file |
| Deviare-InProcess (used by 3DMigoto's injector) | bundled in 3DMigoto | GPLv3 | Unmodified, transitively via 3DMigoto |
| Dear ImGui v1.92.9b + Win32/DX11 backends | `ocornut/imgui`, tag `v1.92.9b`, vendored at `ThirdPartyLibs/imgui-lib/imgui/` | MIT (`ThirdPartyLibs/imgui-lib/imgui/LICENSE.txt`) | UI toolkit for the new overlay. Core + `imgui_impl_win32`/`imgui_impl_dx11` only — demo and examples intentionally left out to keep the vendored tree small. |
| `renderdoc_app.h` | `baldurk/renderdoc`, copied unmodified at `ThirdPartyLibs/renderdoc-app-lib/renderdoc_app.h` | MIT | The *only* RenderDoc file this project depends on — no linking against RenderDoc's replay/analysis engine |
| `DirectX11/UnifiedOverlay.{h,cpp}`, `DirectX11/RenderDocBridge.{h,cpp}`, this file | New, written for this project | AGPL-3.0 (see `LICENSE`) | Glue/new code |

## Why this combination is fine

- GPLv3 code (3DMigoto) can be included in a work licensed under AGPL-3.0
  — AGPL-3.0 is compatible with, and a superset of, GPLv3's copyleft
  requirements. AGPL-3.0 covers the
  combined work.
- MIT code (Dear ImGui, RenderDoc's header) is permissive and doesn't
  conflict with copyleft licensing — it just needs its copyright notice
  preserved, which is why `ThirdPartyLibs/imgui-lib/imgui/LICENSE.txt` is
  vendored alongside the source rather than just referenced.
- RenderDoc itself is MIT throughout (see its
  `LICENSE.md`) — no license tension even if a later phase links against more of
  it than this one header (e.g. the headless `renderdoc_replay` library).


Also included, each under its own license: NVAPI (`runtime/ThirdPartyLibs/nvapi-lib/nvapi-main/License.txt`), PCRE2, Nektra Deviare-InProcess, DirectXTK headers and crc32c. Keep their notices if you reuse them.
