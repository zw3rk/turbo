# turbo — nix flake dev shell for the Turbo C IDE application.
# The Makefile is the sole entry point: `nix develop -c make <target>`.
#
# The timui.h library dependency is PINNED: the `timui` input points at one
# exact revision of the local timui.h repository and flake.lock records its
# rev and content hash, together with the nixpkgs revision providing the
# toolchain. Builds never read a sibling checkout: the dev shell exports
# TIMUI_SRC pointing at the input's read-only store path, and the Makefile
# derives everything (release headers, VT render tools, the web runtime
# refresh) from that path. The editor profile entry point (editor_profile.c)
# is owned by this repository.
#
# Local development against a live timui.h checkout is an explicit override,
# never the default:
#   nix develop --override-input timui git+file:///path/to/timui.h -c make <target>
#   make TIMUI_SRC=/path/to/timui.h <target>        (inside the shell or not)
{
  description = "turbo — Turbo C IDE (native + browser) on a pinned timui.h dependency";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
  inputs.timui.url = "git+file:///Users/angerman/Projects/zw3rk/timui.h?rev=5f2afdad8b1d1e8009d7b553270c22ab2f95b10c";

  outputs = { self, nixpkgs, timui }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" "x86_64-darwin" "aarch64-darwin" ];
      forAllSystems = nixpkgs.lib.genAttrs systems;
    in {
      devShells = forAllSystems (system:
        let pkgs = import nixpkgs { inherit system; };
        in {
          default = pkgs.mkShell {
            name = "turbo-dev";
            packages = [
              pkgs.gnumake
              pkgs.clang
              pkgs.coreutils
              pkgs.gitMinimal
              pkgs.pkg-config
              # libvterm backs the moved ui-replay live lanes' Screen bridge
              # (libui_vterm.so), the same packaged library the upstream
              # timui.h gates used.
              pkgs.libvterm-neovim
              (pkgs.python3.withPackages (ps: [ ps.pillow ps.fonttools ps.hypothesis ]))
              pkgs.emscripten
              pkgs.nodejs
              pkgs.esbuild
              pkgs.dejavu_fonts
              pkgs.unifont
              pkgs.playwright-driver
              pkgs.playwright-driver.browsers
            ];
            # The pinned dependency: a read-only store path. The Makefile reads
            # the library only through TIMUI_SRC, never through a sibling path.
            TIMUI_SRC = "${timui.sourceInfo.outPath}";
            PLAYWRIGHT_BROWSERS_PATH = "${pkgs.playwright-driver.browsers}";
            PLAYWRIGHT_MODULE = "${pkgs.playwright-driver}/index.js";
            EMCC_CORES = "2";
            # Emscripten cache lives under $HOME/.cache, never /tmp: macOS
            # reaps >3-day-old /tmp files, gutting sysroot/include out from
            # under sysroot_install.stamp. The guard heals a cache dir that
            # exists without a real sysroot.
            shellHook = ''
              export EM_CACHE="''${XDG_CACHE_HOME:-$HOME/.cache}/turbo-emscripten-${pkgs.emscripten.version}"
              mkdir -p "$(dirname "$EM_CACHE")"
              if [ -d "$EM_CACHE" ] && [ ! -f "$EM_CACHE/sysroot/include/stdlib.h" ]; then
                rm -rf "$EM_CACHE"
              fi
            '';
          };
        });
    };
}
