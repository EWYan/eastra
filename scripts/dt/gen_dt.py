#!/usr/bin/env python3
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
"""Device-tree configuration generator.

Reads a compiled device tree blob (DTB), matches its nodes against
driver-side Jinja2 templates, and renders one C source file per driver
containing initialized configuration instances.

How it fits together:

  boards/<board>/board.dts      board hardware description (DT source)
      | dtc (driven by CMake)
      v
  build/<board>/board.dtb
      | this script (driven by CMake)
      v
  build/<board>/dt/<output>.c   one file per driver template
  build/<board>/dt/include/dt_devices.h   extern declarations

Driver authors provide, inside their driver directory:

  dt.py     tiny declaration module: COMPATIBLE (which DT nodes this
            driver claims), TEMPLATE (Jinja2 file), OUTPUT (generated
            file name).  Execution of arbitrary code is not allowed:
            only these names are read, as data.
  *.dt.j2   the Jinja2 template that renders the configuration file.

Template context (what the template sees):

  nodes     list of matched DT nodes (status="okay" only), each with:
    name        node name ("uart@10000000")
    label       DT label, or None
    compatible  compatible string that matched
    unit        instance index among matched nodes (0,1,...)
    reg         list of {addr, size} from the reg property
    interrupts  list of interrupt numbers (parent cells resolved)
    props       dict of all other properties, values already typed:
                int, str, or list of ints
  prefix     value from the declaration (variable-name prefix)

Additionally, each template may contain a `declarations` block:

  {% for n in nodes %}extern ...;{% endfor %}

rendered separately and collected into dt/include/dt_devices.h so
boards can include every generated instance through one header.

Required properties can be declared in the template with a comment
line before any output, e.g.:

  {# required: reg, interrupts, clock-frequency #}

The engine validates these before rendering so errors surface at
build time with the node name.

Public declarations (extern lines collected into dt_devices.h) are
declared with a similar header line containing a template expression
evaluated once per matched node, e.g.:

  {# declares: const struct uart_16550_hw {{ prefix }}_{{ n.unit }} #}
"""

import importlib.util
import os
import struct
import sys

# Driver dt.py files are imported from the source tree; keep their
# bytecode caches out of it (no __pycache__ under drivers/).
sys.dont_write_bytecode = True

try:
    from jinja2.sandbox import SandboxedEnvironment
except ImportError:
    sys.exit("gen_dt.py: jinja2 is required (pip install jinja2)")

# DTB parsing ---------------------------------------------------------------

FDT_BEGIN_NODE = 1
FDT_END_NODE = 2
FDT_PROP = 3
FDT_NOP = 4
FDT_END = 9

DTB_MAGIC = 0xD00DFEED


class Prop:
    """A typed DT property value: int, str, or list of ints."""

    def __init__(self, raw, is_string):
        if is_string:
            self.str = raw.split(b"\0")[0].decode("ascii")
            self.list = None
        else:
            self.str = None
            ncells = len(raw) // 4
            self.list = [
                struct.unpack(">I", raw[i * 4 : i * 4 + 4])[0]
                for i in range(ncells)
            ]

    @property
    def value(self):
        """Single int if the list has one cell, else the list."""
        if self.str is not None:
            return self.str
        if len(self.list) == 1:
            return self.list[0]
        return self.list


class Node:
    def __init__(self, name, depth):
        self.name = name
        self.depth = depth
        self.props = {}      # name -> Prop
        self.children = []


def parse_dtb(path):
    """Parse a flat device tree blob into a Node tree."""
    with open(path, "rb") as f:
        blob = f.read()

    if len(blob) < 40 or struct.unpack(">I", blob[0:4])[0] != DTB_MAGIC:
        sys.exit(f"gen_dt.py: {path} is not a valid DTB")

    off = struct.unpack(">I", blob[8:12])[0]  # off_dt_struct
    strings = struct.unpack(">I", blob[12:16])[0]

    root = None
    stack = []
    pos = off
    while True:
        (token,) = struct.unpack(">I", blob[pos : pos + 4])
        pos += 4
        if token == FDT_BEGIN_NODE:
            end = blob.index(b"\0", pos)
            name = blob[pos:end].decode("ascii")
            pos = (end + 1 + 3) & ~3
            node = Node(name, len(stack))
            if stack:
                stack[-1].children.append(node)
            stack.append(node)
        elif token == FDT_END_NODE:
            node = stack.pop()
            if not stack:
                root = node  # closing the root
        elif token == FDT_PROP:
            (plen,) = struct.unpack(">I", blob[pos : pos + 4])
            (nameoff,) = struct.unpack(">I", blob[pos + 4 : pos + 8])
            pos += 8
            raw = blob[pos : pos + plen]
            pos = (pos + plen + 3) & ~3
            nend = strings + nameoff
            nend_idx = blob.index(b"\0", nend)
            pname = blob[nend:nend_idx].decode("ascii")
            is_string = (
                plen > 0
                and b"\0" in raw
                and all(32 <= b < 127 for b in raw[:-1])
                and raw[-1] == 0
            )
            stack[-1].props[pname] = Prop(raw, is_string)
        elif token == FDT_NOP:
            pass
        elif token == FDT_END:
            break
        else:
            sys.exit(f"gen_dt.py: unexpected DTB token {token}")
    if root is None:
        sys.exit("gen_dt.py: DTB has no root node")
    return root


def walk(node):
    yield node
    for child in node.children:
        yield from walk(child)


# Address / interrupt cell resolution ---------------------------------------

def resolve_reg(node, parent):
    """reg -> [{addr, size}] honoring #address-cells/#size-cells."""
    if "reg" not in node.props:
        return []
    ac = parent.props.get("#address-cells")
    sc = parent.props.get("#size-cells")
    ac = ac.list[0] if ac else 2
    sc = sc.list[0] if sc else 1
    cells = node.props["reg"].list
    out = []
    i = 0
    while i + ac + sc <= len(cells):
        addr = 0
        for c in cells[i : i + ac]:
            addr = (addr << 32) | c
        i += ac
        size = 0
        for c in cells[i : i + sc]:
            size = (size << 32) | c
        i += sc
        out.append({"addr": addr, "size": size})
    return out


def interrupt_parent_chain(node, root):
    """Collect nodes from the interrupt-parent of node up to the root."""
    cur = node
    seen = set()
    while True:
        ip = cur.props.get("interrupt-parent")
        if ip is None:
            for anc in ancestors(node, root):
                if "interrupt-controller" in anc.props:
                    return anc
            return None
        # interrupt-parent is a phandle; find its target by label match
        target = find_by_phandle(root, ip.list[0])
        if target is None or id(target) in seen:
            return None
        seen.add(id(target))
        cur = target


def ancestors(node, root):
    """Yield ancestors of node from root downward."""
    path = []

    def rec(cur, want, trail):
        if cur is want:
            path.extend(trail)
            return True
        for child in cur.children:
            if rec(child, want, trail + [cur]):
                return True
        return False

    rec(root, node, [])
    return path


def build_phandle_map(root):
    m = {}

    def rec(n):
        p = n.props.get("phandle")
        if p is not None and p.list:
            m[p.list[0]] = n
        for c in n.children:
            rec(c)

    rec(root)
    return m


def find_by_phandle(root, phandle):
    return _phandle_map.get(phandle)


_phandle_map = {}


def resolve_interrupts(node, root):
    """interrupts -> flat list of IRQ numbers (PLIC-style specifiers)."""
    if "interrupts" not in node.props:
        return []
    cells = node.props["interrupts"].list
    ic = interrupt_parent_chain(node, root)
    if ic is None:
        return cells  # raw, unresolved
    cc = ic.props.get("#interrupt-cells")
    cc = cc.list[0] if cc else 1
    # PLIC: <source-id flags> pairs -- take the first cell of each group.
    return [cells[i] for i in range(0, len(cells), cc)] if cc >= 2 else list(cells)


# Driver declaration loading -------------------------------------------------

DECL_KEYS = {"COMPATIBLE", "TEMPLATE", "OUTPUT", "PREFIX"}


def load_declaration(dirpath):
    """Read dt.py from a driver directory, returning it as data.

    The module is imported in a scratch namespace but only the four
    declaration names are extracted; anything else is discarded.
    """
    path = os.path.join(dirpath, "dt.py")
    if not os.path.exists(path):
        return None
    spec = importlib.util.spec_from_file_location("dt_decl", path)
    mod = importlib.util.module_from_spec(spec)
    try:
        spec.loader.exec_module(mod)
    except Exception as e:  # noqa: BLE001
        sys.exit(f"gen_dt.py: {path}: {e}")
    decl = {k: getattr(mod, k, None) for k in DECL_KEYS}
    for k in ("COMPATIBLE", "TEMPLATE", "OUTPUT"):
        if not decl[k]:
            sys.exit(f"gen_dt.py: {path} must define {k}")
    return decl


def find_declarations(drivers_root):
    """Scan driver directories for dt.py declarations."""
    decls = []
    for dirpath, dirnames, filenames in os.walk(drivers_root):
        dirnames[:] = [d for d in dirnames if not d.startswith(".")]
        if "dt.py" in filenames:
            decls.append((dirpath, load_declaration(dirpath)))
    return decls


# Required-property extraction -----------------------------------------------

def _template_header_lines(source):
    """Yield the '{# ... #}' comment lines at the top of a template."""
    in_block = False
    for line in source.splitlines():
        stripped = line.strip()
        if not in_block:
            if stripped.startswith("{#"):
                in_block = "#}" not in stripped
                yield stripped
            elif stripped:
                break  # first non-comment content ends the header
        else:
            yield stripped
            if "#}" in stripped:
                in_block = False


def _parse_header_directive(source, keyword):
    """Extract '<keyword>:' payload from template header comments."""
    for line in _template_header_lines(source):
        payload = line.lstrip("{#} ").lstrip("#").strip()
        if f"{keyword}:" in payload:
            return payload.split(f"{keyword}:", 1)[1].strip()
    return None


def template_required_props(source):
    """Extract the 'required:' list from the template's header comment."""
    payload = _parse_header_directive(source, "required")
    if payload is None:
        return []
    return [p.strip() for p in payload.split(",") if p.strip()]


def template_declares_expr(source):
    """Extract the 'declares:' expression from the template header.

    The expression is a snippet of template syntax rendered once per
    matched node (bound to `n` and `prefix`) to produce one extern
    line for dt_devices.h.
    """
    return _parse_header_directive(source, "declares")


def find_prop(node, name):
    """Look up a property on a context node.

    Accepts either a bare property name ("clock-frequency", looked up
    in props and as a context field) or a dotted path
    ("props.clock-frequency", "reg").
    """
    if "." not in name:
        if name in node.get("props", {}):
            return node["props"][name]
        return node.get(name)
    cur = node
    for part in name.split("."):
        if isinstance(cur, dict):
            if part not in cur:
                return None
            cur = cur[part]
        else:
            cur = getattr(cur, part, None)
        if cur is None:
            return None
    return cur


# Main ------------------------------------------------------------------------

def main():
    if len(sys.argv) != 7:
        sys.exit(
            "usage: gen_dt.py <drivers-root> <dtb> <out-dir> "
            "<out-include-dir> <dts> <files-cmake>"
        )
    (drivers_root, dtb_path, out_dir, out_inc, dts_path,
     files_cmake) = sys.argv[1:7]

    global _phandle_map
    root = parse_dtb(dtb_path)
    _phandle_map = build_phandle_map(root)

    # Index nodes by compatible string; keep status="okay" only.
    compat_map = {}  # compatible -> [node, ...]
    for node in walk(root):
        status = node.props.get("status")
        if status is not None and status.str != "okay":
            continue
        cp = node.props.get("compatible")
        if cp is None:
            continue
        for compat in cp.str.split(",") and [cp.str] or [cp.str]:
            if node not in compat_map.setdefault(compat, []):
                compat_map[compat].append(node)

    env = SandboxedEnvironment(
        trim_blocks=True, lstrip_blocks=True, keep_trailing_newline=True
    )
    env.filters["hex"] = lambda v: hex(v)

    externs = []
    file_decls = []  # (output file name, declaring driver directory)

    decls = find_declarations(drivers_root)
    headers = []
    for dirpath, decl in decls:
        compat = decl["COMPATIBLE"]
        nodes = compat_map.get(compat, [])
        tmpl_path = os.path.join(dirpath, decl["TEMPLATE"])
        with open(tmpl_path) as f:
            tmpl_src = f.read()

        # Build the render context: plain dicts/lists for the template.
        ctx_nodes = []
        parent_of = {id(c): p for p in walk(root) for c in p.children}
        for unit, node in enumerate(nodes):
            ctx_nodes.append(
                {
                    "name": node.name,
                    "label": node.props["label"].str
                    if "label" in node.props
                    else None,
                    "compatible": compat,
                    "unit": unit,
                    "reg": resolve_reg(node, parent_of.get(id(node), root)),
                    "interrupts": resolve_interrupts(node, root),
                    "props": {k: p.value for k, p in node.props.items()},
                }
            )

        required = template_required_props(tmpl_src)
        for node, ctx in zip(nodes, ctx_nodes):
            for prop in required:
                if find_prop(ctx, prop) is None:
                    sys.exit(
                        f"gen_dt.py: node '{node.name}' lacks required "
                        f"property '{prop}' (template {tmpl_path})"
                    )
            if not ctx["reg"] and "reg" in required:
                sys.exit(
                    f"gen_dt.py: node '{node.name}' lacks required "
                    f"property 'reg'"
                )

        out_name = decl["OUTPUT"]
        tmpl = env.from_string(tmpl_src)
        rendered = tmpl.render(nodes=ctx_nodes, prefix=decl["PREFIX"] or "")
        os.makedirs(out_dir, exist_ok=True)
        out_path = os.path.join(out_dir, out_name)
        with open(out_path, "w") as f:
            f.write(rendered)
        headers.append(out_name)
        file_decls.append((out_name, dirpath))

        # Collect extern declarations for dt_devices.h.
        decls_expr = template_declares_expr(tmpl_src)
        if decls_expr:
            dt = env.from_string(decls_expr)
            for ctx in ctx_nodes:
                externs.append(dt.render(n=ctx, prefix=decl["PREFIX"] or ""))
        print(f"gen_dt.py: {out_path} ({len(nodes)} instance(s))")

    # Aggregate extern-declaration header.
    os.makedirs(out_inc, exist_ok=True)
    with open(os.path.join(out_inc, "dt_devices.h"), "w") as f:
        f.write("/* Generated by gen_dt.py -- do not edit. */\n")
        f.write("#ifndef DT_DEVICES_H\n#define DT_DEVICES_H\n\n")
        for out_name in headers:
            f.write(f"/* from {out_name} */\n")
        f.write("\n")
        for line in externs:
            f.write(f"{line};\n")
        f.write("\n#endif /* DT_DEVICES_H */\n")
    print(f"gen_dt.py: {os.path.join(out_inc, 'dt_devices.h')}")

    # Output list for CMake (eas_dt library sources), with each
    # file's declaring driver directory so CMake can scope the
    # private-header include path to exactly that file.
    with open(files_cmake, "w") as f:
        f.write("# Generated by gen_dt.py -- do not edit.\n")
        f.write("set(EAS_DT_GENERATED_SOURCES\n")
        for out_name, decl_dir in file_decls:
            f.write(f"    {os.path.join(out_dir, out_name)}\n")
        f.write(")\n")
        f.write("set(EAS_DT_FILE_DECL_DIRS\n")
        for out_name, decl_dir in file_decls:
            f.write(f"    {os.path.join(out_dir, out_name)}|{decl_dir}\n")
        f.write(")\n")


if __name__ == "__main__":
    main()
