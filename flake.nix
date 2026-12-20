{
  description = "shell";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-26.05";

  outputs = { self, nixpkgs }:
  let
    pkgs = import nixpkgs {
      system = "x86_64-linux";
      config.allowUnfree = true;
    };
  in
  {
    devShells.x86_64-linux.default = pkgs.mkShell {
      packages = [
        pkgs.cmake
        pkgs.gcc
        pkgs.pkg-config
        pkgs.clang-tools
        pkgs.cppcheck
        pkgs.valgrind
      ];

      buildInputs = [
        pkgs.ncurses.dev
        pkgs.cudaPackages.cuda_nvml_dev
      ];
    };
  };
}