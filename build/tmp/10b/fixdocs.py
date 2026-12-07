"""Replays the three documentation commits so each adds only its own lines."""
import io
import subprocess
import sys

FOOTER = ("\n\nGenerated with Codebuff \U0001F916\n"
          "Co-Authored-By: Codebuff <noreply@codebuff.com>\n")

CDMM_DOC = "docs/memory-model/cdmm.md"
VERSION = "docs/VERSION_LOG.md"


def read(path):
    return io.open(path, newline="", encoding="utf-8").read()


def write(path, text):
    with io.open(path, "w", newline="", encoding="utf-8") as handle:
        handle.write(text)


def lines(text):
    return [line + "\r\n" for line in text.split("\n")]


def commit(path, message):
    subprocess.run(["git", "add", path], check=True)
    subprocess.run(["git", "commit", "-q", "-m", message + FOOTER], check=True)


def insert(path, anchor, block, message):
    text = read(path)
    if text.count(anchor) != 1:
        sys.exit("%s: anchor found %d times" % (path, text.count(anchor)))
    write(path, text.replace(anchor, "".join(lines(block)) + anchor, 1))
    commit(path, message)


DOC_ANCHOR = "### A dynamic array is a field\r\n"
DOC_HEAD = """### A reset ends the generation

`nrq_cdmm_pool_reset` runs the same per-slot pass a destroy does, in the order that
makes a stale pointer harmless:
"""
DOC_STEPS = """1. The live bitmap is scanned and every live slot's records run, newest first, so a
   slot's fields are destroyed while the payload is still readable.
2. The optional pool destructor runs, then the slot's generation advances and the
   payload is poisoned and linked back onto its chunk's free list.
3. After every chunk has been walked, the record table is cleared once. A chunk that
   held no live slot could not have registered anything, so the next generation
   begins with nothing to inherit.
"""
DOC_CLOSING = """The generation bump is what makes the reset a boundary rather than a fast free: a
pointer handed out in the generation that just ended fails its checked release
against the slot's new generation even before that slot is reused, and the liveness
bit refuses it again afterwards.
"""
DOC_BLANK = "\n"

insert(CDMM_DOC, DOC_ANCHOR, DOC_HEAD + DOC_BLANK,
       "docs(memory-model): open the reset section with what it ends")
insert(CDMM_DOC, DOC_CLOSING.replace("\n", "\r\n") if False else DOC_ANCHOR,
       DOC_STEPS + DOC_BLANK,
       "docs(memory-model): list the order a reset walks a slot in")
insert(CDMM_DOC, DOC_ANCHOR, DOC_CLOSING + DOC_BLANK,
       "docs(memory-model): explain why the generation moves on reset")

LOG_ANCHOR = "---\r\n\r\n## Version 0.647-beta"
LOG_HEAD = """#### Micro-phase 10b: pool resets and the integration proof

- `nrq_cdmm_pool_reset` ends a generation properly: every live slot runs the
  teardowns registered for it before its payload is poisoned, its generation word
  advances so a pointer from the generation that just ended fails
  `nrq_cdmm_pool_release_checked`, and the record table is cleared once the whole
  pool has been walked, so the next generation inherits nothing.
- `CdmmPoolTest.ResetRunsLiveTeardownsAndEndsTheGeneration` proves both halves at
  once: two slots holding arrays come back to the live count they started at, no
  slot is live afterwards, and both stale generations are refused.
- `CdmmPoolTest.AResetLeavesNoTeardownForTheNextGeneration` and
  `CdmmPoolTest.EachResetAdvancesTheGenerationOnce` pin the registry clear and the
  counter: a reused slot frees only what it owns, and a second reset moves the
  generation again.
"""
LOG_PROOF = """- `positive/pool_managed_payload` is the end-to-end pool proof: four identical
  8192-byte payload sites exceed the frame budget, so the classifier claims them as
  a pool ("repeated layout (4 sites)"), each slot registers its array teardown, and
  the pool destroys the four buffers before it releases its chunks - four live
  arrays inside the frame, none after it.
- A loop-scoped pooled region still emits a broken loop: the induction variable's
  increment block comes out empty and no scope-exit destroy is emitted, so a loop
  the classifier pools does not run. The frame-scoped pool path is the one the
  fixture proves; the loop path is the first item for 10c.
"""

insert(VERSION, LOG_ANCHOR, LOG_HEAD + DOC_BLANK,
       "docs(version): record the pool reset semantics and their tests")
insert(VERSION, LOG_ANCHOR, LOG_PROOF + DOC_BLANK,
       "docs(version): record the pool proof and the loop-scoped gap")
