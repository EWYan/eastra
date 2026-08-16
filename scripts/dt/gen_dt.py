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
  build/<board>/dt/dt_init.c    aggregate auto-init (eas_dt_init)
  build/<board>/include/dt_devices.h   externs + instance aliases

Driver authors provide, inside their driver directory:

  *.dt.jinja2   the Jinja2 template that renders the configuration
                file.  It is self-declaring: top-level Jinja2
                assignments ({% set %}) and a {% macro %} carry the
                declaration, evaluated once with an empty node list:

                  {% set compatible = ["ns16550a"] %}
                  {% set required = ["reg", "interrupts",
                                     "clock-frequency"] %}
                  {% set output = "uart_16550_dt.c" %}      {# optional #}
                  {% set prefix = "dt_uart_16550" %}        {# optional #}
                  {% set init = true %}                    {# optional #}

                compatible is mandatory; output and prefix default to
                <stem>_dt.c and dt_<stem> from the template file name
                (a template-set prefix also applies to the rendering).

Auto-init: a template that sets {% set init = true %} also defines
a <prefix>_init(void) function (the template renders it itself,
typically a straight-line init call on every instance).

Init ordering: boards/<board>/init.yaml optionally sequences the
bring-up.  Each entry is a mapping with one key:

  - dt: uart_16550     run that template's <prefix>_init()
  - fn: plic_init      call an arbitrary no-arg function (declared
                       in the yaml's "decls" list of headers, or in
                       dt_devices.h's dt externs)

When the file exists, dt_init.c instead renders board_init_sequence()
following the yaml; every dt-registered init must appear there (any
template not listed is an error, so instances never come up in a
stale order).  Without init.yaml, eas_dt_init() calls each init-
bearing template's function in template order -- boards call one of
the two from eas_board_init().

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
  prefix     variable-name prefix (from the template or the default)

The required list is validated before rendering so missing node
properties surface at build time with the node name.

Every instance defined by a template is expected to be a struct
device named <prefix>_<unit>; dt_devices.h declares them all.

Instance numbering follows DT node order, which makes the numbered
symbols unstable under board.dts edits.  dt_devices.h therefore also
maps the stable board-side identifiers to the numbered symbols:

  DT_INST_BY_LABEL_uart0    node label (DT_LABEL -> symbol)
  DT_INST_BY_ALIAS_serial0  /aliases property
  DT_CONSOLE                /chosen stdout-path instance

Only nodes claimed by some template appear there; an alias pointing
at an unclaimed node (no driver template matched it) is skipped, as
is a stdout-path whose alias target cannot be resolved.
"""

import os
import struct
import sys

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


def find_by_path(root, path):
    """Resolve an absolute DT path ("/soc/uart@10000000") to a node."""
    cur = root
    for part in path.strip("/").split("/"):
        if not part:
            continue
        cur = next((c for c in cur.children if c.name == part), None)
        if cur is None:
            return None
    return cur


def find_child(root, name):
    """Return the direct child of root with the given name, or None."""
    return next((c for c in root.children if c.name == name), None)


def build_alias_map(root):
    """Map alias name -> node from the /aliases node.

    Alias values are paths ("/soc/uart@10000000"); phandles are also
    accepted for robustness.
    """
    node = find_child(root, "aliases")
    if node is None:
        return {}
    out = {}
    for name, prop in node.props.items():
        target = None
        if prop.str:
            target = find_by_path(root, prop.str)
        elif prop.list:
            target = find_by_phandle(root, prop.list[0])
        if target is not None:
            out[name] = target
    return out


def chosen_stdout_alias(root):
    """Return the alias named by /chosen stdout-path ("serial0:38400n8"
    -> "serial0"), or None."""
    node = find_child(root, "chosen")
    if node is None:
        return None
    prop = node.props.get("stdout-path")
    if prop is None or not prop.str:
        return None
    return prop.str.split(":", 1)[0].strip() or None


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

# Template declarations --------------------------------------------------------

def find_templates(drivers_root):
    """Scan driver directories for *.dt.jinja2 templates.

    A template is self-declaring: top-level {% set %} assignments and
    a {% macro %} carry everything gen_dt.py needs (compatible /
    required / output / prefix / declares), so no separate
    declaration file is required.
    """
    tmpl_paths = []
    for dirpath, dirnames, filenames in os.walk(drivers_root):
        dirnames[:] = [d for d in dirnames if not d.startswith(".")]
        for fn in filenames:
            if fn.endswith(".dt.jinja2"):
                tmpl_paths.append(os.path.join(dirpath, fn))
    return sorted(tmpl_paths)


def default_output_name(tmpl_path):
    """Derive the generated file name: foo.dt.jinja2 -> foo_dt.c."""
    stem = os.path.basename(tmpl_path)[: -len(".dt.jinja2")]
    return f"{stem}_dt.c"


def default_prefix(tmpl_path):
    """Derive the variable prefix: foo.dt.jinja2 -> dt_foo."""
    stem = os.path.basename(tmpl_path)[: -len(".dt.jinja2")]
    return f"dt_{stem}"


def load_template_declarations(env, source, tmpl_path, default_prefix):
    """Evaluate a template's top-level declarations.

    The template is compiled once and run as a module with an empty
    node list and the file-name-derived default prefix (producing no
    output); its {% set %} assignments are then read back from the
    module namespace.  A template-set prefix/output overrides the
    default and is what the later render sees.

    Returns (compatible list, required list, prefix, output, init).
    """
    try:
        tmpl = env.from_string(source)
        module = tmpl.make_module({"nodes": [], "prefix": default_prefix})
    except Exception as e:  # noqa: BLE001
        sys.exit(f"gen_dt.py: template {tmpl_path}: {e}")

    compatible = getattr(module, "compatible", None)
    if isinstance(compatible, str):
        compatible = [compatible]
    if not compatible:
        sys.exit(
            f"gen_dt.py: template {tmpl_path} must set a non-empty "
            f"'compatible' (list of strings)"
        )
    required = getattr(module, "required", None) or []
    if isinstance(required, str):
        required = [required]
    prefix = getattr(module, "prefix", None) or default_prefix
    output = getattr(module, "output", None) or default_output_name(tmpl_path)
    init = bool(getattr(module, "init", False))
    return compatible, required, prefix, output, init


# Required-property lookup -----------------------------------------------------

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


# Init sequence (boards/<board>/init.yaml) ----------------------------------

def load_init_yaml(path):
    """Parse init.yaml: {"decls": [headers], "steps": [{"dt"|"fn": name}]}."""
    try:
        import yaml
    except ImportError:
        sys.exit("gen_dt.py: PyYAML is required for init.yaml (pip install pyyaml)")

    try:
        with open(path) as f:
            doc = yaml.safe_load(f) or {}
    except OSError as e:
        sys.exit(f"gen_dt.py: {path}: {e}")
    except yaml.YAMLError as e:
        sys.exit(f"gen_dt.py: {path}: {e}")

    if not isinstance(doc, dict):
        sys.exit(f"gen_dt.py: {path}: expected a mapping at top level")

    decls = doc.get("decls", []) or []
    steps = doc.get("steps")
    if not isinstance(decls, list):
        sys.exit(f"gen_dt.py: {path}: 'decls' must be a list of headers")
    if not isinstance(steps, list) or not steps:
        sys.exit(f"gen_dt.py: {path}: 'steps' must be a non-empty list")

    parsed = []
    for i, entry in enumerate(steps):
        if not isinstance(entry, dict) or len(entry) != 1:
            sys.exit(
                f"gen_dt.py: {path}: step {i + 1} must be a mapping with "
                f"exactly one 'dt:' or 'fn:' key"
            )
        kind, name = next(iter(entry.items()))
        if kind not in ("dt", "fn") or not isinstance(name, str) or not name:
            sys.exit(
                f"gen_dt.py: {path}: step {i + 1} must be 'dt: <template>' "
                f"or 'fn: <function>'"
            )
        parsed.append((kind, name))
    return decls, parsed


def render_init_sequence(init_yaml, inits, board_dir=""):
    """Render dt_init.c.

    inits is [(stem, prefix, out_name)] of init-bearing templates.
    With init.yaml the function is board_init_sequence() following
    the yaml order; without it, eas_dt_init() in template order.
    Returns (function name, display name, C body, include list).
    board_dir is used to resolve quoted "decls" headers relatively.
    """
    includes = ["<generated/dt_devices.h>"]
    lines = []

    if init_yaml and init_yaml != "-":
        decls, steps = load_init_yaml(init_yaml)
        by_stem = {stem: (prefix, out) for stem, prefix, out in inits}

        sequenced = [n for k, n in steps if k == "dt"]
        missing = [s for s in by_stem if s not in sequenced]
        if missing:
            sys.exit(
                f"gen_dt.py: {init_yaml}: init-bearing template(s) "
                f"{', '.join(sorted(missing))} not sequenced"
            )
        unknown = [s for s in sequenced if s not in by_stem]
        if unknown:
            sys.exit(
                f"gen_dt.py: {init_yaml}: 'dt:' step(s) {', '.join(unknown)} "
                f"match no init-bearing template"
            )

        for header in decls:
            tok = header if header.startswith(("<", '"')) else f'"{header}"'
            if tok not in includes:
                includes.append(tok)

        fn = "board_init_sequence"
        lines.append("/* Order from boards' init.yaml -- do not edit. */")
        for kind, name in steps:
            if kind == "dt":
                prefix, out = by_stem[name]
                lines.append(f"    {prefix}_init(); /* {out} */")
            else:
                lines.append(f"    {name}();")
    else:
        fn = "eas_dt_init"
        for stem, prefix, out_name in inits:
            lines.append(f"    {prefix}_init(); /* {out_name} */")

    body = f"void {fn}(void)\n{{\n" + "\n".join(lines) + "\n}\n"
    return fn, fn, body, includes


# Main ------------------------------------------------------------------------

def main():
    if len(sys.argv) != 8:
        sys.exit(
            "usage: gen_dt.py <drivers-root> <dtb> <out-dir> "
            "<out-include-dir> <dts> <files-cmake> <init-yaml|->"
        )
    (drivers_root, dtb_path, out_dir, out_inc, dts_path,
     files_cmake, init_yaml) = sys.argv[1:8]

    global _phandle_map
    root = parse_dtb(dtb_path)
    _phandle_map = build_phandle_map(root)
    alias_map = build_alias_map(root)
    alias_of = {id(n): a for a, n in alias_map.items()}

    # Index nodes by compatible string; keep status="okay" only.
    compat_map = {}  # compatible -> [node, ...]
    for node in walk(root):
        status = node.props.get("status")
        if status is not None and status.str != "okay":
            continue
        cp = node.props.get("compatible")
        if cp is None:
            continue
        if node not in compat_map.setdefault(cp.str, []):
            compat_map[cp.str].append(node)

    env = SandboxedEnvironment(
        trim_blocks=True, lstrip_blocks=True, keep_trailing_newline=True
    )
    env.filters["hex"] = lambda v: hex(v)

    externs = []
    file_decls = []  # (output file name, declaring driver directory)
    instances = []   # (tmpl_path, prefix, out_name, ctx_nodes)
    inits = []       # (prefix, out_name) of templates with init = true

    headers = []
    for tmpl_path in find_templates(drivers_root):
        with open(tmpl_path) as f:
            tmpl_src = f.read()

        compatibles, required, prefix, out_name, init = load_template_declarations(
            env, tmpl_src, tmpl_path, default_prefix(tmpl_path)
        )

        # First matching compatible claims the nodes; a node is never
        # handed to two templates.
        nodes = []
        for compat in compatibles:
            nodes.extend(compat_map.pop(compat, []))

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
                    "alias": alias_of.get(id(node)),
                    "compatible": node.props["compatible"].str,
                    "unit": unit,
                    "reg": resolve_reg(node, parent_of.get(id(node), root)),
                    "interrupts": resolve_interrupts(node, root),
                    "props": {k: p.value for k, p in node.props.items()},
                }
            )

        required = [str(r) for r in required]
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

        tmpl = env.from_string(tmpl_src)
        rendered = tmpl.render(nodes=ctx_nodes, prefix=prefix)
        os.makedirs(out_dir, exist_ok=True)
        out_path = os.path.join(out_dir, out_name)
        with open(out_path, "w") as f:
            f.write(rendered)
        headers.append(out_name)
        file_decls.append((out_name, os.path.dirname(tmpl_path)))

        # One extern per instance in dt_devices.h: instances are
        # named <prefix>_<unit> by convention.  Init-bearing
        # templates also expose <prefix>_init() for dt_init.c.
        for ctx in ctx_nodes:
            externs.append(f"extern struct device {prefix}_{ctx['unit']}")
        if init:
            externs.append(f"void {prefix}_init(void)")
        instances.append((tmpl_path, prefix, out_name, ctx_nodes))
        if init:
            stem = os.path.basename(tmpl_path)[: -len(".dt.jinja2")]
            inits.append((stem, prefix, out_name))
        print(f"gen_dt.py: {out_path} ({len(nodes)} instance(s))")

    # Aggregate auto-init into dt/dt_init.c.  Two shapes:
    #   - init.yaml present: board_init_sequence() follows the yaml
    #     (dt: steps run a template's <prefix>_init(), fn: steps call
    #     an arbitrary function).  Every dt init must be sequenced;
    #     a missing or unknown dt entry is an error so instance
    #     bring-up order can never go stale.
    #   - no init.yaml: eas_dt_init() runs each init-bearing
    #     template's function in template order.
    if inits:
        seq_fn, seq_name, body, includes = render_init_sequence(
            init_yaml, inits, os.path.dirname(os.path.abspath(dts_path))
        )
        with open(os.path.join(out_dir, "dt_init.c"), "w") as f:
            f.write("/* Generated by gen_dt.py -- do not edit. */\n")
            for inc in includes:
                f.write(f"#include {inc}\n")
            f.write("\n")
            f.write(body)
        # Board dir so yaml "decls" headers (e.g. plic.h) resolve.
        file_decls.append(("dt_init.c", os.path.dirname(os.path.abspath(dts_path))))
        externs.append(f"void {seq_fn}(void)")
        print(f"gen_dt.py: {os.path.join(out_dir, 'dt_init.c')}")

    # Aggregate header: extern declarations plus the stable
    # label/alias/chosen macros.  <prefix>_<unit> numbering follows
    # node order and shifts under board.dts edits; the macros let
    # board code reference the same instance through identifiers
    # that only change on purpose.
    macros = []  # (macro, value, comment)

    def emit(mac, value, comment):
        macros.append((mac, value, comment))

    for tmpl_path, prefix, out_name, ctx_nodes in instances:
        for ctx in ctx_nodes:
            sym = f"{prefix}_{ctx['unit']}"
            what = f"{out_name}: {ctx['name']}"
            if ctx["label"]:
                emit(f"DT_INST_BY_LABEL_{ctx['label']}", sym, what)
            if ctx["alias"]:
                emit(f"DT_INST_BY_ALIAS_{ctx['alias']}", sym, what)

    stdout_alias = chosen_stdout_alias(root)
    if stdout_alias is not None:
        for tmpl_path, prefix, out_name, ctx_nodes in instances:
            for ctx in ctx_nodes:
                if ctx["alias"] == stdout_alias:
                    emit(
                        "DT_CONSOLE", f"{prefix}_{ctx['unit']}",
                        f"chosen stdout-path: {out_name}: {ctx['name']}",
                    )

    os.makedirs(out_inc, exist_ok=True)
    with open(os.path.join(out_inc, "dt_devices.h"), "w") as f:
        f.write("/* Generated by gen_dt.py -- do not edit. */\n")
        f.write("#ifndef DT_DEVICES_H\n#define DT_DEVICES_H\n\n")
        for out_name in headers:
            f.write(f"/* from {out_name} */\n")
        f.write("\n")
        for line in externs:
            f.write(f"{line};\n")
        for mac, value, comment in macros:
            f.write(f"\n/* {comment} */\n")
            f.write(f"#define {mac} {value}\n")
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
