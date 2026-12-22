"""Verify the generated Windows plugin and its required Stracker entry point."""
import struct
import sys
from pathlib import Path

dll_path = Path(sys.argv[1])
assert dll_path.name == "HunterLink.dll", f"Expected HunterLink.dll output, got {dll_path.name}"
data = dll_path.read_bytes()
assert data[:2] == b"MZ", "Output is not a Windows PE file"
pe = struct.unpack_from("<I", data, 0x3C)[0]
assert data[pe:pe+4] == b"PE\0\0", "PE signature missing"
machine, sections, _, _, _, optional_size, _ = struct.unpack_from("<HHIIIHH", data, pe+4)
assert machine == 0x8664, f"Expected x64 DLL, got machine 0x{machine:04x}"
assert sections > 0
optional = pe + 24
magic = struct.unpack_from("<H", data, optional)[0]
assert magic == 0x20B, "Expected PE32+"
image_base = struct.unpack_from("<Q", data, optional+24)[0]
directory = optional + 112
export_rva, export_size = struct.unpack_from("<II", data, directory)
assert export_rva and export_size, "Export directory missing"
section_table = optional + optional_size
def offset(rva):
    for i in range(sections):
        pos = section_table + i*40
        virtual_size, virtual_addr, raw_size, raw_ptr = struct.unpack_from("<IIII", data, pos+8)
        if virtual_addr <= rva < virtual_addr + max(virtual_size, raw_size):
            return raw_ptr + rva - virtual_addr
    raise AssertionError(f"RVA 0x{rva:x} has no section")
exp = offset(export_rva)
_, _, _, _, _, _, funcs, names, _, name_rva, ordinal_rva = struct.unpack_from("<IIHHIIIIIII", data, exp)
plugin_names = set()
for i in range(names):
    rva = struct.unpack_from("<I", data, offset(name_rva)+i*4)[0]
    end = data.index(0, offset(rva))
    plugin_names.add(data[offset(rva):end].decode("ascii"))
assert "Initialize" in plugin_names, f"Stracker Initialize export missing: {sorted(plugin_names)}"
print(f"PASS PE32+ x64 DLL; image base 0x{image_base:x}; {funcs} exports including Initialize")
