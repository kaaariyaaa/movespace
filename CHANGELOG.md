# Changelog

## 0.3.0

- Added Hyprland 0.57.2 support, with an adapter for the relocated internal classes (`Keybinds::CKeybindManager`, `Workspace::CHLWorkspace`, and `desktop/view/window/Window.hpp`).
- Implemented keyboard following on Hyprland 0.57 using a `CLayoutManager::endDragTarget` hook. The plugin matches `workspace` bindings through `Keybinds::mgr()->registry()` and `inputState()`, deferring drag termination only during the relevant key event.
- Retained Hyprland 0.56.1 support. CMake selects the 0.56 or 0.57 adapter based on the Hyprland version reported by `pkg-config`.
- Added a Nix flake with `lib.mkMovespace`, an overlay, packages, checks, and development shells to build against the same Hyprland derivation as the user's session.
- Added Home Manager and NixOS examples, including SSH access for private flake inputs.
- Documented how immutable Nix store paths prevent overwriting loaded shared libraries.
- Verified builds against Hyprland 0.57.2 and 0.56.1; `nix flake check` and CTest (1/1) passed.

## 0.2.2

- Changed the installation procedure to use a temporary file and rename, avoiding overwriting a plugin already loaded in the same session.
- Fixed drag lifetime handling for long-press bindings and multiple held mouse buttons.
- Prevented releasing number keys or SUPER from ending a drag after keyboard-driven workspace following.

## 0.2.1

- Fixed drag continuity when switching workspaces with the keyboard.
- Added regression tests for input contexts and keyboard following.

## 0.2.0

- Added separate settings for keyboard, scroll, gesture, and IPC workspace switches.
- Added drag-anchor correction for moves across monitors.
