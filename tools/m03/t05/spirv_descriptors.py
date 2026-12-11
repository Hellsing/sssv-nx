#!/usr/bin/env python3
"""Extract descriptor and interface requirements from pinned RT64 SPIR-V blobs.

Input is the `*.spirv.c` set emitted by the M02 desktop build from the pinned
RT64 revision. The tool is read-only and emits a deterministic Markdown/JSON
manifest; it is a V03 static fixture, not a hardware result.

No game data is read. The blobs are compiled shaders from RT64, which is a
third-party renderer pinned by this project.

Usage:
    python tools/m03/t05/spirv_descriptors.py \
        --root ..\\SSSV-upstream\\build-m02 \
        --out docs/m03/t05/v03
"""

from __future__ import annotations

import argparse
import json
import re
from dataclasses import dataclass, field
from pathlib import Path

MAGIC = 0x07230203

# SPIR-V opcodes used here.
OP_NAME = 5
OP_ENTRY_POINT = 15
OP_EXECUTION_MODE = 16
OP_TYPE_IMAGE = 25
OP_TYPE_SAMPLED_IMAGE = 27
OP_TYPE_ARRAY = 28
OP_TYPE_RUNTIME_ARRAY = 29
OP_TYPE_STRUCT = 30
OP_TYPE_POINTER = 32
OP_CONSTANT = 43
OP_VARIABLE = 59
OP_DECORATE = 71
OP_MEMBER_DECORATE = 72

DECORATION_BLOCK = 2
DECORATION_BUFFER_BLOCK = 3
DECORATION_BINDING = 33
DECORATION_DESCRIPTOR_SET = 34

STORAGE_CLASSES = {
    0: "UniformConstant",
    1: "Input",
    2: "Uniform",
    3: "Output",
    4: "Workgroup",
    6: "Private",
    9: "PushConstant",
    12: "StorageBuffer",
}

EXECUTION_MODELS = {0: "Vertex", 4: "Fragment", 5: "GLCompute"}


@dataclass
class Descriptor:
    set: int = -1
    binding: int = -1
    storage_class: str = ""
    pointee: str = ""
    kind: str = ""
    count: str = "1"


@dataclass
class Shader:
    name: str
    path: str
    stage: str = ""
    workgroup: str = ""
    descriptors: list[Descriptor] = field(default_factory=list)
    push_constant_bytes: int = 0
    interface_vars: int = 0


def read_blob(path: Path) -> bytes:
    text = path.read_text(encoding="utf-8", errors="replace")
    match = re.search(r"=\s*\{([^}]*)\}", text, re.S)
    if not match:
        raise ValueError(f"no array initializer in {path}")
    values = [int(part, 10) for part in match.group(1).replace("\n", " ").split(",") if part.strip()]
    data = bytes((value & 0xFF) for value in values)
    if len(data) % 4 != 0:
        raise ValueError(f"blob length not a multiple of 4 in {path}")
    return data


def parse(data: bytes, path: str, name: str) -> Shader:
    words = [int.from_bytes(data[i : i + 4], "little") for i in range(0, len(data), 4)]
    if not words or words[0] != MAGIC:
        raise ValueError(f"bad SPIR-V magic in {path}")

    shader = Shader(name=name, path=path)
    names: dict[int, str] = {}
    decorations: dict[int, dict[int, int]] = {}
    member_decorations: dict[int, dict[int, dict[int, int]]] = {}
    types: dict[int, tuple] = {}
    constants: dict[int, int] = {}
    variables: list[tuple[int, int, int]] = []  # type id, result id, storage class
    block_types: set[int] = set()
    buffer_block_types: set[int] = set()

    index = 5
    while index < len(words):
        word = words[index]
        count = word >> 16
        opcode = word & 0xFFFF
        if count == 0:
            break
        operands = words[index + 1 : index + count]

        if opcode == OP_NAME and len(operands) >= 2:
            raw = b"".join(int(value).to_bytes(4, "little") for value in operands[1:])
            names[operands[0]] = raw.split(b"\0", 1)[0].decode("utf-8", "replace")
        elif opcode == OP_ENTRY_POINT and len(operands) >= 3:
            model = operands[0]
            entry = operands[1]
            shader.stage = EXECUTION_MODELS.get(model, f"model{model}")
            shader.interface_vars = len(operands[3:])
            names.setdefault(entry, f"entry{entry}")
        elif opcode == OP_EXECUTION_MODE and len(operands) >= 3:
            if operands[1] == 17 and len(operands) >= 5:  # LocalSize
                shader.workgroup = f"{operands[2]}x{operands[3]}x{operands[4]}"
        elif opcode == OP_DECORATE and len(operands) >= 2:
            target, decoration = operands[0], operands[1]
            if decoration in (DECORATION_BINDING, DECORATION_DESCRIPTOR_SET) and len(operands) >= 3:
                decorations.setdefault(target, {})[decoration] = operands[2]
            else:
                decorations.setdefault(target, {})[decoration] = 0
            if decoration in (DECORATION_BLOCK, DECORATION_BUFFER_BLOCK):
                block_types.add(target)
            if decoration == DECORATION_BUFFER_BLOCK:
                buffer_block_types.add(target)
        elif opcode == OP_MEMBER_DECORATE and len(operands) >= 3:
            target, member, decoration = operands[0], operands[1], operands[2]
            member_decorations.setdefault(target, {}).setdefault(member, {})[decoration] = 0
        elif opcode == OP_TYPE_POINTER and len(operands) >= 3:
            types[operands[0]] = ("pointer", operands[1], operands[2])
        elif opcode == OP_TYPE_IMAGE and len(operands) >= 8:
            types[operands[0]] = (
                "image",
                operands[1],  # sampled type
                operands[2],  # dim
                operands[4],  # arrayed
                operands[5],  # multisampled
                operands[6],  # sampled (0 unknown, 1 sampled, 2 storage)
                operands[7],  # image format
            )
        elif opcode == OP_TYPE_SAMPLED_IMAGE and len(operands) >= 2:
            types[operands[0]] = ("sampled_image", operands[1])
        elif opcode == OP_TYPE_ARRAY and len(operands) >= 3:
            types[operands[0]] = ("array", operands[1], operands[2])
        elif opcode == OP_TYPE_RUNTIME_ARRAY and len(operands) >= 2:
            types[operands[0]] = ("runtime_array", operands[1])
        elif opcode == OP_TYPE_STRUCT:
            types[operands[0]] = ("struct", tuple(operands[1:]))
        elif opcode == OP_CONSTANT and len(operands) >= 3:
            constants[operands[1]] = operands[2]
        elif opcode == OP_VARIABLE and len(operands) >= 3:
            variables.append((operands[0], operands[1], operands[2]))

        index += count

    for type_id, result_id, storage_class in variables:
        if storage_class not in (0, 2, 9, 12):
            continue
        pointer = types.get(type_id)
        if not pointer or pointer[0] != "pointer":
            continue
        pointee_id = pointer[2]
        kind, count, pointee = describe_descriptor(
            types, pointee_id, constants, block_types, buffer_block_types, storage_class
        )
        if kind is None:
            continue
        deco = decorations.get(result_id, {})
        descriptor = Descriptor(
            set=deco.get(DECORATION_DESCRIPTOR_SET, -1),
            binding=deco.get(DECORATION_BINDING, -1),
            storage_class=STORAGE_CLASSES.get(storage_class, str(storage_class)),
            pointee=pointee,
            kind=kind,
            count=count,
        )
        shader.descriptors.append(descriptor)
        if storage_class == 9 and kind == "PushConstant":
            shader.push_constant_bytes = estimate_struct_size(types, member_decorations, pointee_id)

    shader.descriptors.sort(key=lambda d: (d.set, d.binding))
    return shader


def describe_descriptor(types, pointee_id, constants, block_types, buffer_block_types, storage_class):
    """Return (kind, count, pointee description) for a pointer pointee."""
    node = types.get(pointee_id)
    if node is None:
        return None, "1", "unknown"
    tag = node[0]

    if tag == "array":
        element = node[1]
        length_id = node[2]
        length = constants.get(length_id, 0)
        kind, _, inner = describe_descriptor(
            types, element, constants, block_types, buffer_block_types, storage_class
        )
        return kind, str(length), inner
    if tag == "runtime_array":
        kind, _, inner = describe_descriptor(
            types, node[1], constants, block_types, buffer_block_types, storage_class
        )
        return kind, "runtime", inner
    if tag == "sampled_image":
        image = types.get(node[1], ())
        return "CombinedImageSampler", "1", image_kind(image)
    if tag == "image":
        sampled = node[5]
        if sampled == 1:
            kind = "SampledImage"
        elif sampled == 2:
            kind = "StorageImage"
        else:
            kind = "ImageUnknown"
        return kind, "1", image_kind(node)
    if tag == "struct":
        if storage_class == 9:
            return "PushConstant", "1", "struct"
        if storage_class == 12:
            return "StorageBuffer", "1", "struct"
        if pointee_id in buffer_block_types:
            return "StorageBuffer", "1", "struct"
        if pointee_id in block_types:
            return "UniformBuffer", "1", "struct"
        return None, "1", "struct"
    return None, "1", tag


def image_kind(node) -> str:
    if not node or node[0] != "image":
        return "image"
    dim = {0: "1D", 1: "2D", 2: "3D", 3: "Cube", 5: "Buffer"}.get(node[2], f"dim{node[2]}")
    arrayed = "array" if node[3] else ""
    return f"{dim}{arrayed}"


def estimate_struct_size(types, member_decorations, type_id) -> int:
    # Offsets are not extracted here; SPIR-V Offset decorations would be needed
    # for an exact size. The manifest records the symbolic block instead.
    return 0


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()

    shaders: list[Shader] = []
    for path in sorted(args.root.rglob("*.spirv.c")):
        name = path.name.replace(".hlsl.spirv.c", "").replace(".spirv.c", "")
        try:
            relative = path.relative_to(args.root).as_posix()
            shaders.append(parse(read_blob(path), relative, name))
        except ValueError as error:
            print(f"[skip] {path}: {error}")

    shaders.sort(key=lambda s: (s.stage, s.name))

    args.out.mkdir(parents=True, exist_ok=True)
    json_path = args.out / "spirv-descriptor-manifest.json"
    md_path = args.out / "spirv-descriptor-manifest.md"

    json_path.write_text(
        json.dumps(
            [
                {
                    "name": s.name,
                    "path": s.path,
                    "stage": s.stage,
                    "workgroup": s.workgroup,
                    "interface_vars": s.interface_vars,
                    "descriptors": [d.__dict__ for d in s.descriptors],
                }
                for s in shaders
            ],
            indent=2,
        )
        + "\n",
        encoding="utf-8",
        newline="\n",
    )

    lines = [
        "# Pinned RT64 SPIR-V descriptor manifest",
        "",
        "Generated by `tools/m03/t05/spirv_descriptors.py` from the M02 desktop build's",
        "`*.spirv.c` blobs. This is a static V03 fixture: it records declared descriptor",
        "requirements, not hardware behaviour.",
        "",
        f"- Shaders parsed: **{len(shaders)}**",
        f"- Compute: **{sum(1 for s in shaders if s.stage == 'GLCompute')}**",
        f"- Fragment: **{sum(1 for s in shaders if s.stage == 'Fragment')}**",
        f"- Vertex: **{sum(1 for s in shaders if s.stage == 'Vertex')}**",
        "",
        "| Shader | Stage | Workgroup | Set | Binding | Storage class | Type | Count |",
        "|---|---|---|---|---|---|---|---|",
    ]
    for shader in shaders:
        if not shader.descriptors:
            lines.append(
                f"| `{shader.name}` | {shader.stage} | {shader.workgroup or '-'} | - | - | - | no descriptors | - |"
            )
            continue
        for descriptor in shader.descriptors:
            lines.append(
                f"| `{shader.name}` | {shader.stage} | {shader.workgroup or '-'} | "
                f"{descriptor.set} | {descriptor.binding} | {descriptor.storage_class} | "
                f"{descriptor.kind} | {descriptor.count} |"
            )
    lines.append("")
    lines.append("## Per-stage descriptor maxima")
    lines.append("")
    for stage in sorted({s.stage for s in shaders}):
        maxima: dict[tuple[int, int], int] = {}
        for shader in shaders:
            if shader.stage != stage:
                continue
            for descriptor in shader.descriptors:
                key = (descriptor.set, descriptor.binding)
                count = 1 if descriptor.count in ("1", "runtime") else int(descriptor.count)
                maxima[key] = max(maxima.get(key, 0), count)
        lines.append(f"### {stage}")
        lines.append("")
        lines.append(f"- Distinct (set, binding) pairs across all {stage} shaders: **{len(maxima)}**")
        if maxima:
            sets = sorted({key[0] for key in maxima})
            for set_index in sets:
                lines.append(
                    f"- Set {set_index}: bindings "
                    + ", ".join(str(key[1]) for key in sorted(maxima) if key[0] == set_index)
                )
        lines.append("")

    md_path.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print(f"parsed {len(shaders)} shaders -> {json_path} , {md_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
