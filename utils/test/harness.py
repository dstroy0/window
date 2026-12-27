#!/usr/bin/env python3
# window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
# SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
"""
harness.py - the one entry point for the tools of window.

    `harness.py docs ste`                 every technical document checked against ASD-STE100 (harness_docs.py).
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import harness_docs  # noqa: E402


def main():
    parser = argparse.ArgumentParser(prog="harness.py")
    groups = parser.add_subparsers(dest="group", required=True)
    for module in (harness_docs,):
        module.register(groups)
    args = parser.parse_args()
    return args.fn(args)


if __name__ == "__main__":
    sys.exit(main())
