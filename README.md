# movespace

A Hyprland plugin that moves the window you are dragging to the workspace you switch to. It works with your existing keybindings and preserves Hyprland's native window placement behavior.

## Demo

1. Start dragging a window using your usual mouse binding (e.g. `SUPER + left click`).
2. While holding the mouse button, switch workspaces using a keybinding, scroll wheel, or touchpad gesture.
3. Release the mouse button to drop the window using Hyprland's native placement behavior.

Designed for both tiled and floating windows, including consecutive workspace switches and moves across monitors. GUI behavior has not been tested in v0.3.0.

## Compatibility

| Hyprland | Build and ABI verified | GUI tested |
| --- | --- | --- |
| 0.57.2 | Yes | No |
| 0.56.1 | Yes | No |

Other patch releases have not been verified. Hyprland 0.58 and later are not supported.

Build the plugin against headers from the exact Hyprland commit you are running. The plugin refuses to load if the ABI does not match.

See [test results](docs/testing.md) (Japanese) for details.

## Installation

### Nix / NixOS

Add movespace to your `flake.nix`:

```nix
inputs.movespace = {
  url = "git+ssh://git@github.com/kaaariyaaa/movespace.git?ref=v0.3.0";
  inputs.nixpkgs.follows = "nixpkgs";
};
```

Home Manager example using Hyprland from nixpkgs:

```nix
{ inputs, pkgs, ... }:
let
  movespace = inputs.movespace.lib.mkMovespace {
    inherit pkgs;
    hyprland = pkgs.hyprland;
  };
in
{
  home.packages = [ pkgs.binutils ];

  wayland.windowManager.hyprland = {
    enable = true;
    package = null;
    portalPackage = null;
    plugins = [ "${movespace}/lib/movespace.so" ];
  };
}
```

This example assumes that `programs.hyprland.enable = true;` is set in your NixOS configuration and that the session uses `pkgs.hyprland`. If you use a different Hyprland package, pass that package to `mkMovespace`.

- [Example using the Hyprland flake](examples/nixos-hyprland-flake.nix)
- [Authentication, overlays, and build instructions](docs/installation.md) (Japanese)

### Manual

Requirements: matching Hyprland development headers, CMake 3.19 or later, a C++26-compatible compiler, pkg-config, and binutils (`nm` must be available in the running Hyprland process's PATH).

```sh
git clone git@github.com:kaaariyaaa/movespace.git
cd movespace
git checkout v0.3.0
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure

mkdir -p ~/.config/hypr/plugins
install_tmp=$(mktemp ~/.config/hypr/plugins/.movespace.XXXXXX)
cp build/movespace.so "$install_tmp" &&
    mv -T "$install_tmp" ~/.config/hypr/plugins/movespace.so
```

Add the configuration below and restart Hyprland. Never overwrite a loaded `.so` file in place, as this may crash Hyprland.

## Configuration

| Option | Default | Workspace switching method |
| --- | --- | --- |
| `follow_keyboard` | `true` | Keyboard |
| `follow_scroll` | `true` | Mouse wheel |
| `follow_gesture` | `true` | Touchpad swipe |
| `follow_ipc` | `false` | IPC (e.g. `hyprctl dispatch workspace`) |

### hyprlang

```ini
plugin = /home/USER/.config/hypr/plugins/movespace.so

plugin {
    movespace {
        follow_keyboard = true
        follow_scroll = true
        follow_gesture = true
        follow_ipc = false
    }
}
```

### Lua

```lua
hl.plugin.load("/home/USER/.config/hypr/plugins/movespace.so")

hl.config({
    plugin = {
        movespace = {
            follow_keyboard = true,
            follow_scroll = true,
            follow_gesture = true,
            follow_ipc = false,
        },
    },
})
```

If you load the plugin through the Nix `plugins` option, omit the explicit plugin load line above. If Lua reports unknown configuration keys on the first load, reload the configuration after the plugin has loaded.

## Limitations

- Special workspaces are not supported.
- Keyboard support applies to bindings using the `workspace` dispatcher. IPC-based switches follow the `follow_ipc` setting.
- Complex keybindings and multi-button interactions have limitations.
- Grouped windows have not been specifically tested.
- Do not load or unload the plugin while dragging a window.

See [implementation details](docs/implementation.md) (Japanese) for more information.

## License

[MIT](LICENSE).
