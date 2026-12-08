#!/usr/bin/env python3
"""jscope_symbols.py - list the global variables J-Scope can sample, from the ELF built by GCC.

J-Scope (HSS mode) takes the address and the type of a variable from the ELF file: the symbol table
gives name and address, the DWARF debug info gives the C type and the layout of structs / unions.
This script reads both with arm-none-eabi-readelf and writes a table that is also usable in tools
without symbol support (J-Link Commander, J-Mem): address, size, C type, source file, and every
struct / union member expanded down to the scalars, with its offset inside the top-level object.

Console output is ASCII (works in any code page); the output file is UTF-8 (Chinese).

usage: jscope_symbols.py --readelf <arm-none-eabi-readelf> --elf <Project.elf>
                         --out <Project.jscope.txt> [--no-members]

With link-time optimisation (-flto) GCC splits a global variable into several DIEs in different
compilation units: the DIE with the memory location refers through DW_AT_abstract_origin /
DW_AT_specification to the DIEs that carry the name, type and source file. Attributes are therefore
resolved along that chain. If the debug info cannot be read at all, the table is still written,
with "?" as the type.
"""
import argparse
import re
import subprocess
import sys

# libc internals that are of no interest in a waveform viewer
SKIP_NAMES = ("_impure_ptr", "_global_impure_ptr", "_impure_data")

QUALIFIERS = ("DW_TAG_typedef", "DW_TAG_const_type", "DW_TAG_volatile_type", "DW_TAG_restrict_type")
COMPOSITES = ("DW_TAG_structure_type", "DW_TAG_union_type")
# attributes through which a DIE points at the DIE that holds its name / type / declaration
LINKS = ("DW_AT_specification", "DW_AT_abstract_origin")

DIE_RE = re.compile(r"^\s*<(\d+)><([0-9a-f]+)>: Abbrev Number: (\d+)(?: \((DW_TAG_\w+)\))?")
ATTR_RE = re.compile(r"^\s*<[0-9a-f]+>\s+(DW_AT_\w+)\s*:\s*(.*)$")
CU_RE = re.compile(r"^\s*Compilation Unit @ offset (0x[0-9a-f]+|\d+):")
SECTION_RE = re.compile(
    r"^\s*\[\s*(\d+)\]\s+(\S*)\s*(\S+)\s+[0-9a-f]+\s+[0-9a-f]+\s+[0-9a-f]+\s+[0-9a-f]+\s+(.*?)\s+\d+\s+\d+\s+\d+\s*$")
SYMBOL_RE = re.compile(r"^\s*\d+:\s+([0-9a-f]+)\s+(0x[0-9a-f]+|\d+)\s+(\S+)\s+(\S+)\s+(\S+)\s+(\S+)\s*(.*)$")
SEGMENT_RE = re.compile(
    r"^\s*LOAD\s+0x[0-9a-f]+\s+(0x[0-9a-f]+)\s+0x[0-9a-f]+\s+0x[0-9a-f]+\s+(0x[0-9a-f]+)\s+([RWE ]+?)\s+0x")
# a static location is exactly "(DW_OP_addr: 2000010c)"; "(DW_OP_addr: ...; DW_OP_stack_value)"
# is the value of some pointer variable that the optimiser folded away
ADDR_IN_LOCATION_RE = re.compile(r"\(DW_OP_addr:\s*([0-9a-fA-F]+)\)")
BYTE_BLOCK_RE = re.compile(r"byte block:\s*([0-9a-f ]+)")
LINE_TABLE_OFFSET_RE = re.compile(r"^\s*Offset:\s+(0x[0-9a-f]+|\d+)\s*$")
FILE_ENTRY_RE = re.compile(r"^\s*(\d+)\s+(\d+)\s+(\d+)\s+(\d+)\s+(.*\S)\s*$")
DIR_ENTRY_RE = re.compile(r"^\s*(\d+)\s+(.*\S)\s*$")


def run_tool(tool, args):
    """Run a command-line tool and return its stdout; None (plus a message on stderr) if it fails."""
    try:
        done = subprocess.run([tool] + args, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    except OSError as exc:
        sys.stderr.write("jscope_symbols: cannot run %s: %s\n" % (tool, exc))
        return None
    if done.returncode != 0:
        sys.stderr.write("jscope_symbols: %s failed (%d): %s\n"
                         % (tool, done.returncode, done.stderr.decode("utf-8", "replace").strip()))
        return None
    return done.stdout.decode("utf-8", "replace")


def to_int(text):
    """'292' -> 292, '0x124' -> 292 (readelf prints small numbers in decimal, large ones in hex)."""
    text = text.strip()
    if not text:
        return None
    try:
        return int(text, 0)
    except ValueError:
        return None


def plain_name(text):
    """A DW_AT_name as readelf prints it, with the '(indirect string, offset: 0x..): ' decoration removed."""
    if text.startswith("(") and "): " in text:
        text = text.split("): ", 1)[1]
    return text.strip() or None


class Cu:
    """One compilation unit. `offset` is its start in .debug_info, as readelf prints it."""

    def __init__(self, offset):
        self.offset = offset
        self.root = None
        self.files = {}       # line table index (DW_AT_decl_file) -> source path

    def file_name(self, index):
        """Path of source file number `index` in this unit, e.g. '../app/app.c' -> 'app/app.c'."""
        path = self.files.get(index) if index is not None else None
        if path is None:
            return None
        while path.startswith("../"):          # relative to GCC_project/: drop the way up
            path = path[3:]
        if path.startswith("Firmware/"):        # vendor library: the file name alone is enough
            path = path.rsplit("/", 1)[-1]
        return path


class Die:
    """One DWARF DIE (type, variable, member ...). `offset` is its position in .debug_info."""

    def __init__(self, cu, offset, depth, tag):
        self.cu = cu
        self.offset = offset
        self.depth = depth
        self.tag = tag
        self.attrs = {}
        self.children = []

    def origin(self, dwarf, name):
        """The DIE that carries the attribute `name`: this DIE, or the one it points at through
        DW_AT_specification / DW_AT_abstract_origin (LTO splits a variable into such a chain)."""
        seen = set()
        die = self
        while die is not None and die.offset not in seen:
            if name in die.attrs:
                return die
            seen.add(die.offset)
            die = die.follow(dwarf)
        return None

    def follow(self, dwarf):
        for link in LINKS:
            text = self.attrs.get(link)
            if text is not None and text.strip().startswith("<"):
                die = dwarf.dies.get(int(text.strip()[1:-1], 16))
                if die is not None:
                    return die
        return None

    def attr(self, dwarf, name):
        die = self.origin(dwarf, name)
        return die.attrs[name] if die is not None else None

    def ref(self, dwarf, name):
        """A DW_AT_* that references another DIE, as an int offset into .debug_info."""
        text = self.attr(dwarf, name)
        if text is not None and text.strip().startswith("<"):
            return int(text.strip()[1:-1], 16)
        return None

    def int_attr(self, dwarf, name):
        return to_int(self.attr(dwarf, name) or "")

    def name(self, dwarf):
        return plain_name(self.attr(dwarf, "DW_AT_name") or "")


class Dwarf:
    """The debug info of an ELF: compilation units, all DIEs by offset, and file-scope variables."""

    def __init__(self):
        self.cus = []
        self.dies = {}        # offset -> Die
        self.by_addr = {}     # address (DW_OP_addr) -> variable Die with that location
        self.by_name = {}     # variable name -> variable Die
        self.lto = False      # built with -flto

    def index_variables(self):
        for die in self.dies.values():
            if die.tag != "DW_TAG_variable":
                continue
            match = ADDR_IN_LOCATION_RE.search(die.attrs.get("DW_AT_location") or "")
            if not match:                  # not a variable with a fixed memory address
                continue
            address = int(match.group(1), 16)
            self.by_addr.setdefault(address, die)
            name = die.name(self)
            if name:
                self.by_name.setdefault(name, die)

    def file_of(self, die):
        """Source file that declares `die`: DW_AT_decl_file of the DIE that carries it, looked up
        in the line table of that DIE's compilation unit."""
        origin = die.origin(self, "DW_AT_decl_file")
        if origin is None:
            return None
        return origin.cu.file_name(to_int(origin.attrs["DW_AT_decl_file"]))


def parse_dwarf(text):
    """readelf --debug-dump=info output -> Dwarf. readelf prints the nesting depth of every DIE
    in the first <N>, so the parent of a DIE is the previous DIE with depth N - 1."""
    dwarf = Dwarf()
    cu = None
    stack = []
    die = None
    for line in text.splitlines():
        match = CU_RE.match(line)
        if match:
            cu = Cu(int(match.group(1), 0))
            dwarf.cus.append(cu)
            stack = []
            die = None
            continue
        match = DIE_RE.match(line)
        if match:
            depth, offset, _, tag = match.groups()
            depth = int(depth)
            stack = stack[:depth]            # drop DIEs that are not ancestors of this one
            if tag is None:                  # "Abbrev Number: 0": end of a sibling list
                die = None
                continue
            die = Die(cu, int(offset, 16), depth, tag)
            dwarf.dies[die.offset] = die
            if stack:
                stack[-1].children.append(die)
            else:
                cu.root = die
            stack.append(die)
            continue
        match = ATTR_RE.match(line)
        if match and die is not None:
            die.attrs[match.group(1)] = match.group(2).strip()
    for cu in dwarf.cus:
        if cu.root is not None and "GIMPLE" in (cu.root.attr(dwarf, "DW_AT_producer") or ""):
            dwarf.lto = True
    dwarf.index_variables()
    return dwarf


def parse_line_tables(text):
    """readelf --debug-dump=rawline output -> {line table offset: {file index: path}}."""
    tables = {}
    offset = None
    directories = {}
    files = {}
    part = None
    for line in text.splitlines():
        match = LINE_TABLE_OFFSET_RE.match(line)
        if match:
            if offset is not None:
                tables[offset] = files
            offset = int(match.group(1), 0)
            directories, files, part = {}, {}, None
            continue
        if offset is None:
            continue
        stripped = line.strip()
        if stripped.startswith("The Directory Table"):
            part = "dir"
            continue
        if stripped.startswith("The File Name Table"):
            part = "file"
            continue
        if stripped.startswith("Line Number Statements") or stripped.startswith("No Line Number"):
            part = None
            continue
        if part == "dir":
            match = DIR_ENTRY_RE.match(line)
            if match:
                directories[int(match.group(1))] = match.group(2)
        elif part == "file":
            match = FILE_ENTRY_RE.match(line)
            if match:                        # Entry  Dir  Time  Size  Name
                index, dir_index, name = int(match.group(1)), int(match.group(2)), match.group(5)
                if dir_index == 0 or "/" in name or ":" in name:
                    files[index] = name
                else:
                    files[index] = directories.get(dir_index, ".") + "/" + name
    if offset is not None:
        tables[offset] = files
    return tables


def attach_files(dwarf, tables):
    """Give every Cu the file table that its root DIE's DW_AT_stmt_list points to."""
    for cu in dwarf.cus:
        stmt_list = cu.root.int_attr(dwarf, "DW_AT_stmt_list") if cu.root is not None else None
        if stmt_list is not None:
            cu.files = tables.get(stmt_list, {})


def strip_qualifiers(dwarf, ref):
    """Follow typedef / const / volatile references down to the type that has a size and members."""
    seen = set()
    while ref is not None and ref not in seen:
        die = dwarf.dies.get(ref)
        if die is None or die.tag not in QUALIFIERS:
            return die
        seen.add(ref)
        ref = die.ref(dwarf, "DW_AT_type")
    return None


def member_offset(die):
    """Byte offset of a struct / union member inside the struct: DW_AT_data_member_location."""
    text = die.attrs.get("DW_AT_data_member_location")
    if text is None:
        return 0
    value = to_int(text)
    if value is not None:
        return value
    # older compilers emit an expression instead of a plain number: "2 byte block: 23 0" = DW_OP_plus_uconst n
    match = BYTE_BLOCK_RE.search(text)
    if match:
        data = bytes(int(byte, 16) for byte in match.group(1).split())
        if data and data[0] == 0x23:
            value, shift = 0, 0
            for byte in data[1:]:
                value |= (byte & 0x7F) << shift
                shift += 7
                if not byte & 0x80:
                    break
            return value
    return 0


def array_dims(die):
    """Dimensions of an array type: [count or None, ...], one per DW_TAG_subrange_type child."""
    dims = []
    for child in die.children:
        if child.tag != "DW_TAG_subrange_type":
            continue
        count = to_int(child.attrs.get("DW_AT_count", ""))
        if count is None:
            upper = to_int(child.attrs.get("DW_AT_upper_bound", ""))
            count = upper + 1 if upper is not None else None
        dims.append(count)
    return dims


def type_text(dwarf, ref, depth=0):
    """C type as spelled in the source (typedef names are kept)."""
    if ref is None:
        return "void"
    if depth > 24:
        return "..."
    die = dwarf.dies.get(ref)
    if die is None:
        return "?"
    tag = die.tag
    if tag in ("DW_TAG_base_type", "DW_TAG_typedef", "DW_TAG_enumeration_type"):
        return die.name(dwarf) or "?"
    if tag in COMPOSITES:
        keyword = "struct" if tag == "DW_TAG_structure_type" else "union"
        return keyword + " " + (die.name(dwarf) or "<anonymous>")
    if tag == "DW_TAG_pointer_type":
        inner = die.ref(dwarf, "DW_AT_type")
        return type_text(dwarf, inner, depth + 1) + " *" if inner is not None else "void *"
    if tag == "DW_TAG_array_type":
        dims = "".join("[%s]" % ("" if count is None else count) for count in array_dims(die))
        return type_text(dwarf, die.ref(dwarf, "DW_AT_type"), depth + 1) + " " + dims
    if tag in ("DW_TAG_const_type", "DW_TAG_volatile_type"):
        keyword = "const" if tag == "DW_TAG_const_type" else "volatile"
        inner = die.ref(dwarf, "DW_AT_type")
        inner_text = type_text(dwarf, inner, depth + 1) if inner is not None else "void"
        # "volatile" on the variable and again on its type is one "volatile" in the source
        return inner_text if inner_text.startswith(keyword + " ") else keyword + " " + inner_text
    if tag == "DW_TAG_subroutine_type":
        return "function"
    return tag.replace("DW_TAG_", "")


def type_size(dwarf, ref):
    """sizeof() of a type in bytes; None when the debug info does not tell."""
    die = strip_qualifiers(dwarf, ref)
    if die is None:
        return None
    if die.tag == "DW_TAG_array_type":
        size = type_size(dwarf, die.ref(dwarf, "DW_AT_type"))
        for count in array_dims(die):
            size = size * count if size is not None and count is not None else None
        return size
    return to_int(die.attrs.get("DW_AT_byte_size", ""))


def is_composite(dwarf, ref):
    """True for struct / union types that have members (typedefs and qualifiers resolved)."""
    die = strip_qualifiers(dwarf, ref)
    return (die is not None and die.tag in COMPOSITES
            and any(child.tag == "DW_TAG_member" for child in die.children))


def expand_members(dwarf, ref, path, offset, lines, depth=0, bits=None):
    """Append one line (offset, size, type, path, bits) per scalar reached from `path`.

    struct / union: recurse into the members, adding their byte offsets to `offset`;
    everything else (scalars, pointers, arrays, bit fields) becomes one line.
    """
    if bits is None and depth < 24 and is_composite(dwarf, ref):
        for member in strip_qualifiers(dwarf, ref).children:
            if member.tag != "DW_TAG_member":
                continue
            name = member.name(dwarf)
            member_ref = member.ref(dwarf, "DW_AT_type")
            member_offset_bytes = offset + member_offset(member)
            if name is None and is_composite(dwarf, member_ref):
                # anonymous struct / union member: its members sit directly in the parent
                expand_members(dwarf, member_ref, path, member_offset_bytes, lines, depth + 1)
                continue
            expand_members(dwarf, member_ref, path + "." + name if name else path, member_offset_bytes,
                           lines, depth + 1, to_int(member.attrs.get("DW_AT_bit_size", "")))
        return
    lines.append((offset, type_size(dwarf, ref), type_text(dwarf, ref), path, bits))


def read_layout(readelf, elf):
    """(writable section indexes, RAM range or None). readelf -SW and -lW."""
    sections = run_tool(readelf, ["-SW", elf])
    writable = None
    if sections is not None:
        writable = set()
        for line in sections.splitlines():
            match = SECTION_RE.match(line)
            if match and "W" in match.group(4):
                writable.add(int(match.group(1)))
    segments = run_tool(readelf, ["-lW", elf])
    ram_range = None
    if segments:
        for line in segments.splitlines():
            match = SEGMENT_RE.match(line)
            if match and "W" in match.group(3):
                # several writable LOAD segments (data + bss, then the heap / stack reserve): span them all
                start = int(match.group(1), 16)
                end = start + int(match.group(2), 16)
                ram_range = (start, end) if ram_range is None else (min(ram_range[0], start), max(ram_range[1], end))
    return writable, ram_range


def read_symbols(readelf, elf, writable):
    """Data objects in writable (RAM) sections: [{address, size, bind, name}], sorted by address."""
    text = run_tool(readelf, ["-sW", elf])
    symbols = []
    if not text:
        return symbols
    for line in text.splitlines():
        match = SYMBOL_RE.match(line)
        if not match:
            continue
        address, size, kind, bind, _, index, name = match.groups()
        if kind != "OBJECT" or not index.isdigit() or int(index) not in writable:
            continue
        size = int(size, 0)
        name = name.split("@")[0].strip()
        if size == 0 or not name or name in SKIP_NAMES:
            continue
        symbols.append({"address": int(address, 16), "size": size, "bind": bind, "name": name})
    symbols.sort(key=lambda symbol: (symbol["address"], symbol["name"]))
    return symbols


def find_variable(dwarf, symbol):
    """The variable Die for a symbol: by address first, by name as fallback."""
    return dwarf.by_addr.get(symbol["address"]) or dwarf.by_name.get(symbol["name"].split(".")[0])


def format_size(size, bits):
    """Size column: bytes, or the width of a bit field."""
    if bits is not None:
        return "%d bit" % bits
    return "%d" % size if size is not None else "?"


def main():
    parser = argparse.ArgumentParser(description="list the RAM variables J-Scope can sample (from the ELF)")
    parser.add_argument("--readelf", required=True, help="arm-none-eabi-readelf executable")
    parser.add_argument("--elf", required=True, help="ELF built with -g")
    parser.add_argument("--out", required=True, help="output text file")
    parser.add_argument("--no-members", action="store_true", help="do not expand struct / union members")
    args = parser.parse_args()

    writable, ram_range = read_layout(args.readelf, args.elf)
    if not writable:
        return 1, "no writable sections found in %s" % args.elf
    symbols = read_symbols(args.readelf, args.elf, writable)

    dwarf = Dwarf()
    text = run_tool(args.readelf, ["--debug-dump=info", args.elf])
    if text:
        dwarf = parse_dwarf(text)
    if not dwarf.cus:
        sys.stderr.write("jscope_symbols: %s has no DWARF debug info - types unknown; build with -g for J-Scope\n"
                         % args.elf)
    else:
        text = run_tool(args.readelf, ["--debug-dump=rawline", args.elf])
        attach_files(dwarf, parse_line_tables(text) if text else {})

    # rows of the table: top-level objects, each followed by its scalar members
    top_rows = []
    member_rows = {}
    for symbol in symbols:
        die = find_variable(dwarf, symbol)
        type_ref = die.ref(dwarf, "DW_AT_type") if die is not None else None
        top_rows.append({
            "address": symbol["address"],
            "size": symbol["size"],
            "type": type_text(dwarf, type_ref) if die is not None else "?",
            "name": symbol["name"],
            # with -flto the compiler makes every symbol LOCAL that is not referred to from outside,
            # so LOCAL means "C static" only in builds without LTO
            "static": symbol["bind"] == "LOCAL" and not dwarf.lto,
            "file": (dwarf.file_of(die) or "?") if die is not None else "?",
        })
        if die is not None and not args.no_members and is_composite(dwarf, type_ref):
            # a struct / union expands to its members only (no line for the struct itself)
            lines = []
            expand_members(dwarf, type_ref, symbol["name"], 0, lines)
            member_rows[symbol["address"]] = lines

    # ---- console (ASCII): top-level objects only
    width_type = max([len(row["type"]) for row in top_rows] + [4])
    width_name = max([len(row["name"]) for row in top_rows] + [4])
    first = symbols[0]["address"] if top_rows else 0
    used_end = max([row["address"] + row["size"] for row in top_rows], default=0)
    if top_rows:
        sys.stdout.write("\n--- J-Scope variables: %d RAM objects at 0x%08X .. 0x%08X ---\n"
                         % (len(top_rows), first, used_end - 1))
    else:
        sys.stdout.write("\n--- J-Scope variables: none found ---\n")
    if not dwarf.cus:
        sys.stdout.write("    (the ELF has no DWARF debug info: types unknown)\n")
    sys.stdout.write("%-10s %5s  %-*s  %-*s  %s\n"
                     % ("address", "bytes", width_type, "type", width_name, "name", "file"))
    for row in top_rows:
        sys.stdout.write("0x%08X %5d  %-*s  %-*s  %s\n"
                         % (row["address"], row["size"], width_type, row["type"], width_name,
                            row["name"] + (" (static)" if row["static"] else ""), row["file"]))
    sys.stdout.write("full list with struct members: %s\n" % args.out.replace("\\", "/"))

    # ---- file (UTF-8, Chinese): everything
    lines = []
    lines.append("J-Scope 可查看的全局变量清单")
    lines.append("")
    lines.append("镜像: %s" % args.elf.replace("\\", "/"))
    if ram_range is not None:
        lines.append("RAM: 0x%08X ~ 0x%08X (%d KB)" % (ram_range[0], ram_range[1] - 1,
                                                     (ram_range[1] - ram_range[0]) // 1024))
    if top_rows:
        lines.append("全局变量: %d 个, 占 0x%08X ~ 0x%08X (%d 字节, 不含库和链接脚本保留的堆、栈)"
                     % (len(top_rows), first, used_end - 1, used_end - first))
    lines.append("")
    lines.append("J-Scope (HSS 模式) 读的是 ELF 文件: 符号表给出变量的地址, DWARF 调试信息给出类型和结构体成员。")
    lines.append("  File -> New Project: 选 J-Link 连接方式, ELF 文件选 Project.elf;")
    lines.append("  随后弹出的符号选择对话框 (Symbol Selection Dialog) 按源文件分组列出变量, 勾选要看的")
    lines.append("  (结构体点 \"+\" 展开成员, 数组要填下标)。采样靠 J-Link 周期读内存, 固件不用改。")
    lines.append("这张表用来查地址和偏移; 没有符号支持的场合 (J-Link Commander、J-Mem) 也按它填地址。")
    lines.append("")
    lines.append("地址: 变量 (或成员) 在 RAM 里的地址      偏移: 成员相对顶层变量的字节偏移")
    lines.append("大小: sizeof, 位域写的是位宽               类型: 源码里的写法")
    if dwarf.lto:
        lines.append("本镜像开了 LTO: 调试信息是链接阶段生成的, J-Scope 的分组可能不按源文件, 按名字找变量即可。")
    else:
        lines.append("标 (static) 的是文件内的 static 变量, J-Scope 同样能看。")
    lines.append("")
    header = "%-10s %-7s %-9s %-*s  %s" % ("地址", "偏移", "大小", width_type, "类型", "变量")
    lines.append(header)
    lines.append("-" * 100)
    for row in top_rows:
        lines.append("%-10s %-7s %-9s %-*s  %s   <- %s" % (
            "0x%08X" % row["address"], "+0x000", row["size"], width_type, row["type"],
            row["name"] + (" (static)" if row["static"] else ""), row["file"]))
        for offset, size, type_name, path, bits in member_rows.get(row["address"], []):
            lines.append("%-10s %-7s %-9s %-*s  %s%s" % (
                "0x%08X" % (row["address"] + offset), "+0x%03X" % offset, format_size(size, bits),
                width_type, type_name, path, "  <- 位域" if bits is not None else ""))
    lines.append("")
    lines.append("共 %d 个顶层变量, %d 个标量成员。" % (len(top_rows), sum(len(rows) for rows in member_rows.values())))
    with open(args.out, "w", encoding="utf-8", newline="\n") as handle:
        handle.write("\n".join(lines) + "\n")
    return 0, None


if __name__ == "__main__":
    STATUS, ERROR = main()
    if ERROR:
        sys.stderr.write("jscope_symbols: %s\n" % ERROR)
    sys.exit(STATUS)
