{
  description = "movespace: keep a grabbed Hyprland window across workspace changes";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  };

  outputs =
    { self, nixpkgs }:
    let
      systems = [
        "x86_64-linux"
        "aarch64-linux"
      ];
      forEachSystem = nixpkgs.lib.genAttrs systems;
      pkgsFor = system: nixpkgs.legacyPackages.${system};
    in
    {
      # Build against the Hyprland package that the caller already uses.
      #
      #   inputs.movespace.lib.mkMovespace {
      #     inherit pkgs;
      #     hyprland = inputs.hyprland.packages.${pkgs.stdenv.hostPlatform.system}.hyprland;
      #   }
      #
      # When hyprland is omitted, pkgs.hyprland is used. The resulting package
      # contains a plugin built against exactly that Hyprland derivation.
      lib.mkMovespace =
        {
          pkgs,
          hyprland ? pkgs.hyprland,
        }:
        pkgs.callPackage ./nix/movespace.nix {
          inherit hyprland;
        };

      overlays.default = final: prev: {
        movespace = final.callPackage ./nix/movespace.nix {
          hyprland = final.hyprland;
        };
      };

      packages = forEachSystem (
        system:
        let
          pkgs = pkgsFor system;
        in
        {
          default = self.lib.mkMovespace { inherit pkgs; };
          movespace = self.lib.mkMovespace { inherit pkgs; };
        }
      );

      checks = forEachSystem (system: {
        movespace = self.packages.${system}.default;
      });

      devShells = forEachSystem (
        system:
        let
          pkgs = pkgsFor system;
        in
        {
          default = pkgs.mkShell {
            packages = with pkgs; [
              cmake
              gcc
              gnumake
              ninja
              pkg-config
              binutils
            ];
            buildInputs = [ pkgs.hyprland.dev ] ++ (pkgs.hyprland.buildInputs or [ ]);
          };
        }
      );

      formatter = forEachSystem (system: (pkgsFor system).nixfmt);
    };
}
