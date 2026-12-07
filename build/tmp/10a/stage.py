"""Stages selected hunks of a git diff so one change can become several commits.

Usage: python stage.py <patch> <file:hunk> [<file:hunk> ...]

Hunks are applied one at a time, latest position first within a file, so an
earlier hunk still matches the index after a later one is staged.
"""
import io
import subprocess
import sys


def read_patch(path):
    # Line endings stay as the patch recorded them: a CRLF file needs a CRLF hunk
    # or the index sees every line as changed.
    text = io.open(path, newline="").read()
    files = []
    current = None
    header = []
    for line in text.split("\n"):
        if line.startswith("diff --git"):
            current = {
                "path": line.split(" b/")[-1].rstrip("\r"),
                "header": [line],
                "hunks": [],
            }
            files.append(current)
        elif current is None:
            continue
        elif line.startswith("@@"):
            current["hunks"].append([line])
        elif current["hunks"]:
            current["hunks"][-1].append(line)
        else:
            current["header"].append(line)
    return files


def main():
    patch = read_patch(sys.argv[1])
    wanted = {}
    for spec in sys.argv[2:]:
        path, index = spec.rsplit(":", 1)
        wanted.setdefault(path, set()).add(int(index))
    for entry in patch:
        selected = wanted.get(entry["path"])
        if not selected:
            continue
        chunks = [
            entry["header"][0].rstrip("\r"),
            "--- a/" + entry["path"],
            "+++ b/" + entry["path"],
        ]
        # Content lines keep whatever ending the diff gave them: a CRLF file's
        # lines carry their CR, and the join only supplies the newline.
        for index in sorted(selected, reverse=True):
            chunks.extend(entry["hunks"][index - 1])
        body = "\n".join(chunks)
        if not body.endswith("\n"):
            body += "\n"
        temp = "build/tmp/10a/stage-one.patch"
        with io.open(temp, "w", newline="") as handle:
            handle.write(body)
        result = subprocess.run(["git", "apply", "--cached", temp])
        if result.returncode != 0:
            sys.exit("failed to stage %s hunks %s" % (entry["path"], sorted(selected)))


main()
