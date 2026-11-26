# Home Manager example for a Hyprland installed from nixpkgs.
#
# flake.nix:
#   inputs.movespace = {
#     url = "git+ssh://git@github.com/kaaariyaaa/movespace.git?ref=v0.3.0";
#     inputs.nixpkgs.follows = "nixpkgs";
#   };
#
# NixOS side: programs.hyprland.enable = true;
# The plugin is built against the same pkgs.hyprland as the NixOS module uses.
{ inputs, pkgs, ... }:
let
  movespace = inputs.movespace.lib.mkMovespace {
    inherit pkgs;
    hyprland = pkgs.hyprland;
  };
in
{
  # binutils provides nm, which Hyprland's findFunctionsByName() invokes.
  home.packages = [ pkgs.binutils ];

  wayland.windowManager.hyprland = {
    enable = true;

    # The compositor is provided by NixOS programs.hyprland.
    # If Home Manager should install Hyprland instead, use pkgs.hyprland and
    # set programs.hyprland.package to the same package.
    package = null;
    portalPackage = null;

    plugins = [
      "${movespace}/lib/movespace.so"
    ];
  };
}
