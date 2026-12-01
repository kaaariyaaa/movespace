# Test results

## Compatibility

| Hyprland | Status | Commit | ABI |
| --- | --- | --- | --- |
| **0.57.2** | Build and ABI verified | `11cbc6c577b84ffb1edf4df3fc5b6128c3ae6947` | `11cbc6c577b84ffb1edf4df3fc5b6128c3ae6947_aq_0.16_hu_0.14_hg_0.6_hc_0.1_hlg_0.6` |
| **0.56.1** | Build and ABI verified | `5c9377c15f85c50648f35ca5a213754f95b93ca0` | `5c9377c15f85c50648f35ca5a213754f95b93ca0_aq_0.14_hu_0.14_hg_0.5_hc_0.1_hlg_0.6` |

- The verified patch releases are 0.57.2 and 0.56.1. Other patch releases in the same series (such as 0.57.0, 0.57.1, 0.56.0, and 0.56.2) are expected to build with the same adapters, but have not been build-tested or runtime-tested.
- Hyprland 0.58 and later are not supported. Changes to internal headers or symbols may require a new adapter.
- Hyprland's plugin ABI is commit-specific. A shared library built against a different Hyprland commit cannot be reused. The plugin compares `__hyprland_api_get_hash()` with `__hyprland_api_get_client_hash()` at initialization and refuses to load if they differ.
- No prebuilt shared library is distributed. Whether using Nix or building manually, build against the headers of the Hyprland instance you run.

## Results

- `nix flake check`: passed (Nix package build against Hyprland 0.57.2 and CTest).
- `nix build` against Hyprland 0.57.2: passed.
- Manual CMake build using Hyprland 0.56.1 development headers and GCC 15.3.0: passed.
- `ctest`: 1/1 passed, covering input contexts, deferred drag termination during keyboard following, modifier prefixes, release bindings, long-press bindings, and tracking the initiating mouse button.
- ABI: verified that the 0.57.2 build embeds a client hash containing `11cbc6c577b84ffb1edf4df3fc5b6128c3ae6947`, and the 0.56.1 build embeds one containing `5c9377c15f85c50648f35ca5a213754f95b93ca0`.
- Hook symbols: `nm -D` confirmed that the 0.57.2 `.Hyprland-wrapped` binary exports `Keybinds::CKeybindManager::onKeyEvent`, `CLayoutManager::endDragTarget`, `CInputManager::onMouseWheel`, the swipe handlers, `CLayoutManager::moveMouse`, `beginDragTarget`, and `resetDragThresholdReached`. The 0.56.1 binary also exports `ensureMouseBindState`.
- GUI input: tested in a running Hyprland session.
