#!/usr/bin/env python3
# window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
# SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
"""
names_alone.py - each name that a source of this repository calls and that no source of it, or of its deps, defines.

A compile of one source does not find such a name, and a link of a program does. The check reads the objects of every
source, and it lists a name only where a header of these parts declares it. Another name is one of the system.

    utils/test/names_alone.py [TARGET...]      each target, or this machine
"""
import concurrent.futures
import os
import platform
import re
import shutil
import subprocess
import sys

TOP = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DEPS = [os.path.join(TOP, "deps", name) for name in sorted(os.listdir(os.path.join(TOP, "deps")))]
PARTS = [TOP] + [folder for folder in DEPS if os.path.isdir(os.path.join(folder, "includes"))]
MMGR = os.path.join(TOP, "deps", "mmgr")
FOLDERS = [os.path.join(folder, "includes") for folder in PARTS] + [
    TOP, os.path.join(MMGR, "include"), os.path.join(MMGR, "src"), os.path.join(TOP, "deps", "embedded_types", "include")]
WORDS = ["-std=c11", "-O2", "-w", "-DMMGR_ENABLE_DMA=0", "-DMMGR_ENABLE_EXTRAM=0", "-DMMGR_ALIGN_BYTES=32",
         "-DMMGR_ENABLE_HW_MEM_CAPACITY_CB=1", "-DMMGR_CARCER_OWNERS=1024u"]
# the names that each program gives: its entry, what its build bundles, its owners and its settings
GIVEN = re.compile(r"program_main|bundled_\w+|platform_place_\w+")

# The calls of macOS that its sources make through libSystem. A header of these parts uses each word for a call of its own
SYSTEM = {"darwin": {"open", "close", "read", "write"}}


def this_machine():
    system, machine = platform.system(), {"AMD64": "x86_64", "arm64": "aarch64"}.get(platform.machine(), platform.machine())
    return {"Windows": machine + "-pc-windows-msvc", "Darwin": machine + "-apple-darwin"}.get(system, machine + "-unknown-linux-gnu")


def sources():
    """Every C source of the parts, less the tests of MMgr. A source of another system compiles to an empty object. A file
    named for a vector unit compiles with the words of that unit alone, and no name of another source is in it."""
    found = []
    for folder in [os.path.join(part, name) for part in PARTS for name in ("includes", "src", "ui")] + [os.path.join(MMGR, "src")]:
        for at, _, names in os.walk(folder):
            found += [os.path.join(at, name) for name in names if name.endswith(".c") and not name.endswith("_avx2.c")]
    return sorted(found)


def declared():
    names = set()
    for part in PARTS:
        for at, _, files in os.walk(os.path.join(part, "includes")):
            for name in files:
                if name.endswith(".h"):
                    with open(os.path.join(at, name), encoding="utf-8", errors="replace") as handle:
                        # a word before a bracket in a comment declares nothing
                        names |= set(re.findall(r"\b([a-z]\w+)\s*\(", re.sub(r"//[^\n]*", "", handle.read())))
    return names


def check(target, headers):
    out = os.path.join(TOP, "build", "names_alone", target)
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    listed = sources()

    def one(item):
        number, source = item
        made = os.path.join(out, "%d.o" % number)
        words = [os.environ.get("CC", "clang"), "--target=" + target, *WORDS] + [word for folder in FOLDERS for word in ("-I", folder)]
        built = subprocess.run(words + ["-c", "-o", made, source], capture_output=True, text=True, check=False)
        if built.returncode:
            return source, None, built.stderr
        read = subprocess.run([shutil.which("llvm-nm") or "nm", made], capture_output=True, text=True, check=False)
        return source, [line.split()[-2:] for line in read.stdout.splitlines() if line.strip()], ""

    with concurrent.futures.ThreadPoolExecutor(max(1, (os.cpu_count() or 4) - 2)) as pool:
        read = list(pool.map(one, enumerate(listed)))
    plain = (lambda name: name[1:] if name.startswith("_") else name) if "darwin" in target else (lambda name: name)
    refused = [(source, why) for source, names, why in read if names is None]
    defined = {plain(name) for _, names, _ in read for kind, name in names or () if kind not in ("U", "w", "v")}
    called = {}
    for source, names, _ in read:
        for kind, name in names or ():
            if kind == "U":
                called.setdefault(plain(name), []).append(os.path.relpath(source, TOP).replace("\\", "/"))
    system = next((names for word, names in SYSTEM.items() if word in target), set())
    left = {name: users for name, users in called.items() if name not in defined and name not in system and name in headers and not GIVEN.fullmatch(name)}
    for name, users in sorted(left.items()):
        print("  %s, called by %s" % (name, " ".join(users[:3])))
    for source, why in refused[:6]:
        print("  not compiled: %s: %s" % (os.path.relpath(source, TOP), next((line for line in why.splitlines() if "error" in line), "")[:200]))
    print("names alone, %s: %d sources, %d not compiled, %d names with no definition" % (target, len(listed), len(refused), len(left)))
    return len(left) + len(refused)


if __name__ == "__main__":
    known = declared()
    sys.exit(1 if sum([check(target, known) for target in sys.argv[1:] or [this_machine()]]) else 0)
