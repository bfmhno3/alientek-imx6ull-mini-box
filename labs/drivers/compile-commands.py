#!/usr/bin/env python3
"""Tell the editor how the driver sources of this repository are compiled.

Kbuild records the command for every object it builds in the lab's build
directory. Take the commands from there.
"""

import json
import shlex
import sys
from pathlib import Path

here = Path(__file__).resolve().parent
repo = here.parent.parent
# GCC options that clang rejects.
GCC_ONLY = {
    "-fconserve-stack",
    "-fno-allow-store-data-races",
    "-fno-ipa-sra",
    "-femit-struct-debug-detailed=any",
    "-mno-fdpic",
    "-mword-relocations",
}
GCC_ONLY_PREFIXES = (
    "-Wp,",
    "-fmin-function-alignment=",
    "-fzero-init-padding-bits=",
    "-fsanitize=bounds-strict",
    "-mstack-protector-guard",
)


def commands(build):
    """Yield (source, directory, arguments) for the objects of a build."""
    for record in sorted(build.glob("*/.*.o.cmd")):
        values = dict(
            line.split(" := ", 1)
            for line in record.read_text().splitlines()
            if line.startswith(("savedcmd_", "source_"))
        )
        source = next((v for k, v in values.items() if k.startswith("source_")), "")
        command = next((v for k, v in values.items() if k.startswith("savedcmd_")), "")
        # Skip what Kbuild generates, such as the .mod.c files.
        if not source.startswith(f"{here}/") or not command:
            continue
        arguments = shlex.split(command.replace("$$", "$").replace("\\#", "#"))
        # Kbuild may append another command after the compiler's.
        arguments = arguments[: arguments.index(source) + 1]
        yield (
            source,
            record.parent,
            [
                a
                for a in arguments
                if a not in GCC_ONLY and not a.startswith(GCC_ONLY_PREFIXES)
            ],
        )


entries = [
    {"directory": str(directory), "file": source, "arguments": arguments}
    for build in sorted(here.glob("[0-9]*/*/build"))
    for source, directory, arguments in commands(build)
]
if not entries:
    sys.exit("error: no driver build yet, run: just drivers build 01-char-dev solution")

output = repo / "compile_commands.json"
if output.exists():
    # Keep what the other stages put there.
    entries += [
        e
        for e in json.loads(output.read_text())
        if not Path(e["file"]).is_relative_to(here)
    ]
output.write_text(json.dumps(entries, indent=2) + "\n")
print(f"{output.relative_to(repo)}: {len(entries)} files")
