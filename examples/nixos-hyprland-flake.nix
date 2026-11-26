# Home Manager example for a Hyprland flake.
#
# flake.nix:
#   inputs.hyprland.url = "github:hyprwm/Hyprland";
#   inputs.hyprland.inputs.nixpkgs.follows = "nixpkgs";
#   inputs.movespace = {
#     url = "git+ssh://git@github.com/kaaariyaaa/movespace.git?ref=v0.3.0";
#     inputs.nixpkgs.follows = "nixpkgs";
#   };
#
# NixOS side must use the same package:
#   programs.hyprland.package =
#     inputs.hyprland.packages.${pkgs.stdenv.hostPlatform.system}.hyprland;
{ inputs, pkgs, ... }:
let
  system = pkgs.stdenv.hostPlatform.system;
  hyprland = inputs.hyprland.packages.${system}.hyprland;
  movespace = inputs.movespace.lib.mkMovespace {
    inherit pkgs hyprland;
  };
in
{
  home.packages = [ pkgs.binutils ];

  wayland.windowManager.hyprland = {
    enable = true;
    package = hyprland;

    plugins = [
      "${movespace}/lib/movespace.so"
    ];
  };
}
