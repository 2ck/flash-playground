{
    description = ( "Shell with clang and dependencies" );

    inputs = {
        nixpkgs = {
            url = "github:NixOS/nixpkgs/nixpkgs-unstable";
        };
    };

    outputs = { self, nixpkgs }:
    let
        systems = [ "x86_64-linux" "aarch64-darwin" ];
        forAll = nixpkgs.lib.attrsets.genAttrs;
    in
    {
        devShells = forAll systems (system:
        let
            pkgs = nixpkgs.legacyPackages.${system};
            dependencies = [
              pkgs.clang
              pkgs.clang-tools
              pkgs.git
              pkgs.coreutils
              pkgs.gnumake
              pkgs.cpptrace
              pkgs.libdwarf
              pkgs.flamegraph
              pkgs.yaml-cpp

              # local stuff for debugging
              pkgs.cargo-flamegraph
              pkgs.graphviz
            ];
            in
            {
                default = (pkgs.mkShell.override { stdenv = pkgs.clangStdenv; }) {
                    buildInputs = dependencies;
                    shellHook = ''
                    # Prepend clang-tools to PATH so its clangd wins
                    export PATH=${pkgs.clang-tools}/bin:$PATH
                    '';
                };
            }
        );
    };
}
