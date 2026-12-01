# Installation details

## Configuration

All options use the `plugin:movespace:*` namespace. Defaults:

| Option | Default | Workspace switching method |
| --- | --- | --- |
| `follow_keyboard` | `true` | Keyboard |
| `follow_scroll` | `true` | Mouse wheel |
| `follow_gesture` | `true` | Touchpad swipe |
| `follow_ipc` | `false` | IPC and other non-input sources |

### hyprlang

```ini
# Load the plugin using its absolute path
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

Example: [movespace.conf](../examples/movespace.conf).

### Lua

```lua
hl.plugin.load("/home/USER/.config/hypr/plugins/movespace.so")

hl.config({
    plugin = {
        movespace = {
            follow_keyboard = true,
            follow_scroll   = true,
            follow_gesture  = true,
            follow_ipc      = false,
        },
    },
})
```

This example uses the Hyprland 0.56-series `hl.plugin.load` and `hl.config` APIs. If configuration keys are reported as unknown on the first load, reload the configuration after loading the plugin.

Example: [movespace.lua](../examples/movespace.lua).

### Runtime changes

```sh
hyprctl keyword plugin:movespace:follow_ipc true
hyprctl getoption plugin:movespace:follow_ipc
```

## Nix / NixOS

Build the plugin against the same Hyprland derivation used by the running session. The flake provides `lib.mkMovespace`, an overlay, and packages for this purpose.

```nix
inputs.movespace.lib.mkMovespace {
  inherit pkgs;
  hyprland = <Hyprland package used by your session>;
}
```

If `hyprland` is omitted, it defaults to `pkgs.hyprland`. The resulting `$out/lib/movespace.so` is built against the development headers and dependencies of the supplied Hyprland package. The nixpkgs `pkgs.hyprland` and Hyprland flake `packages.<system>.hyprland` are different derivations. Pass the package used by your session.

### 1. Add the flake input

For private repository access, use an SSH URL for the flake input. Do not embed tokens in `flake.nix` or your NixOS configuration.

```nix
inputs.movespace = {
  url = "git+ssh://git@github.com/kaaariyaaa/movespace.git?ref=v0.3.0";
  inputs.nixpkgs.follows = "nixpkgs";
};
```

- `git+ssh://` uses the SSH keys or agent of the user running Nix. Since `nixos-rebuild` normally runs as root, ensure root has read access to GitHub, for example through a read-only deploy key.
- HTTPS access to private repositories requires authentication. Nix supports `access-tokens = github.com=<token>` in the system `nix.conf`. Do not put the token in this repository or in `flake.nix`.
- The `github:kaaariyaaa/movespace` shorthand fails for a private repository without authentication.
- The Nix client fetches flake inputs before the build. Ensure that any machine fetching private inputs has the necessary read access.

### 2. Using Hyprland from nixpkgs

NixOS configuration:

```nix
programs.hyprland.enable = true;
# programs.hyprland.package defaults to pkgs.hyprland.
# If using another package, explicitly match the Home Manager example below.
environment.systemPackages = with pkgs; [
  binutils # Provides nm for looking up Hyprland symbols.
];
```

Home Manager configuration:

```nix
{ inputs, pkgs, ... }:
let
  movespace = inputs.movespace.lib.mkMovespace {
    inherit pkgs;
    hyprland = pkgs.hyprland;
  };
in
{
  wayland.windowManager.hyprland = {
    enable = true;

    # When the compositor is provided by NixOS programs.hyprland.
    # To let Home Manager manage Hyprland, set package = pkgs.hyprland; instead.
    package = null;
    portalPackage = null;

    plugins = [
      "${movespace}/lib/movespace.so"
    ];
  };
}
```

If Home Manager manages Hyprland instead of using `package = null`, set both `programs.hyprland.package` in NixOS and `wayland.windowManager.hyprland.package` in Home Manager to the same `pkgs.hyprland`. Using different derivations can cause an ABI mismatch.

Example: [nixos-home-manager.nix](../examples/nixos-home-manager.nix).

### 3. Using the Hyprland flake

When using `inputs.hyprland`, use the same package in NixOS, Home Manager, and the plugin build.

```nix
inputs.hyprland.url = "github:hyprwm/Hyprland";
inputs.hyprland.inputs.nixpkgs.follows = "nixpkgs";

inputs.movespace = {
  url = "git+ssh://git@github.com/kaaariyaaa/movespace.git?ref=v0.3.0";
  inputs.nixpkgs.follows = "nixpkgs";
};
```

```nix
{ inputs, pkgs, ... }:
let
  system = pkgs.stdenv.hostPlatform.system;
  hyprland = inputs.hyprland.packages.${system}.hyprland;
  movespace = inputs.movespace.lib.mkMovespace {
    inherit pkgs hyprland;
  };
in
{
  # NixOS module
  programs.hyprland.package = hyprland;

  # Home Manager module
  wayland.windowManager.hyprland.package = hyprland;
  wayland.windowManager.hyprland.plugins = [
    "${movespace}/lib/movespace.so"
  ];
}
```

Without `inputs.hyprland.inputs.nixpkgs.follows = "nixpkgs"`, the Hyprland flake uses a separate nixpkgs input. In that case, use matching nixpkgs for the movespace build rather than mixing it with an unrelated `pkgs.hyprland`.

Example: [nixos-hyprland-flake.nix](../examples/nixos-hyprland-flake.nix).

### Using the overlay

```nix
nixpkgs.overlays = [
  inputs.movespace.overlays.default
];

# pkgs.movespace is built against pkgs.hyprland.
```

If also using the Hyprland flake's overlay, check overlay order and `follows` so that `final.hyprland` is the Hyprland package used by the session.

### Checking the Nix build

```sh
nix build
ls -l result/lib/movespace.so
```

This builds against the flake's nixpkgs input (Hyprland 0.57.2 at the time of the v0.3.0 verification). For installation, pass the Hyprland package used by your session to `mkMovespace`.

To check against another nixpkgs revision, such as one providing Hyprland 0.56.1:

```sh
nix build \
  --override-input nixpkgs github:NixOS/nixpkgs/f13ff45afd1bb73e640eaa08a7066dbed07e3238 \
  --no-update-lock-file
```

### Nix store paths and upgrades

Nix places `movespace.so` in an immutable path such as `/nix/store/...-movespace-0.3.0/lib/movespace.so`. Changing the source or version changes the store path instead of overwriting the inode of the loaded plugin. Home Manager configuration then points to the new path.

Do not replace a shared library loaded with `hyprctl plugin load` during the same Hyprland session. Even when loading from a new store path, restarting Hyprland is the safer way to apply an update. If copying the plugin to a mutable directory such as `~/.config`, follow the precautions below.

## Manual build

Requirements:

- Matching Hyprland development headers (`pkg-config --cflags hyprland` must succeed).
- CMake 3.19 or later.
- A C++26-compatible compiler.
- pkg-config or pkgconf.
- binutils at runtime: `HyprlandAPI::findFunctionsByName()` invokes `nm` to enumerate dynamic symbols in the Hyprland binary, so `nm` must be available in the Hyprland process's PATH.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure
```

CMake uses `pkg-config --modversion hyprland` to select the 0.57 adapter for version 0.57 or later and the 0.56 adapter otherwise. See [supported versions](testing.md) for the verified releases.

The build produces `build/movespace.so`. The plugin uses Hyprland's headers and resolves symbols from Hyprland and its dependencies at load time instead of linking against different versions of those dependencies and risking ABI mismatches.

When Hyprland is managed by Nix, add the `share/pkgconfig` directory from the development output of the exact derivation used by the session to `PKG_CONFIG_PATH`. Using headers from a different version will cause an ABI mismatch.

```sh
export PKG_CONFIG_PATH=/path/to/hyprland-0.57.2-dev/share/pkgconfig
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
```

Alternatively, use the flake's development shell:

```sh
nix develop
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

## Manual installation

```sh
mkdir -p ~/.config/hypr/plugins
install_tmp=$(mktemp ~/.config/hypr/plugins/.movespace.XXXXXX)
cp build/movespace.so "$install_tmp" &&
    mv -T "$install_tmp" ~/.config/hypr/plugins/movespace.so
```

Add `plugin = /home/USER/.config/hypr/plugins/movespace.so` to `hyprland.conf`, as shown in the configuration example. Existing `bind`, `bindm`, and `gesture` entries do not need to change. Restart Hyprland or reload the configuration.

To test temporarily:

```sh
hyprctl plugin load /absolute/path/to/movespace.so
hyprctl plugin list
hyprctl plugin unload /absolute/path/to/movespace.so
```

### Avoid overwriting loaded files

Never copy a new binary directly over a loaded `.so` or rebuild that file in place. If `cp` truncates a mapped inode, it can corrupt running code and data and crash Hyprland. Mappings may remain after unloading due to GNU unique symbols, so do not overwrite any file that has been loaded in the current session.

The installation command writes to a temporary file and renames it instead of overwriting the existing inode. Reloading the same path may still reuse the old binary. For regular updates, restart Hyprland after installation.

For development within one session, create a fresh path with `mktemp` each time. Keep `build/movespace.so` as a build output only; do not load it directly.

```sh
plugin_copy=$(mktemp /tmp/movespace.XXXXXXXX.so)
cp build/movespace.so "$plugin_copy" && echo "$plugin_copy"
```

After copying, inspect the loaded version with `hyprctl plugin list`, unload the old plugin using the exact path passed when loading it, and then load `"$plugin_copy"`. If the same version is already loaded, no reload is necessary. Do not load or unload the plugin during a drag.

After a crash, do not automatically reload the plugin in safe mode. Inspect the logs and determine the cause first. A successful load alone does not establish that drag handling is safe.
