# maint

**Purpose:** Find the tool that maintains one part of this repository, and know where a new script belongs before you add it.
**Scope:** `utils/maint/`

Nothing here reads a corpus to answer a research question. That is `examples/`. Everything here acts on the repository: its records, its gates, its prose, its dependencies, its research papers, and the material it ingests.

## Every script sits in a category and none sit loose

A directory with no membership rule collects whatever nobody had a better place for. `tools/` was that directory until it had fifty three files. Each category below states a rule, and a stated rule is what a directory needs to stay in order. A script that satisfies no rule means that the rule set is incomplete. The fix is a new category with its own stated rule.

| directory    | what belongs in it                                                                                              |
| ------------ | --------------------------------------------------------------------------------------------------------------- |
| `source/`    | tools that read source text as text, without running it                                                         |
| `engine/`    | checks of one engine implementation against another                                                             |
| `tree/`      | what this repository itself contains and writes                                                                 |
| `prose/`     | the writing in this tree, measured against human writing                                                        |
| `texbuild/`  | building the theory research papers                                                                             |
| `claims/`    | every public claim checked against the latest result in the theory                                                 |

## What each holds

**`source/`.** `codemask.py` says which bytes of a C file are code. `strip_comments.py` and `readclean.py` remove comments, and a reader or a rewrite then meets no prose in the way. `dedup.py` finds the same code written twice under different names. `src2png.py` renders source to pages for a survey at image density.

`bounds_check.py` reads each C file of `ui` and `includes` through clang's library. It finds each copy whose bytes are the length of the text it copies. A copy that its types show to fit passes. Every other copy needs a row of `bounds_read.tsv`. A row says why a person found the copy sound, or marks a copy that no one read yet, under a ceiling. A row stops matching once the code before its copy changes, and the `bounds` workflow runs the check on each change to that C.

**`tree/`.** `write_survey.py` reads every script for the files it opens and reports where each one lands. The list of what this tree writes comes from a check, and not from memory.

**`claims/`.** `claim_check.py` reads the numbers that a reader meets first: in `README.md`, in each page under `docs/` and in the abstract of each research paper. It asks the theory whether it still holds each one, or took it back. A claim that the theory took back ends the run with 1. `.githooks/pre-commit` runs it whenever one of those pages or the theory is in the index. `claims_read.tsv` holds what a person read and found sound, one row each, and a row stops matching once the answer changes.

**Author:** dstroy0 (Douglas Quigg) <dquigg123@gmail.com>
