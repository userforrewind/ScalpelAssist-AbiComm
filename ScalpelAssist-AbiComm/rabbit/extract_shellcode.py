import pathlib
import struct
import pefile

root = pathlib.Path(__file__).parent
obj = (root / 'compile_probe.obj').read_bytes()
symbols_offset, count = struct.unpack_from('<II', obj, 8)
strings_offset = symbols_offset + count * 18
names = {}
i = 0
while i < count:
    record = obj[symbols_offset+i*18:symbols_offset+(i+1)*18]
    raw = record[:8]
    if raw[:4] == bytes(4):
        at = strings_offset + struct.unpack_from('<I', raw, 4)[0]
        name = obj[at:].split(b'\0', 1)[0].decode('ascii')
    else:
        name = raw.split(b'\0', 1)[0].decode('ascii', 'replace')
    value, section = struct.unpack_from('<Ih', record, 8)
    if section == 1:
        names[name] = value
    i += 1 + record[17]
print(names)
pe = pefile.PE(str(root / 'compile_probe.dll'), fast_load=True)
text = next(section for section in pe.sections if section.Name.startswith(b'.text'))
blob = pe.get_data(text.VirtualAddress, text.Misc_VirtualSize)
print('section', text.Name, len(blob), 'entry', blob[:20].hex())
(root / 'compile_probe.bin').write_bytes(blob)
