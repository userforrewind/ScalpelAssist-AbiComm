"""Python, Arma 3 x64 pinned build, external AbiComm client: descriptor selection."""

import struct


def select_descriptors(addresses, read_value, executable_page, base, image_size, original, is_scratch=lambda _: False):
    """Return two sorted descriptor addresses and per-candidate diagnostics."""
    diagnostics = []
    seen = set()
    for address in addresses:
        item = {'address': address, 'value': None, 'in_image': False,
                'offset': None, 'aligned': address % 8 == 0,
                'address_in_range': 0x10000000000 < address < 0x700000000000,
                'executable': False, 'valid': False, 'reason': ''}
        duplicate = address in seen
        seen.add(address)
        try:
                raw = read_value(address)
                item['value'] = struct.unpack('<Q', raw)[0]
                item['in_image'] = base <= item['value'] < base + image_size
                item['offset'] = item['value'] - base
                item['executable'] = bool(executable_page(item['value']))
                if duplicate:
                    item['reason'] = 'duplicate'
                elif not item['address_in_range']:
                    item['reason'] = 'address outside user range'
                elif is_scratch(address):
                    item['reason'] = 'probe scratch'
                elif not item['aligned']:
                    item['reason'] = 'unaligned'
                elif item['value'] != original:
                    item['reason'] = 'unexpected value'
                elif not item['in_image']:
                    item['reason'] = 'outside image'
                elif not item['executable']:
                    item['reason'] = 'non-executable target'
                else:
                    item['valid'] = True
        except (OSError, ValueError, struct.error) as exc:
            item['reason'] = 'read/query failed: ' + str(exc)
        diagnostics.append(item)
    valid = sorted(item['address'] for item in diagnostics if item['valid'])
    if len(valid) < 2:
        raise ValueError(f'need at least 2 valid command descriptors; diagnostics={diagnostics!r}')
    return tuple(valid[:2]), diagnostics
