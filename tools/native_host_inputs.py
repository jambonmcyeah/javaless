"""Merge already-verified native dependency inputs without losing archive order."""

from __future__ import annotations

from pathlib import Path


def merge_host_inputs(*dependencies: dict) -> dict:
    """Preserve each manifest's consumer-before-dependency static archive order.

    DEX and Binder share libbase. Keeping its first occurrence would place it
    before Binder; blindly appending both lists would repeat it. Merge those
    ordering constraints and emit each physical artifact once instead. Commands
    retain their declared paths; resolving symlinks is only for identity checks.
    """
    libraries: dict[Path, Path] = {}
    successors: dict[Path, set[Path]] = {}
    incoming: dict[Path, int] = {}
    includes: dict[Path, Path] = {}
    definitions: dict[str, str] = {}
    flags = []
    for dependency in dependencies:
        sequence = []
        for value in dependency["libraries"]:
            path = Path(value)
            identity = path.resolve(strict=True)
            libraries.setdefault(identity, path)
            successors.setdefault(identity, set())
            incoming.setdefault(identity, 0)
            if identity not in sequence:
                sequence.append(identity)
        for consumer, requirement in zip(sequence, sequence[1:]):
            if requirement not in successors[consumer]:
                successors[consumer].add(requirement)
                incoming[requirement] += 1
        for value in dependency["include_roots"]:
            path = Path(value)
            includes.setdefault(path.resolve(strict=True), path)
        for definition in dependency["defines"]:
            name = definition.partition("=")[0]
            if name in definitions and definitions[name] != definition:
                raise ValueError("Native host dependencies define incompatible " + name)
            definitions[name] = definition
        # Link flags can contain ordered option/argument pairs; do not deduplicate
        # individual tokens (such as -Xlinker) or rearrange them.
        flags.extend(dependency["link_flags"])

    pending = list(libraries)
    ordered = []
    while pending:
        ready = next((identity for identity in pending if incoming[identity] == 0), None)
        if ready is None:
            raise ValueError("Native host manifests have conflicting static archive order")
        pending.remove(ready)
        ordered.append(libraries[ready])
        for requirement in successors[ready]:
            incoming[requirement] -= 1
    return {"libraries": ordered, "include_roots": list(includes.values()),
            "defines": list(definitions.values()), "link_flags": flags}
