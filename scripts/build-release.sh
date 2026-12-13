#!/usr/bin/env bash
# Builds the files of a release of a project that uses string-utils on this platform, to be uploaded to the release of a
# tag on GitHub:
#   <project>-<name>-<os>-<cpu>[-<level>].tar.gz   the executables the project builds into cli/ of its build directory,
#       with README.md, LICENSE and the license files of the submodules (in licenses/<path of the submodule>/), for each
#       x86-64 level given (default x86-64-v2 and x86-64-v3; on other CPUs one build with the default of the compiler);
#       on Linux, the executables are linked fully statically (<prefix>_STATIC_LIBC), and licenses/glibc/ names the
#       version of the C library and contains its license
#   <project>-<name>-source.tar.gz   the sources with all checked-out submodules (the archives of their commits, without
#       the changes the configuration applies), which the source archives of GitHub lack
#   SHA256SUMS
# <project> is the name of the directory of the clone in lower case, and the options of the build are those with the
# prefix that the project sets as STRING_UTILS_PREFIX. The files are built from the commits checked out in the clone.
# usage: bash build-release.sh <clone> <name> [<level>...]      output in <project>-release-<name>/ next to the clone
set -eu
SRC=$(cd "$1" && pwd)
NAME=$2
shift 2
PROJECT=$(basename "$SRC" | tr '[:upper:]' '[:lower:]')
PREFIX=$(sed -n 's/^ *set(STRING_UTILS_PREFIX \([A-Z0-9_]*\)).*/\1/p' "$SRC/CMakeLists.txt" | head -1)
[ -n "$PREFIX" ] || { echo "$SRC/CMakeLists.txt does not set STRING_UTILS_PREFIX" >&2; exit 1; }
OUT=$(dirname "$SRC")/$PROJECT-release-$NAME
OS=$(uname -s | tr '[:upper:]' '[:lower:]')
case $OS in mingw* | msys* | cygwin*) OS=windows ;; esac
CPU=$(uname -m)
LEVELS=("$@")
[ ${#LEVELS[@]} -gt 0 ] || { if [ "$CPU" = x86_64 ]; then LEVELS=(x86-64-v2 x86-64-v3); else LEVELS=(""); fi; }
mkdir -p "$OUT"

# the sources: the archive of the commit of the project and of every submodule at its path
STAGE=$OUT/stage/$PROJECT-$NAME
rm -rf "$OUT/stage"
mkdir -p "$STAGE"
git -C "$SRC" archive HEAD | tar -x -C "$STAGE"
SUBMODULES=$(git -C "$SRC" submodule foreach --recursive --quiet 'echo "$displaypath"')
for sub in $SUBMODULES; do
    mkdir -p "$STAGE/$sub"
    git -C "$SRC/$sub" archive HEAD | tar -x -C "$STAGE/$sub"
done
tar -czf "$OUT/$PROJECT-$NAME-source.tar.gz" -C "$OUT/stage" "$PROJECT-$NAME"

# the executables, one build per level
for level in "${LEVELS[@]}"; do
    suffix=${level:+-$level}
    build=$OUT/build$suffix
    arch=("-D${PREFIX}_MARCH_NATIVE=OFF" "-D${PREFIX}_MARCH=$level")
    [ "$OS" = linux ] && arch+=("-D${PREFIX}_STATIC_LIBC=ON")
    cmake -S "$STAGE" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release "${arch[@]}" "-D${PREFIX}_USE_CCACHE=OFF" \
        "-D${PREFIX}_BUILD_TESTS=OFF" > "$OUT/configure$suffix.log"
    cmake --build "$build" > "$OUT/build$suffix.log"
    pkg=$PROJECT-$NAME-$OS-$CPU$suffix
    rm -rf "${OUT:?}/$pkg"
    mkdir -p "$OUT/$pkg"
    find "$build/cli" -maxdepth 1 -type f \( -name '*.exe' -o -perm -u+x \) ! -name '*.dll' -exec cp {} "$OUT/$pkg/" \;
    # the runtime libraries the build copies next to the executables (Windows)
    cp "$build"/cli/*.dll "$OUT/$pkg/" 2> /dev/null || true
    cp "$STAGE/README.md" "$STAGE/LICENSE" "$OUT/$pkg/"
    for sub in $SUBMODULES; do
        for f in "$STAGE/$sub"/LICENSE* "$STAGE/$sub"/LICENCE* "$STAGE/$sub"/COPYING*; do
            [ -f "$f" ] || continue
            mkdir -p "$OUT/$pkg/licenses/$sub"
            cp "$f" "$OUT/$pkg/licenses/$sub/"
        done
    done
    if [ "$OS" = linux ]; then
        glibc=$(getconf GNU_LIBC_VERSION | cut -d' ' -f2)
        mkdir -p "$OUT/$pkg/licenses/glibc"
        cp /usr/share/common-licenses/LGPL-2.1 "$OUT/$pkg/licenses/glibc/COPYING.LIB" 2> /dev/null || true
        {
            echo "The executables contain the GNU C Library (glibc) $glibc ($(ldd --version | head -1)), linked statically"
            echo "under the GNU Lesser General Public License 2.1 or later (COPYING.LIB). Its source code:"
            echo "https://ftp.gnu.org/gnu/glibc/glibc-$glibc.tar.xz (and the source package of the distribution named above)."
            echo "To link the executables with another version of the C library, build them from $PROJECT-$NAME-source.tar.gz."
        } > "$OUT/$pkg/licenses/glibc/README"
    fi
    tar -czf "$OUT/$pkg.tar.gz" -C "$OUT" "$pkg"
    echo "$pkg"
done

cd "$OUT"
if command -v sha256sum > /dev/null; then sha256sum ./*.tar.gz > SHA256SUMS; else shasum -a 256 ./*.tar.gz > SHA256SUMS; fi
echo "release files in $OUT"
