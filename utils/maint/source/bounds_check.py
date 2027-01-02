# window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
# SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
# The copies of a text whose bytes are the text's own length, each one kept to the room of the place it goes to.
#
# A copy here is memor.cpy, memor.move_up or memor.move_down. Its bytes count the text with cellul.len, under POOL_BYTES,
# the pool's whole size, or under PLATFORM_TEXT_TO_TERMINATOR. That count has no bound but the text's own end. Thus such a
# copy is sound only where the place holds the text. The length counts either in the copy's bytes or in a name that the
# function sets before. A name can also get it from another name.
#
# A function that returns such a count gives an open length too. That is so for a function of this repository or of its
# deps, by its own name or by its member of a table.
#
# A call has its record as &(MemoriaCfg){...}, or through EMBED_CALL as the words after MemoriaCfg. It can also have the
# address of a record that its function sets once, where it declares it. The check reads all three. Such a record can be far
# from the call, and the check takes no types from it: its copy needs a row each time. A copy in a fourth form ends the run
# with 1, as the check cannot read it.
#
# clang's own reading of each .c gives the type of the place and of the text. An array that goes into an array no smaller
# passes. A literal that its place holds passes too. Every other copy needs a row of bounds_read.tsv. A copy in a file of
# another ending has no types, and it needs a row each time.
#
# The row says why a person who read the copy found it sound, or puts it among the copies that no one read yet. The unread
# rows may not pass the ceiling that the file states.
#
# Each row names the file, the function, the place and the text. A bounded row also holds a digest of the function's
# text up to the copy's end, its white space left out. A check that bounds a copy comes before it. Thus a change to that
# text asks for a new read, as a change to the names does.
#
# A reason rests on a buffer, a constant, a contract of a header or a check before the copy. Other repositories call the
# functions of this one, and a reason about the callers in this tree says nothing of them. Thus a reason can name a
# caller only where the function is static, and where it names no other file. A static function can get its arguments from
# a public one. Its reason then names the file of the caller, and the second condition refuses it.
#
# Each run first proves its own search. It reads a small text with a copy in each form, and copies that have a bound. A
# search that misses a copy there, or that takes one with a bound, ends the run with 1.
#
# The run also ends with 1 in six more cases. A copy has no row, or a bounded copy changed since its read. A row matches no
# copy, or the unread pass their ceiling. A reason rests on callers that it cannot know. Or clang reads a file with an
# error.
# --rows prints a row for each copy that has none, to fill in and add.
#
# The compile commands come from utils/maint/engine/clangd_database.py, which needs no build. clang's library comes from
# the libclang package where pip put it. Else it comes from the newest LLVM of the system.
import argparse
import bisect
import ctypes
import functools
import glob
import hashlib
import json
import multiprocessing
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.abspath(__file__))
while (ROOT != os.path.dirname(ROOT)) and not os.path.isfile(os.path.join(ROOT, "repotools.toml")):
    ROOT = os.path.dirname(ROOT)

TREES = ("includes",)
# the folders of a dep that hold its sources
DEPS_TREES = ("includes", "include", "src")
# the endings of the files that the check reads, and the one that clang gives types for
ENDINGS = (".c", ".h", ".cu")
TYPED = ".c"
READ = os.path.join(ROOT, "utils", "maint", "source", "bounds_read.tsv")
DATABASE = os.path.join(ROOT, "build", "bounds", "compile_commands.json")
COPY = re.compile(r"\bmemor\.(?:cpy|move_up|move_down)\s*[(,]")
START = re.compile(r"memor\.(?:cpy|move_up|move_down)(?:\(\s*&\(MemoriaCfg\)\s*\{|\s*,\s*MemoriaCfg\s*,)")
# a copy whose call has the address of a record with a name
NAMED = re.compile(r"\bmemor\.(?:cpy|move_up|move_down)\(\s*&\s*(\w+)\s*\)")
FIELD = re.compile(r"\.(dst|src|bytes)\s*=\s*")
UNBOUNDED = re.compile(r"cellul\.len(?:\(\s*&\(CatenaFinitaCfg\)\s*\{|\s*,\s*CatenaFinitaCfg\s*,)[^{};]*\.cap\s*=\s*"
                       r"(?:POOL_BYTES|PLATFORM_TEXT_TO_TERMINATOR)\b")
HEAD = re.compile(r"^[ ]{0,4}(?:static |EMBED_INLINE )*(?:const )?[A-Za-z_][\w ]*?[\w*]\s*\**\b(\w+)"
                  r"\([^;{}()]*(?:\([^;{}()]*\)[^;{}()]*)*\)\s*(?=\{)", re.M)
# a comment, or a string or a character, which can hold the marks of a comment
COMMENT = re.compile(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|//[^\n]*|/\*.*?\*/', re.S)
# a name that a text sets, a name that it uses, and a name or a member of a table that it calls
SETTING = re.compile(r"(?<![\w.>])([A-Za-z_]\w*)\s*\+?=(?!=)")
NAME = re.compile(r"(?<![\w.>])[A-Za-z_]\w*")
CALLED = re.compile(r"\w+(?:\.\w+)?(?=\s*[(,])")
# what a function returns, and the members of a table with the function that each one is
RETURN = re.compile(r"\breturn\b([^;]*);")
TABLE = re.compile(r"\bEMBED_TABLE_STORAGE\s+\w+\s+(\w+)[^={;]*=\s*\{([^{}]*)\}")
MEMBER = re.compile(r"\.(\w+)\s*=\s*(\w+)")
WORDS = {"if", "for", "while", "switch", "return", "sizeof", "else", "do"}
# the forms of a call that a source has. The proof of the search puts a copy in each of them, for each count without bound
CALLS = ("%s(&(%s){%s})", "EMBED_CALL(%s, %s, %s)")
COPIES = ("cpy", "move_up", "move_down")
CAPS = ("POOL_BYTES", "PLATFORM_TEXT_TO_TERMINATOR")
# The names that the text of the proof uses. It has them here, and reads no header.
PROOF_HEAD = "\n".join((
    "typedef unsigned long long embed_word;",
    "#define POOL_BYTES 1024ULL",
    "#define PLATFORM_TEXT_TO_TERMINATOR (~(embed_word)0)",
    "#define EMBED_TABLE_STORAGE static const",
    "#define EMBED_SIZEOF(thing) ((embed_word)sizeof(thing))",
    "#define EMBED_CALL(entry_, ArgsType_, ...) entry_(&(ArgsType_){__VA_ARGS__})",
    "typedef struct { void *dst; const void *src; embed_word bytes; } MemoriaCfg;",
    "typedef struct { const char *src; embed_word cap; } CatenaFinitaCfg;",
    "typedef struct { void (*cpy)(const MemoriaCfg *); "
    "void (*move_up)(const MemoriaCfg *); void (*move_down)(const MemoriaCfg *); } Memor;",
    "typedef struct { embed_word (*len)(const CatenaFinitaCfg *); } Cellul;",
    "extern const Memor memor;",
    "extern const Cellul cellul;",
    ""))
# functions that return a length with no bound, one with a bound, and one that compares such a length
PROOF_LENGTHS = "\n".join((
    "embed_word open_length(const char *text)",
    "{",
    "    return EMBED_CALL(cellul.len, CatenaFinitaCfg, .src = text, .cap = POOL_BYTES);",
    "}",
    "embed_word open_length_more(const char *text)",
    "{",
    "    const embed_word size = open_length(text);",
    "    return size + 1u;",
    "}",
    "embed_word shut_length(const char *text)",
    "{",
    "    return EMBED_CALL(cellul.len, CatenaFinitaCfg, .src = text, .cap = 8u);",
    "}",
    "int open_is(const char *text)",
    "{",
    "    return EMBED_CALL(cellul.len, CatenaFinitaCfg, .src = text, .cap = POOL_BYTES) != 0u;",
    "}",
    "typedef struct { embed_word (*of)(const char *); } OpenLengths;",
    "EMBED_TABLE_STORAGE OpenLengths open_lengths = {",
    "    .of = open_length,",
    "};",
    ""))
# the size of a thing, which is a constant whatever the thing holds
SIZE = re.compile(r"\b(?:EMBED_SIZEOF|sizeof)\s*\([^()]*\)")
CEILING = re.compile(r"^# unread ceiling: (\d+)$")
CALLER = re.compile(r"\bcall(?:er|ers|s)\b", re.I)
SOURCE = re.compile(r"\b(\w+\.c)\b")


def squash(text):
    """a text with its runs of white space removed, for a compare that a reflow leaves alone"""
    return re.sub(r"\s+", "", text)


@functools.lru_cache(maxsize=None)
def code(text):
    """a text with a space for each character of its comments, so that every place stays where it was"""
    return COMMENT.sub(lambda match: re.sub(r"[^\n]", " ", match.group(0)) if match.group(0)[0] == "/" else match.group(0),
                       text)


def balanced(text, at):
    """the text from `at`, just past the opening of a record, to the bracket that closes it"""
    depth = 1
    for end in range(at, len(text)):
        if text[end] in "({[":
            depth += 1
        elif text[end] in ")}]":
            depth -= 1
            if depth == 0:
                return text[at:end]
    return text[at:]


def fields(body):
    """the dst, src and bytes of a record, each at the record's own depth"""
    found = {}
    marks = []
    depth = 0
    for at, byte in enumerate(body):
        if byte in "({[":
            depth += 1
        elif byte in ")}]":
            depth -= 1
        elif (byte == ".") and (depth == 0):
            match = FIELD.match(body, at)
            if match:
                marks.append((match.group(1), match.end(), at))
    for index, (name, start, _) in enumerate(marks):
        stop = marks[index + 1][2] if index + 1 < len(marks) else len(body)
        found[name] = " ".join(body[start:stop].split()).rstrip(", ")
    return found


@functools.lru_cache(maxsize=None)
def heads(text):
    """where the body of each function of a text starts, in order, and the name of each with whether it is static"""
    starts, names = [], []
    for match in HEAD.finditer(text):
        if match.group(1) in WORDS or match.group(0).split()[0] in WORDS:
            continue
        # EMBED_INLINE is static inline
        starts.append(match.end())
        names.append((match.group(1), match.group(0).lstrip().startswith(("static ", "EMBED_INLINE "))))
    return starts, names


def function_of(text, offset):
    """the name of the function whose head comes last before `offset`, where its body starts, and whether it is static"""
    starts, names = heads(text)
    at = bisect.bisect_right(starts, offset) - 1
    return (names[at][0], starts[at], names[at][1]) if at >= 0 else ("", 0, False)


def outside(copy, reason):
    """whether the reason of a copy rests on callers that the tree does not know"""
    others = set(SOURCE.findall(reason)) - {os.path.basename(copy["path"])}
    return bool(CALLER.search(reason)) and ((not copy["static"]) or bool(others))


@functools.lru_cache(maxsize=None)
def settings(text):
    """each name that a text sets as a variable, with the places where it does, in order. A field of a record that a call
    takes, `.name =` or `->name =`, is none"""
    found = {}
    for match in SETTING.finditer(text):
        found.setdefault(match.group(1), []).append(match.end())
    return found


def unbounded(counted, text, start, stop, lengths):
    """whether `counted` counts a text without bound, itself or through the names that `text` sets from `start` to `stop`"""
    left, seen, found = [counted], set(), settings(text)
    while left:
        counted = left.pop()
        if UNBOUNDED.search(counted) or not lengths.isdisjoint(CALLED.findall(counted)):
            return True
        for name in set(NAME.findall(SIZE.sub("", counted))) - seen:
            seen.add(name)
            places = found.get(name, [])
            for place in places[bisect.bisect_left(places, start):bisect.bisect_right(places, stop)]:
                left.append(text[place:text.find(";", place)])
    return False


def sources(tops):
    """the path of each source under the folders `tops`, and its text"""
    for top in tops:
        for folder, folders, names in os.walk(top):
            folders.sort()
            for name in sorted(names):
                if name.endswith(ENDINGS):
                    path = os.path.join(folder, name)
                    yield path, open(path, encoding="utf-8", errors="replace").read()


def lengths_of(texts):
    """the names of the functions in `texts` that return an open length, and each member of a table that is one. A function
    that returns the length of another one of them is one too"""
    returns, members = [], []
    for text in map(code, texts):
        for match in RETURN.finditer(text):
            name, start, _ = function_of(text, match.start())
            if name:
                returns.append((name, match.group(1), text, start, match.start()))
        for match in TABLE.finditer(text):
            members += [(match.group(1) + "." + member, function) for member, function in MEMBER.findall(match.group(2))]
    lengths, count = set(), -1
    while count != len(lengths):
        count = len(lengths)
        lengths |= {name for name, returned, text, start, stop in returns if name not in lengths and counts(returned)
                    and unbounded(returned, text, start, stop, lengths)}
        lengths |= {member for member, function in members if function in lengths}
    return lengths


def counts(returned):
    """whether an expression can be a length: a length in a compare gives a yes or a no"""
    return not re.search(r"[<>=!]=|&&|\|\||(?<![-<>])[<>](?![<>])|!", returned)


def named_records(text):
    """each copy whose call has the address of a record with a name: where the call starts, and the record's words. The
    function of the call declares the record with them, and it changes none of them before the call"""
    found = []
    for match in NAMED.finditer(text):
        _, start, _ = function_of(text, match.start())
        name = match.group(1)
        before = text[start:match.start()]
        records = list(re.finditer(r"\bMemoriaCfg\s+%s\s*=\s*(?:\(MemoriaCfg\)\s*)?\{" % name, before))
        if records:
            after = before[records[-1].end():]
            words = balanced(after, 0)
            if not re.search(r"\b%s\s*(?:\.|=(?!=)|->)" % name, after[len(words):]):
                found.append((match.start(), words))
    return found


def unread_forms(path, text):
    """the place of each copy in `text` whose form the check does not read"""
    text = code(text)
    starts = {match.start() for match in START.finditer(text)} | {start for start, _ in named_records(text)}
    return ["%s:%d" % (path, text.count("\n", 0, match.start()) + 1) for match in COPY.finditer(text)
            if match.start() not in starts]


def copies_of(path, text, lengths):
    """each copy of the file `path`, which holds `text`, whose bytes count a text without bound"""
    whole, text = text, code(text)
    found, seen = [], {}
    # each call with its record, and where the search for the call's end begins
    calls = [(match.start(), balanced(text, match.end()), match.end()) for match in START.finditer(text)]
    calls += [(start, words, start) for start, words in named_records(text)]
    for begun, words, after in sorted(calls):
        copy = fields(words)
        if not {"dst", "src", "bytes"} <= set(copy):
            continue
        function, start, static = function_of(text, begun)
        if not unbounded(copy["bytes"], text, start, begun, lengths):
            continue
        same = (function, squash(copy["dst"]), squash(copy["src"]))
        seen[same] = seen.get(same, 0) + 1
        # The function's text from its head to the copy's end, with its comments, its white space left out. A read of the
        # copy rests on it, since a check that bounds the copy comes before it
        end = text.find(";", after)
        digest = hashlib.sha256(squash(whole[start:end]).encode("utf-8")).hexdigest()[:16]
        found.append({"path": path, "line": text.count("\n", 0, begun) + 1, "function": function,
                      "dst": copy["dst"], "src": copy["src"], "order": seen[same], "digest": digest, "static": static})
    return found


def candidates():
    """each copy whose bytes count a text without bound: its file, line, function, place, text and order in it. Then the
    place of each copy in a form that the check does not read. Last the count of the functions that give an open length"""
    tops = [os.path.join(ROOT, tree) for tree in TREES]
    deps = [os.path.join(dep, tree) for dep in sorted(glob.glob(os.path.join(ROOT, "deps", "*"))) for tree in DEPS_TREES]
    own = [(os.path.relpath(path, ROOT).replace(os.sep, "/"), text) for path, text in sources(tops)]
    lengths = lengths_of([text for _, text in own] + [text for _, text in sources(deps)])
    found, unread = [], []
    for path, text in own:
        found += copies_of(path, text, lengths)
        unread += unread_forms(path, text)
    return found, unread, len(lengths)


def library():
    """clang's library, from pip's libclang package where it is there, else from the newest LLVM of the system"""
    import clang.cindex as cindex
    try:
        cindex.Index.create()
        return cindex
    except cindex.LibclangError:
        pass
    # Debian and Ubuntu put it under each LLVM's own folder, as libclang-N.so.1 or libclang.so.1
    found = sorted(set(glob.glob("/usr/lib/llvm-*/lib/libclang-*.so.1") +
                       glob.glob("/usr/lib/llvm-*/lib/libclang.so.1")),
                   key=lambda path: int(re.search(r"llvm-(\d+)", path).group(1)))
    if not found:
        raise SystemExit("bounds_check: no libclang: pip install libclang")
    cindex.Config.set_library_file(found[-1])
    return cindex


def database():
    """the compile commands of every source, written by clangd_database.py: each file's flags"""
    os.makedirs(os.path.dirname(DATABASE), exist_ok=True)
    words = [sys.executable, "-I", os.path.join(ROOT, "utils", "maint", "engine", "clangd_database.py"), "--out",
             DATABASE, "--no-toolchain"]
    for tree in TREES:
        words += ["--under", tree]
    subprocess.run(words, check=True, stdout=subprocess.DEVNULL)
    flags = {}
    for entry in json.load(open(DATABASE, encoding="utf-8")):
        words = entry.get("arguments") or entry["command"].split()
        path = os.path.normpath(os.path.join(entry["directory"], entry["file"]))
        flags[os.path.relpath(path, ROOT).replace(os.sep, "/")] = [
            word for word in words[1:] if not word.endswith((".c", ".o")) and word not in ("-c", "-o")]
    return flags


def kind(cindex, cursor):
    """the type of an expression: an array's bytes, `literal N` for a string literal's, or `ptr`"""
    if cursor.kind == cindex.CursorKind.STRING_LITERAL:
        return "literal " + str(cursor.type.get_canonical().get_size())
    canonical = cursor.type.get_canonical()
    if canonical.kind == cindex.TypeKind.CONSTANTARRAY:
        return str(canonical.get_size())
    return "ptr"


def spelled_at(cindex, location):
    """where the characters of a location are in its file. For a word that a macro takes, that is the word itself, and not
    the start of the macro"""
    handle, line, column, offset = ctypes.c_void_p(), ctypes.c_uint(), ctypes.c_uint(), ctypes.c_uint()
    cindex.conf.lib.clang_getSpellingLocation(location, ctypes.byref(handle), ctypes.byref(line), ctypes.byref(column),
                                              ctypes.byref(offset))
    return offset.value


def typed(job, proof=None):
    """the types of each copy's place and text in one file, from clang's reading of it, or of the text `proof` in its place"""
    path, words, copies = job
    if not path.endswith(TYPED):
        return copies
    cindex = library()
    # clang writes a path in its own way, and Windows has two separators. A compare has both paths in the system's form
    whole = os.path.normpath(os.path.join(ROOT, path))
    held = None if proof is None else [(whole, proof)]
    unit = cindex.Index.create().parse(whole, args=words + ["-ferror-limit=0"], unsaved_files=held)
    # a file that clang reads with an error gives types that no one can rest on, as where clang lacks its headers
    for diagnostic in unit.diagnostics:
        if diagnostic.severity >= cindex.Diagnostic.Error:
            for copy in copies:
                copy["error"] = "%s:%d: %s" % (path, diagnostic.location.line, diagnostic.spelling)
            break
    text = proof or open(whole, encoding="utf-8", errors="replace").read()
    # clang counts bytes, and a character past ASCII has more than one
    text = text.encode("utf-8").decode("latin-1")
    lines = {copy["line"]: copy for copy in copies}
    done = set()
    for cursor in unit.cursor.walk_preorder():
        start = cursor.extent.start
        if (start.file is None) or (os.path.normpath(start.file.name) != whole):
            continue
        copy = lines.get(start.line)
        if (copy is None) or (cursor.kind != cindex.CursorKind.CALL_EXPR) or (start.line in done):
            continue
        done.add(start.line)
        for inner in cursor.walk_preorder():
            begin, end = inner.extent.start, inner.extent.end
            if (begin.file is None) or (end.file is None) or not inner.kind.is_expression():
                continue
            spelled = squash(text[spelled_at(cindex, begin):spelled_at(cindex, end)])
            for name in ("dst", "src"):
                if spelled == squash(copy[name].encode("utf-8").decode("latin-1")):
                    got = kind(cindex, inner)
                    # The outer match is the pointer that the array decays to, and the inner one keeps the array's
                    # type. A type that is no pointer wins
                    if (name + "_type" not in copy) or (got != "ptr"):
                        copy[name + "_type"] = got
    return copies


def fits(copy):
    """whether clang's types alone show that the place holds the text"""
    dst, src = copy.get("dst_type", "?"), copy.get("src_type", "?")
    if not dst.isdigit():
        return False
    if src.isdigit():
        return int(src) <= int(dst)
    return src.startswith("literal ") and int(src.split()[1]) <= int(dst)


def proved():
    """what the search does wrong on copies that the run makes itself: a line for each fault, and none where it is whole"""
    faults = []
    source, functions = PROOF_HEAD, {}

    def added(name, steps, count, want):
        nonlocal source
        for form, call in enumerate(CALLS):
            for copy in COPIES:
                function = "%s_%s_%d" % (name, copy, form)
                # an array in an array no smaller fits by its types, and a pointer never does
                places = "char *out, const char *text" if want != "fits" else "void"
                arrays = "" if want != "fits" else "    char out[8];\n    char text[8];\n"
                fields_text = ".dst = out, .src = text, .bytes = " + count
                source += "static int before_%s(void)\n{\n    return 0;\n}\nvoid %s(%s)\n{\n%s%s    %s;\n}\n" % (
                    function, function, places, arrays, steps, call % ("memor." + copy, "MemoriaCfg", fields_text))
                functions[function] = want

    for number, cap in enumerate(CAPS):
        for form, call in enumerate(CALLS):
            length = call % ("cellul.len", "CatenaFinitaCfg", ".src = text, .cap = " + cap)
            named = "%d_%d" % (number, form)
            added("inside_" + named, "", length + " + 1u", "row")
            added("name_" + named, "    const embed_word size = %s;\n" % length, "size", "row")
            added("names_" + named, "    const embed_word size = %s;\n    const embed_word all = size + 1u;\n" % length,
                  "all", "row")
            added("sized_" + named, "    const embed_word size = %s;\n    const embed_word held = size;\n" % length,
                  "EMBED_SIZEOF(held) + sizeof(held)", "none")
            added("fits_" + named, "    const embed_word size = %s;\n" % length, "size", "fits")
    # a length that a function returns: by its name, by its member of a table, and through a second function
    source += PROOF_LENGTHS
    for number, length in enumerate(("open_length(text)", "open_lengths.of(text)", "open_length_more(text)")):
        added("function_%d" % number, "", length + " + 1u", "row")
        added("function_name_%d" % number, "    const embed_word size = %s;\n" % length, "size", "row")
    for number, length in enumerate(("shut_length(text)", "(embed_word)open_is(text)")):
        added("shut_%d" % number, "", length, "none")
    added("bound", "    const embed_word size = cellul.len(&(CatenaFinitaCfg){.src = text, .cap = 8u});\n", "size", "none")
    # a record with a name, which each of two calls gets by its address. Its count is open in one, and has a bound in the other
    for name, cap, want in (("open", "POOL_BYTES", "row"), ("shut", "8u", "none")):
        function = "record_" + name
        source += ("void %s(char *out, const char *text)\n{\n    const embed_word size = cellul.len(&(CatenaFinitaCfg){.src = text, "
                   ".cap = %s});\n    const MemoriaCfg held = {.dst = out, .src = text, .bytes = size};\n    if (out < text)\n    {\n"
                   "        memor.move_down(&held);\n    }\n    else\n    {\n        memor.move_up(&held);\n    }\n}\n") % (function, cap)
        functions[function] = want
    lengths = lengths_of([source])
    if lengths != {"open_length", "open_length_more", "open_lengths.of"}:
        faults.append("the functions that return an open length are " + ", ".join(sorted(lengths)))
    # a comment that names a copy is no copy, and a string with the marks of a comment is no comment
    source += "// a word on memor.cpy, or on /* memor.move_up(\nconst char *const marks = \"// /*\";\n"
    form = "void third(const MemoriaCfg *copy)\n{\n    memor.cpy(copy);\n}\n"
    if unread_forms("proof", source) or (unread_forms("proof", source + form) != ["proof:%d" % (source.count("\n") + 3)]):
        faults.append("a copy in a fourth form is not found, or one in a known form is")
    form = "void changed(char *out, const char *text, embed_word size)\n{\n    MemoriaCfg held = {.dst = out, .src = text, .bytes = 1u};\n" \
           "    held.bytes = size;\n    memor.cpy(&held);\n}\n"
    if unread_forms("proof", form) != ["proof:5"]:
        faults.append("a record that its function changes before the call is not found")
    if sum(copy["function"] == "record_open" for copy in copies_of("proof", source, lengths)) != 2:
        faults.append("two calls with one record are not two copies")
    copies = typed(("bounds_proof.c", ["-std=c11"], copies_of("bounds_proof.c", source, lengths)), source)
    faults += sorted({"clang does not read it: " + copy["error"] for copy in copies if "error" in copy})
    got = {copy["function"]: "fits" if fits(copy) else "row" for copy in copies}
    for function, want in functions.items():
        if got.get(function, "none") != want:
            faults.append("%s is %s, and it has to be %s" % (function, got.get(function, "none"), want))
    # the same copies in a file with no types: each one that clang shows to fit needs a row there
    apart = typed(("bounds_proof.cu", [], copies_of("bounds_proof.cu", source, lengths)), source)
    faults += ["%s fits with no types" % copy["function"] for copy in apart if fits(copy)]
    if len(apart) != len(copies):
        faults.append("a .cu has %d copies, and the same text as a .c has %d" % (len(apart), len(copies)))
    faults += ["a copy with the name of no function: " + name for name in sorted(set(got) - set(functions))]
    return faults, len(functions)


def key(copy):
    """what a row of bounds_read.tsv names: the file, the function, the place, the text and its order among the same"""
    return (copy["path"], copy["function"], squash(copy["dst"]), squash(copy["src"]), str(copy["order"]))


def rows():
    """the rows of bounds_read.tsv by what each names, with each one's verdict, digest and reason, and the ceiling"""
    read, ceiling = {}, None
    for line in open(READ, encoding="utf-8"):
        line = line.rstrip("\n")
        stated = CEILING.match(line)
        if stated:
            ceiling = int(stated.group(1))
        if (not line) or line.startswith("#"):
            continue
        parts = line.split("\t")
        if len(parts) != 8 or parts[5] not in ("bounded", "unread"):
            raise SystemExit("bounds_check: a row of bounds_read.tsv is not path, function, dst, src, order, "
                             "bounded or unread, digest, reason: " + line[:120])
        read[(parts[0], parts[1], squash(parts[2]), squash(parts[3]), parts[4])] = (parts[5], parts[6], parts[7])
    if ceiling is None:
        raise SystemExit("bounds_check: bounds_read.tsv states no unread ceiling")
    return read, ceiling


def main():
    parser = argparse.ArgumentParser(description="each copy of a text by its own length held to its place's room")
    parser.add_argument("--rows", action="store_true", help="print a row for each copy that has none")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 1, help="the files read at once")
    args = parser.parse_args()
    faults, proofs = proved()
    for fault in faults:
        print("bounds_check: the search fails its own proof: " + fault)
    if faults:
        return 1
    print("bounds_check: the search is right on each of its own %d copies" % proofs)
    found, unread_places, lengths = candidates()
    for place in unread_places:
        print("bounds_check: a copy in a form that the check does not read: " + place)
    if unread_places:
        return 1
    print("bounds_check: %d functions and members of tables return an open length" % lengths)
    flags = database()
    by_file = {}
    for copy in found:
        by_file.setdefault(copy["path"], []).append(copy)
    jobs = [(path, flags.get(path, []), copies) for path, copies in sorted(by_file.items())]
    with multiprocessing.Pool(max(1, args.jobs)) as pool:
        typed_copies = [copy for copies in pool.map(typed, jobs) for copy in copies]
    errors = sorted({copy["error"] for copy in typed_copies if "error" in copy})
    for error in errors:
        print("bounds_check: clang read a file with an error: " + error)
    if errors:
        return 1
    read, ceiling = rows()
    unlisted, changed, resting, matched = [], [], [], set()
    for copy in typed_copies:
        if fits(copy):
            continue
        if key(copy) not in read:
            unlisted.append(copy)
            continue
        matched.add(key(copy))
        verdict, digest, reason = read[key(copy)]
        if (verdict == "bounded") and outside(copy, reason):
            resting.append(copy)
        # a bounded row rests on the text before the copy, and a change to that text asks for a new read
        if (verdict == "bounded") and (digest != copy["digest"]):
            changed.append(copy)
    stale = sorted(set(read) - matched)
    unread = sum(1 for verdict, _, _ in read.values() if verdict == "unread")
    bounded = sum(1 for row in matched if read[row][0] == "bounded")
    passing = sum(1 for copy in typed_copies if fits(copy))
    print("bounds_check: %d copies by a text's own length, %d fit by their types, %d read and bounded, %d unread "
          "of a ceiling of %d" % (len(typed_copies), passing, bounded, unread, ceiling))
    for copy in unlisted + changed:
        print("  %s: %s:%d %s, %s into %s (%s into %s)" % (
            "no row" if copy in unlisted else "changed since its read", copy["path"], copy["line"], copy["function"],
            copy["src"], copy["dst"], copy.get("src_type", "?"), copy.get("dst_type", "?")))
        if args.rows:
            print("\t".join([copy["path"], copy["function"], copy["dst"], copy["src"], str(copy["order"]),
                             "bounded", copy["digest"], "WHY"]))
    for copy in resting:
        print("  a reason that rests on callers: %s:%d %s, %s into %s" % (copy["path"], copy["line"], copy["function"],
                                                                         copy["src"], copy["dst"]))
    for row in stale:
        print("  stale row, no copy matches it: %s %s %s into %s" % (row[0], row[1], row[3], row[2]))
    if unread > ceiling:
        print("  the unread rows number %d, past their ceiling of %d" % (unread, ceiling))
    elif unread < ceiling:
        print("  the unread rows number %d: lower the ceiling to that" % unread)
    return 1 if (unlisted or changed or resting or stale or (unread > ceiling)) else 0


if __name__ == "__main__":
    sys.exit(main())
