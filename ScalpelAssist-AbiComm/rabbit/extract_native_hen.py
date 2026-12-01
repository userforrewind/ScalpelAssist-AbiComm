"""Extract and validate the position independent native hen test payload."""
import hashlib
import json
from pathlib import Path
import sys

import pefile

def extract(source):
    image = pefile.PE(str(source))
    section = next(item for item in image.sections if item.Name.rstrip(b'\0') == b'.text')
    if getattr(image, 'DIRECTORY_ENTRY_IMPORT', None):
        raise ValueError('The native payload must have no imports.')
    if any(entry.type for block in getattr(image, 'DIRECTORY_ENTRY_BASERELOC', []) for entry in block.entries):
        raise ValueError('The native payload must have no absolute relocations.')
    exports = {item.name.decode(): item.address - section.VirtualAddress for item in image.DIRECTORY_ENTRY_EXPORT.symbols}
    blob = image.get_data(section.VirtualAddress, section.Misc_VirtualSize)
    for name in ('entry', 'hen_state', 'native_hen_run', 'driver_hook_state',
                 'native_hen_driver_entry', 'native_hen_driver_hook', 'native_hen_driver_cleanup',
                 'micro_mode', 'micro_result',
                 'micro_mapped_base', 'micro_mapped_entry', 'micro_mapped_export',
                 'micro_exception_table', 'micro_exception_count'):
        if not 0 <= exports[name] < len(blob):
            raise ValueError('Export outside the payload: ' + name)
    if (len(blob) > 0x1000 or exports['hen_state'] + 112 > len(blob) or
            exports['driver_hook_state'] + 96 > len(blob) or
            exports['micro_mode'] + 4 > len(blob) or
            exports['micro_result'] + 4 > len(blob) or
            any(exports[name] + size > len(blob) for name, size in (
                ('micro_mapped_base', 8), ('micro_mapped_entry', 8),
                ('micro_mapped_export', 8), ('micro_exception_table', 8),
                ('micro_exception_count', 4)))):
        raise ValueError('The native payload does not fit its dedicated page.')
    metadata = {
        'version': 4,
        'sha256': hashlib.sha256(blob).hexdigest(),
        'size': len(blob),
        'entry': exports['entry'],
        'state': exports['hen_state'],
        'state_size': 112,
        'driver_state': exports['driver_hook_state'],
        'driver_state_size': 96,
        'micro_mode': exports['micro_mode'],
        'micro_result': exports['micro_result'],
        'micro_mapped_base': exports['micro_mapped_base'],
        'micro_mapped_entry': exports['micro_mapped_entry'],
        'micro_mapped_export': exports['micro_mapped_export'],
        'micro_exception_table': exports['micro_exception_table'],
        'micro_exception_count': exports['micro_exception_count'],
        'driver_entry': exports['native_hen_driver_entry'],
        'driver_hook': exports['native_hen_driver_hook'],
        'driver_cleanup': exports['native_hen_driver_cleanup'],
    }
    output = Path(__file__).resolve().parent
    (output / 'native_hen.bin').write_bytes(blob)
    (output / 'native_hen.json').write_text(json.dumps(metadata, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(metadata))

if __name__ == '__main__':
    extract(Path(sys.argv[1]))
