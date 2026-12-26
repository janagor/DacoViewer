{
  description = "DacoViewer development environment";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    flake-utils.url = "github:numtide/flake-utils";
  };

  outputs =
    {
      nixpkgs,
      flake-utils,
      ...
    }:
    flake-utils.lib.eachDefaultSystem (
      system:
      let
        pkgs = import nixpkgs { inherit system; };
        llvm = pkgs.llvmPackages_22;

        llvmStdenv = pkgs.overrideCC llvm.stdenv (
          llvm.stdenv.cc.override {
            bintools = llvm.bintools;
          }
        );

        nativeTools = with pkgs; [
          cmake
          ninja
          gcovr
          ccache
          doxygen
          cppcheck
          graphviz
          pkg-config
          include-what-you-use
          llvm.clang-tools
          catch2_3
          qt6.qtbase
          qt6.qtdeclarative
          qt6.qttools
        ] ++ lib.optionals stdenv.isLinux [ qt6.qtwayland libglvnd ];

        qtEnvironment = {
          QML_IMPORT_PATH = "${pkgs.qt6.qtdeclarative}/lib/qt-6/qml";
          QT_PLUGIN_PATH = "${pkgs.qt6.qtbase}/lib/qt-6/plugins";
        };

        clangShell = pkgs.mkShell.override { stdenv = llvmStdenv; } (qtEnvironment // {
          packages = nativeTools;
        });

        gccShell = pkgs.mkShell.override { stdenv = pkgs.gcc16Stdenv; } (qtEnvironment // {
          packages = nativeTools ++ [ pkgs.mold ];
        });
      in
      {
        devShells = {
          default = clangShell;
          gcc = gccShell;
          clang = clangShell;
        };
      }
    );
}
