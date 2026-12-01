import pefile, struct, pathlib

root = pathlib.Path(__file__).resolve().parents[1]
pe = pefile.PE(str(root / 'work' / 'sqf_payload.dll'))
entry = next(s.address for s in pe.DIRECTORY_ENTRY_EXPORT.symbols if s.name == b'SqfEntry')
section = next(s for s in pe.sections if s.VirtualAddress <= entry < s.VirtualAddress + s.Misc_VirtualSize)
code = section.get_data()[entry - section.VirtualAddress:]

markers = (
    struct.pack('<Q', 0x1122334455667788),
    struct.pack('<Q', 0x8877665544332211),
    struct.pack('<I', 0xA1B2C3D4),
    struct.pack('<Q', 0xDEADBEEFCAFEBABE),
)
offsets = [code.index(marker) for marker in markers]
assert offsets[1] == offsets[0] + 8
assert offsets[2] == offsets[1] + 8
assert offsets[3] == offsets[0] + 80
code = code[:offsets[3] + 8]
assert not getattr(pe, 'DIRECTORY_ENTRY_BASERELOC', [])

base = offsets[0]
lines = [
    '#pragma once',
    '#include <array>',
    '#include <cstddef>',
    '#include <cstdint>',
    'namespace scalpel {',
    f'inline constexpr std::size_t sqf_payload_base_offset = {base};',
    f'inline constexpr std::size_t sqf_payload_source_offset = {base + 8};',
    f'inline constexpr std::size_t sqf_payload_size_offset = {base + 16};',
    f'inline constexpr std::size_t sqf_payload_thread_offset = {base + 24};',
    f'inline constexpr std::size_t sqf_payload_set_hook_offset = {base + 32};',
    f'inline constexpr std::size_t sqf_payload_hook_handle_offset = {base + 40};',
    f'inline constexpr std::size_t sqf_payload_post_message_offset = {base + 48};',
    f'inline constexpr std::size_t sqf_payload_done_offset = {base + 56};',
    f'inline constexpr std::size_t sqf_payload_result_offset = {base + 60};',
    f'inline constexpr std::size_t sqf_payload_unhook_offset = {base + 64};',
    f'inline constexpr std::size_t sqf_payload_call_next_offset = {base + 72};',
    f'inline constexpr std::array<std::uint8_t, {len(code)}> sqf_payload = {{',
]
for i in range(0, len(code), 16):
    lines.append('    ' + ', '.join(f'0x{x:02x}' for x in code[i:i + 16]) + ',')
lines.extend(['};', '}'])
(root / 'src' / 'sqf_payload_bytes.hpp').write_text('\n'.join(lines) + '\n')
