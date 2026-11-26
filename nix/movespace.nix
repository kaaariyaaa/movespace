{
  lib,
  stdenv,
  cmake,
  pkg-config,
  hyprland,
}:

let
  # Hyprland's plugin ABI is the exact commit and dependency set of the
  # compositor that loads the shared object. Building against `hyprland` (or
  # more precisely its dev output) is what keeps that ABI aligned.
  hyprlandDev = lib.getDev hyprland;
in
stdenv.mkDerivation {
  pname = "movespace";
  version = "0.3.0";

  src = lib.cleanSourceWith {
    src = ../.;
    filter =
      path: type:
      let
        name = baseNameOf path;
      in
      !(
        name == "build"
        || name == "result"
        || name == ".direnv"
        || name == ".git"
        || lib.hasSuffix ".so" name
      );
  };

  nativeBuildInputs = [
    cmake
    pkg-config
  ];
  buildInputs = [ hyprlandDev ] ++ (hyprland.buildInputs or [ ]);

  doCheck = true;
  checkPhase = ''
    runHook preCheck
    ctest --output-on-failure
    runHook postCheck
  '';

  meta = {
    description = "Keep a grabbed Hyprland window across workspace changes";
    homepage = "https://github.com/kaaariyaaa/movespace";
    platforms = lib.platforms.linux;
  };
}
