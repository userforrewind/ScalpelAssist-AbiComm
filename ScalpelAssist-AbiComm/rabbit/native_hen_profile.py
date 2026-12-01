"""Pinned native hen payload layout, shared by the runner and build checks."""
import hashlib
import json
import math
from pathlib import Path
import struct

MAGIC = b'NHENv2\0\0'
CREATE_AGENT_RVA = 0x4619F0

def load_payload(directory=None):
    directory = Path(directory) if directory else Path(__file__).resolve().parent
    blob = bytearray((directory / 'native_hen.bin').read_bytes())
    metadata = json.loads((directory / 'native_hen.json').read_text(encoding='utf-8'))
    if metadata.get('version') != 3 or metadata.get('state_size') != 112:
        raise ValueError('Unsupported native hen payload layout. Rebuild it.')
    if len(blob) != metadata['size'] or len(blob) > 0x1000:
        raise ValueError('Native hen payload size mismatch.')
    if hashlib.sha256(blob).hexdigest() != metadata['sha256']:
        raise ValueError('Native hen payload hash mismatch. Rebuild it.')
    state = metadata['state']
    if not 0 <= metadata['entry'] < len(blob) or not 0 <= state <= len(blob) - 112:
        raise ValueError('Native hen entry/state is outside its payload.')
    if not 0 <= metadata['driver_state'] <= len(blob) - 80 or any(
            not 0 <= metadata[name] < len(blob)
            for name in ('driver_entry', 'driver_hook', 'driver_cleanup')):
        raise ValueError('Native hen driver entry/state is outside its payload.')
    if blob[metadata['driver_state']:metadata['driver_state'] + 80] != bytes(80):
        raise ValueError('Native hen driver state must start empty.')
    if blob[state:state + 112] != bytes(112):
        raise ValueError('Native hen state must start empty.')
    offsets = {
        'entry': metadata['entry'], 'image_base': state,
        'driver_state': metadata['driver_state'],
        'driver_entry': metadata['driver_entry'],
        'driver_hook': metadata['driver_hook'],
        'driver_cleanup': metadata['driver_cleanup'],
        'flag': state + 8, 'instruction_count': state + 12,
        'captured_gs': state + 16, 'entity': state + 24,
        'position': state + 32, 'batch_count': state + 44, 'magic': state + 48,
        'original_target': state + 56, 'class_name': state + 64,
        'placement_mode': state + 80, 'calls': state + 88,
        'cancelled': state + 92,
        'hook_hits': state + 96, 'context_rejections': state + 100,
        'last_game_state': state + 104,
    }
    return blob, offsets

def configure_payload(blob, offsets, image_base, original_target, position, batch_count=1):
    if len(position) != 3 or not all(math.isfinite(value) and abs(value) < 1e7 for value in position):
        raise ValueError('Invalid native hen spawn position.')
    struct.pack_into('<Q', blob, offsets['image_base'], image_base)
    struct.pack_into('<I', blob, offsets['batch_count'], batch_count)
    struct.pack_into('<Q', blob, offsets['original_target'], original_target)
    struct.pack_into('<3f', blob, offsets['position'], *position)
    blob[offsets['magic']:offsets['magic'] + 8] = MAGIC
    name = b'Hen_random_F\0'
    blob[offsets['class_name']:offsets['class_name'] + len(name)] = name
    blob[offsets['placement_mode']:offsets['placement_mode'] + 5] = b'NONE\0'
