#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
root="$PWD"

# Debian's POSIX-thread MinGW packages use the -posix suffix. Override these
# names for other distributions.
cc=${MINGW_CC:-x86_64-w64-mingw32-gcc-posix}
cxx=${MINGW_CXX:-x86_64-w64-mingw32-g++-posix}
fc=${MINGW_FC:-x86_64-w64-mingw32-gfortran-posix}
strip=${MINGW_STRIP:-x86_64-w64-mingw32-strip}
wine=${WINDOWS_RUNNER:-wine64}
for command in cmake "$cc" "$cxx" "$fc" "$strip" "$wine"; do
    command -v "$command" >/dev/null || { echo "Missing tool: $command" >&2; exit 1; }
done

build="$root/build_windows_mingw"
stage="$build/dist"
prefix="$stage/cea"
mkdir -p "$build"
run_work=$(mktemp -d "$build/package.XXXXXX")
# Extract in the ignored build directory to keep the vendored ZIP unchanged.
if [[ ! -f "$build/cea-3.3.4/CMakeLists.txt" ]]; then
    (cd "$build" && cmake -E tar xf "$root/cea-3.3.4.zip")
fi
cea_source="$build/cea-3.3.4"

cmake -S "$cea_source" -B "$build/solver" -DCMAKE_SYSTEM_NAME=Windows \
    -DCMAKE_C_COMPILER="$cc" -DCMAKE_Fortran_COMPILER="$fc" \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix" \
    -DCEA_BUILD_TESTING=OFF -DCEA_ENABLE_BIND_C=ON \
    -DCEA_ENABLE_BIND_PYTHON=OFF -DCEA_ENABLE_BIND_MATLAB=OFF
cmake --build "$build/solver" --target cea cea_bindc --parallel "${BUILD_JOBS:-4}"

# Compile the databases with the packaged Windows solver. CEA's upstream
# database target assumes the freshly built solver can run on the host.
quadmath=$("$fc" -print-file-name=libquadmath-0.dll)
pthread=$("$cxx" -print-file-name=libwinpthread-1.dll)
libgcc=$("$cxx" -print-file-name=libgcc_s_seh-1.dll)
cp "$quadmath" "$pthread" "$libgcc" "$build/solver/source/"
cp "$cea_source/data/"{thermo,trans}.inp "$run_work/"
(
    cd "$run_work"
    "$wine" "$build/solver/source/cea.exe" --compile-thermo thermo.inp --compile-trans trans.inp
    test -s thermo.lib && test -s trans.lib
    cp thermo.lib trans.lib "$build/solver/"
)
cmake --install "$build/solver"
# The upstream MinGW install puts the binding DLL under lib. The worker
# needs it next to its executable so Windows can load it from any directory.
mv "$prefix/lib/libcea_bindc.dll" "$prefix/bin/"
cp "$cea_source/"{LICENSE,NOTICE}.txt "$prefix/"

cmake -S api_worker -B "$build/worker" -DCMAKE_SYSTEM_NAME=Windows \
    -DCMAKE_CXX_COMPILER="$cxx" -DCMAKE_BUILD_TYPE=Release \
    -DCEA_ROOT="$prefix" -DCMAKE_INSTALL_PREFIX="$prefix"
cmake --build "$build/worker" --parallel "${BUILD_JOBS:-4}"
cmake --install "$build/worker"

cmake -S . -B "$build/app" -DCMAKE_SYSTEM_NAME=Windows \
    -DCMAKE_CXX_COMPILER="$cxx" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build "$build/app" --parallel "${BUILD_JOBS:-4}"
cmake --install "$build/app" --prefix "$stage"

for dll in libgcc_s_seh-1.dll libstdc++-6.dll; do
    runtime=$("$cxx" -print-file-name="$dll")
    cp "$runtime" "$stage/"
    cp "$runtime" "$prefix/bin/"
done
cp "$pthread" "$stage/"
cp "$pthread" "$quadmath" "$prefix/bin/"
"$strip" --strip-unneeded "$stage/"*.exe "$stage/"*.dll "$prefix/bin/"*.exe "$prefix/bin/"*.dll

# Include the toolchain notices when available (e.g. Debian packages).
toolchain_docs="${MINGW_DOC_DIR:-$(dirname "$(command -v "$cxx")")/../share/doc}"
for package in gcc-mingw-w64-base mingw-w64-common; do
    if [[ -f "$toolchain_docs/$package/copyright" ]]; then
        cp "$toolchain_docs/$package/copyright" "$stage/$package-copyright.txt"
    fi
done

archive="$run_work/arrCEA-windows-x64.zip"
(cd "$stage" && cmake -E tar cf "$archive" --format=zip -- .)
cmake -DARCHIVE="$archive" -DWORK_DIR="$run_work/check" -DWINDOWS_RUNNER="$wine" \
    -P tools/Verify_Distribution.cmake
mv "$archive" "$root/arrCEA-windows-x64.zip"
echo "Verified Windows package: $root/arrCEA-windows-x64.zip"
