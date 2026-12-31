#!/usr/bin/env bash
# window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
# SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
# sanitized_library.sh: builds the library of the suites under a sanitizer, for `cli test --sanitize` on Linux. The
# library goes into build/suites/<machine>-<sanitizer>/libsuites.a. The entry of a sanitized suite goes into
# build/cli/<machine>-<sanitizer>/sanitize_main.o, where harness_unity.py links it from.
#
#     ORIOR_SANITIZE=thread utils/test/support/sanitized_library.sh <top of the repository>
#
# suite_library.sh of export runs first. It gives the bundled file, which the plain bundler writes. A sanitized bundler
# needs the C library, and the plain one does not
set -u
TOP="$(cd "${1:-.}" && pwd)"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
EXPORT_SUPPORT="$TOP/deps/export/utils/test/support"
SANITIZE="${ORIOR_SANITIZE:?names the sanitizer}"
CC="${CC:-clang}"
JOBS="${JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)}"
[[ "$(uname -s)" == Linux ]] || { echo "  a sanitized library of the suites builds on Linux alone"; exit 1; }
bash "$EXPORT_SUPPORT/suite_library.sh" "$TOP" || exit 1

HOST="$(uname -m)-unknown-linux-gnu"
BUILD_SUFFIX="-$SANITIZE"
source "$TOP/deps/export/includes/program/build_parts/library.sh"
source "$TOP/deps/export/includes/program/build_parts/lto_words.sh"
source "$TOP/deps/export/includes/program/build_parts/compile_objects.sh"
export_sources_found
SOURCES=("${EXPORT_SOURCES[@]}")
source "$TOP/includes/window/window_sources.sh"
window_sources_found
SOURCES+=("${WINDOW_SOURCES[@]}")
MMGR_LIBRARY_WORDS+=(-I "$TOP/includes")
source "$HERE/suite_sources.sh"

# mmgr_built gives these words to MMgr too
SANITIZE_WORDS=("-fsanitize=$SANITIZE" "-fsanitize-recover=$SANITIZE" -fno-omit-frame-pointer -fPIC)
vector_words_of "$HOST"
atomic_words_of "$HOST"
WORDS=("$CC" "--target=$HOST" -std=c11 -O1 -g -c "${MMGR_LIBRARY_WORDS[@]}" ${VECTOR_WORDS[@]+"${VECTOR_WORDS[@]}"}
       "${LTO_WORDS[@]}" ${ATOMIC_WORDS[@]+"${ATOMIC_WORDS[@]}"} -fno-math-errno "${SANITIZE_WORDS[@]}")
OUT="$TOP/build/suites/$HOST$BUILD_SUFFIX"
ENTRY="$TOP/build/cli/$HOST$BUILD_SUFFIX/sanitize_main.o"
mkdir -p "$OUT" "$(dirname "$ENTRY")"
"${WORDS[@]}" -o "$ENTRY" "$HERE/sanitize_main.c" || { echo "  build failed: the sanitized entry did not compile"; exit 1; }
# Unity's output and its jump are in the library, as suite_library.sh has them
compile_objects "$OUT/objects" "${SOURCES[@]}" "$EXPORT_TOP/includes/platform/platform_carcer.c" \
    "$EXPORT_SUPPORT/suite_jump.c" \
    "$TOP/build/suites/$HOST/library_bundled.c" || exit 1
mmgr_built "$HOST"
archived "$OUT/libsuites.a" "${OBJECTS[@]}" "${MMGR_OBJECTS[@]}" ||
    { echo "  build failed: the library was not archived"; exit 1; }
echo "  built ${OUT#"$TOP/"}/libsuites.a"
