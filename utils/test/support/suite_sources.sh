# window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
# SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
# suite_sources.sh: sourced by suite_library.sh of export. It adds the body of a window on Linux to the library, for the
# suites that check a part of it. The archive gives a suite only the parts that it calls
if [[ "$(uname -s)" == Linux ]]; then
    window_body_of linux
    SOURCES+=("${WINDOW_BODY[@]}")
fi
