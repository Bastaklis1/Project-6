# Project 6 (abandoned)

Experimental FFXIV (DirectX 11) rendering tooling. **This project is no longer maintained.** No support, fixes or updates are planned. Take anything useful.

## What is here

- `runtime/`: a `d3d11.dll` derived from 3DMigoto, with a shader catalogue that tries to identify passes by structure rather than by hash.
- `companion/`: a small Dear ImGui desktop app for managing installs and captures.
- `tools/p6_roles/`: Python scripts that find the G-buffer, motion vector and related passes in a frame analysis capture. `p6_patchday.py` compares a new capture with the saved baseline.
- `tools/p6_mod/`: experimental in-game changes (a tint, two ambient occlusion passes, hair depth/normal views) and the scripts that generate them.

## State

- Never tested against a game patch that changed shaders.
- The ambient occlusion effects are faint and have not had performance or long-session testing.
- This copy was assembled from the working tree and has not been rebuilt or re-run since.
- Debug builds may lack some prebuilt libraries. Use Release x64.

## One finding worth keeping

In the scenes examined, thin hair tips reach the depth buffer only through a second "decal" hair layer, while the normals there still belong to the surface underneath. Screen-space effects that pair the two can draw dark fringes. Merging the hair layer's normals over the scene normals fixed it in our own preview. It was not tested with third-party ReShade effects.

## Warning

Square Enix's terms prohibit third-party tools. Use at your own risk.

## License

AGPL-3.0 for the new code. Third-party code keeps its own license; see `NOTICE.md`.
