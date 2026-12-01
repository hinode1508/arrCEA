#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
root="$PWD"
if [[ ! -f cea-3.3.4/CMakeLists.txt ]]; then cmake -E tar xf cea-3.3.4.zip; fi
prefix="$root/dist/cea"
cmake -S cea-3.3.4 -B build_cea -DCMAKE_BUILD_TYPE=Release -DCEA_BUILD_TESTING=OFF -DCEA_ENABLE_BIND_C=ON -DCEA_ENABLE_BIND_PYTHON=OFF -DCEA_ENABLE_BIND_MATLAB=OFF -DCMAKE_INSTALL_PREFIX="$prefix"
cmake --build build_cea --parallel "${BUILD_JOBS:-4}"
cmake --install build_cea
cmake -S api_worker -B build_worker -DCMAKE_BUILD_TYPE=Release -DCEA_ROOT="$prefix" -DCMAKE_INSTALL_PREFIX="$prefix"
cmake --build build_worker --parallel "${BUILD_JOBS:-4}"
cmake --install build_worker
cp cea-3.3.4/{LICENSE,NOTICE}.txt "$prefix/"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DARRCEA_TEST_WORKER="$prefix/bin/arrcea_api_worker" -DARRCEA_TEST_CLI="$prefix/bin/cea" -DARRCEA_TEST_DATA="$prefix/data"
cmake --build build --parallel "${BUILD_JOBS:-4}"
ctest --test-dir build --output-on-failure
cmake --install build --prefix "$root/dist"
