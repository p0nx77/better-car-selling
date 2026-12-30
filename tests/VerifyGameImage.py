import pathlib
import struct
import sys

game_path, output_path = map(pathlib.Path, sys.argv[1:])
with game_path.open("rb") as game:
    game.seek(0x3C)
    pe_offset = struct.unpack("<I", game.read(4))[0]
    game.seek(pe_offset)
    signature, machine, count, timestamp, _, _, optional_size, _ = struct.unpack("<4sHHIIIHH", game.read(24))
    optional = game.read(optional_size)
    assert signature == b"PE\0\0" and machine == 0x8664
    assert timestamp == 0x6AF783D4 and struct.unpack_from("<I", optional, 0x38)[0] >= 0xABCE1F0
    allocator_rva = 0x7CD4B0
    for section in range(count):
        metadata = game.read(40)
        _, rva, raw_size, raw_pointer = struct.unpack_from("<IIII", metadata, 8)
        if rva <= allocator_rva <= rva + raw_size - 43:
            game.seek(raw_pointer + allocator_rva - rva)
            code = game.read(43)
            break
    else:
        raise RuntimeError("Allocator guard is outside file-backed sections")

assert allocator_rva + 7 + struct.unpack_from("<i", code, 3)[0] == 0xABCE178
assert allocator_rva + 43 + struct.unpack_from("<i", code, 39)[0] == 0xABCE1E8
output_path.write_bytes(code)
print("PASS: local PE identity and both managed-heap offsets.")
