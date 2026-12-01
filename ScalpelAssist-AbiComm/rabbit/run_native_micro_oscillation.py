"""Toggle the pinned Arma 3 native PhysX pulse DLL without SQF."""
import argparse
import ctypes as c
from ctypes import wintypes as w
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import struct
import sys
import tempfile
import time

import pefile
from native_hen_profile import MAGIC, load_payload
from shared_driver import SharedDriver

ROOT = Path(__file__).resolve().parent
DLL = ROOT / 'native_micro_oscillation.dll'
GAME = Path(r'C:\Program Files (x86)\Steam\steamapps\common\Arma 3\arma3_x64.exe')
GAME_SHA256 = '3046ad023cffafdf48e1acff4898ca0463295287efa3635665860c4a9683b8bc'
EXPECTED_PROLOGUE = bytes.fromhex('4c894c24204c8944241848894c2408')
FRAME_RVA = 0x11527e0
WAIT_OBJECT_0 = 0
SNAP_PROCESS = 0x00000002

parser = argparse.ArgumentParser()
parser.add_argument('action', choices=('start', 'stop', 'check', 'set-load'))
parser.add_argument('--load', type=int, default=100)
parser.add_argument('--elevated', action='store_true', help=argparse.SUPPRESS)
parser.add_argument('--result-file', help=argparse.SUPPRESS)
args = parser.parse_args()

kernel = c.WinDLL('kernel32', use_last_error=True)
kernel.CreateToolhelp32Snapshot.argtypes = (w.DWORD, w.DWORD)
kernel.CreateToolhelp32Snapshot.restype = w.HANDLE
kernel.Process32FirstW.argtypes = (w.HANDLE, c.c_void_p)
kernel.Process32FirstW.restype = w.BOOL
kernel.Process32NextW.argtypes = (w.HANDLE, c.c_void_p)
kernel.Process32NextW.restype = w.BOOL
kernel.OpenProcess.argtypes = (w.DWORD, w.BOOL, w.DWORD)
kernel.OpenProcess.restype = w.HANDLE
kernel.WaitForSingleObject.argtypes = (w.HANDLE, w.DWORD)
kernel.WaitForSingleObject.restype = w.DWORD

kernel.GetExitCodeProcess.argtypes = (w.HANDLE, c.POINTER(w.DWORD))
kernel.GetExitCodeProcess.restype = w.BOOL
kernel.GetModuleHandleW.argtypes = (w.LPCWSTR,)
kernel.GetModuleHandleW.restype = w.HMODULE
kernel.GetModuleFileNameW.argtypes = (w.HMODULE, w.LPWSTR, w.DWORD)
kernel.GetModuleFileNameW.restype = w.DWORD
kernel.GetProcAddress.argtypes = (w.HMODULE, c.c_char_p)
kernel.GetProcAddress.restype = c.c_void_p
kernel.GetModuleHandleExW.argtypes = (w.DWORD, c.c_void_p, c.POINTER(w.HMODULE))
kernel.GetModuleHandleExW.restype = w.BOOL

kernel.QueryFullProcessImageNameW.argtypes = (w.HANDLE, w.DWORD, w.LPWSTR, c.POINTER(w.DWORD))
kernel.QueryFullProcessImageNameW.restype = w.BOOL
kernel.GetProcessTimes.argtypes = (w.HANDLE, c.POINTER(w.FILETIME), c.POINTER(w.FILETIME),
                                   c.POINTER(w.FILETIME), c.POINTER(w.FILETIME))
kernel.GetProcessTimes.restype = w.BOOL
kernel.CloseHandle.argtypes = (w.HANDLE,)
kernel.CloseHandle.restype = w.BOOL

shell = c.WinDLL('shell32', use_last_error=True)
shell.IsUserAnAdmin.argtypes = ()
shell.IsUserAnAdmin.restype = w.BOOL

class SHELLEXECUTEINFOW(c.Structure):
    _fields_ = [('cbSize', w.DWORD), ('fMask', c.c_ulong), ('hwnd', w.HWND),
                ('lpVerb', w.LPCWSTR), ('lpFile', w.LPCWSTR), ('lpParameters', w.LPCWSTR),
                ('lpDirectory', w.LPCWSTR), ('nShow', c.c_int), ('hInstApp', w.HINSTANCE),
                ('lpIDList', c.c_void_p), ('lpClass', w.LPCWSTR), ('hkeyClass', w.HANDLE),
                ('dwHotKey', w.DWORD), ('hIcon', w.HANDLE), ('hProcess', w.HANDLE)]

shell.ShellExecuteExW.argtypes = (c.POINTER(SHELLEXECUTEINFOW),)
shell.ShellExecuteExW.restype = w.BOOL

class PROCESSENTRY32W(c.Structure):
    _fields_ = [('dwSize', w.DWORD), ('cntUsage', w.DWORD), ('th32ProcessID', w.DWORD),
                ('th32DefaultHeapID', c.c_size_t), ('th32ModuleID', w.DWORD),
                ('cntThreads', w.DWORD), ('th32ParentProcessID', w.DWORD),
                ('pcPriClassBase', c.c_long), ('dwFlags', w.DWORD),
                ('szExeFile', w.WCHAR * 260)]

def fail(message):
    raise RuntimeError(f'{message} (Win32={c.get_last_error()})')

def processes():
    snapshot = kernel.CreateToolhelp32Snapshot(SNAP_PROCESS, 0)
    if snapshot == w.HANDLE(-1).value:
        fail('Process snapshot failed')
    try:
        entry = PROCESSENTRY32W()
        entry.dwSize = c.sizeof(entry)
        found = []
        valid = kernel.Process32FirstW(snapshot, c.byref(entry))
        while valid:
            if entry.szExeFile.lower() == 'arma3_x64.exe':
                found.append(entry.th32ProcessID)
            valid = kernel.Process32NextW(snapshot, c.byref(entry))
        return found
    finally:
        kernel.CloseHandle(snapshot)

def modules(process, driver):
    ntdll = c.WinDLL('ntdll', use_last_error=True)
    query = ntdll.NtQueryInformationProcess
    query.argtypes = (w.HANDLE, w.ULONG, c.c_void_p, w.ULONG, c.c_void_p)
    query.restype = c.c_long
    basic = (c.c_void_p * 6)()
    if query(process, 0, c.byref(basic), c.sizeof(basic), None) < 0 or not basic[1]:
        raise RuntimeError('Arma PEB is unavailable')
    loader = struct.unpack('<Q', driver.read(basic[1] + 0x18, 8))[0]
    if not loader:
        raise RuntimeError('Arma module loader is unavailable')
    head = loader + 0x20
    link = struct.unpack('<Q', driver.read(head, 8))[0]
    result = {}
    for _ in range(256):
        if link == head:
            return result
        if not 0x10010 <= link <= 0x7ffffffeffff:
            raise RuntimeError('Invalid Arma module list pointer')
        entry = link - 0x10
        base = struct.unpack('<Q', driver.read(entry + 0x30, 8))[0]
        name_length = struct.unpack('<H', driver.read(entry + 0x58, 2))[0]
        name_buffer = struct.unpack('<Q', driver.read(entry + 0x60, 8))[0]
        if 0 < name_length <= 512 and name_length % 2 == 0 and name_buffer:
            try:
                name = driver.read(name_buffer, name_length).decode('utf-16-le').lower()
                result[name] = base
            except (UnicodeError, RuntimeError):
                pass
        link = struct.unpack('<Q', driver.read(link, 8))[0]
    raise RuntimeError('Arma module list is too long')

def export_rva(name):
    image = pefile.PE(str(DLL))
    for symbol in image.DIRECTORY_ENTRY_EXPORT.symbols:
        if symbol.name == name:
            return symbol.address
    raise RuntimeError(f'Missing DLL export {name!r}')

def process_image(process):
    image_path = c.create_unicode_buffer(32768)
    length = w.DWORD(len(image_path))
    if not kernel.QueryFullProcessImageNameW(process, 0, image_path, c.byref(length)):
        fail('QueryFullProcessImageNameW failed')
    return Path(image_path.value)

def process_created(process):
    created, exited, kernel_time, user_time = (w.FILETIME() for _ in range(4))
    if not kernel.GetProcessTimes(process, c.byref(created), c.byref(exited),
                                  c.byref(kernel_time), c.byref(user_time)):
        fail('Arma process creation time is unavailable')
    return (created.dwHighDateTime << 32) | created.dwLowDateTime

def mapping_record(pid):
    directory = Path(os.environ['LOCALAPPDATA']) / 'ScalpelAssist'
    directory.mkdir(exist_ok=True)
    return directory / f'micro-{pid}.map.json'

def resolve_import(module, symbol, module_map):
    local = kernel.GetModuleHandleW(module)
    if not local:
        raise RuntimeError(f'Local import module {module} is unavailable')
    address = kernel.GetProcAddress(local, symbol)
    if not address:
        raise RuntimeError(f'Import {symbol!r} is unavailable')
    source = w.HMODULE()
    if not kernel.GetModuleHandleExW(6, address, c.byref(source)):
        fail(f'Import source for {symbol!r} is unavailable')
    source_path = c.create_unicode_buffer(32768)
    if not kernel.GetModuleFileNameW(source, source_path, len(source_path)):
        fail(f'Import source path for {symbol!r} is unavailable')
    source_name = Path(source_path.value).name.lower()
    remote = module_map.get(source_name)
    if not remote:
        raise RuntimeError(f'Import module {source_name} is unavailable in Arma')
    return remote + address - source.value

def manual_map(driver, module_map):
    pe = pefile.PE(str(DLL))
    if getattr(pe, 'DIRECTORY_ENTRY_TLS', None):
        raise RuntimeError('Native DLL TLS callbacks need a mapped loader')
    size = pe.OPTIONAL_HEADER.SizeOfImage
    mapped = driver.allocate(size)
    if not 0x10000 <= mapped <= 0x7ffffffeffff or mapped & 0xfff:
        raise RuntimeError('Invalid native image allocation')
    image = bytearray(size)
    source = DLL.read_bytes()
    image[:pe.OPTIONAL_HEADER.SizeOfHeaders] = source[:pe.OPTIONAL_HEADER.SizeOfHeaders]
    for section in pe.sections:
        start = section.VirtualAddress
        raw = section.get_data()
        if start + len(raw) > size:
            raise RuntimeError('Native DLL section exceeds image size')
        image[start:start + len(raw)] = raw
    delta = mapped - pe.OPTIONAL_HEADER.ImageBase
    for block in pe.DIRECTORY_ENTRY_BASERELOC:
        for relocation in block.entries:
            if relocation.type == 0:
                continue
            if relocation.type != 10 or relocation.rva + 8 > size:
                raise RuntimeError('Unsupported native DLL relocation')
            value = struct.unpack_from('<Q', image, relocation.rva)[0]
            struct.pack_into('<Q', image, relocation.rva, (value + delta) & 0xffffffffffffffff)
    for descriptor in pe.DIRECTORY_ENTRY_IMPORT:
        module = descriptor.dll.decode('ascii')
        for imported in descriptor.imports:
            if imported.name is None:
                raise RuntimeError('Ordinal native DLL import is unsupported')
            address = resolve_import(module, imported.name, module_map)
            iat = imported.address - pe.OPTIONAL_HEADER.ImageBase
            struct.pack_into('<Q', image, iat, address)
    for start in range(0, size, 65536):
        driver.write(mapped + start, bytes(image[start:start + 65536]))
    driver.flush(mapped, size)
    exception = pe.OPTIONAL_HEADER.DATA_DIRECTORY[3]
    if not exception.VirtualAddress or exception.Size % 12:
        raise RuntimeError('Native DLL exception table is invalid')
    exports = {item.name: item.address for item in pe.DIRECTORY_ENTRY_EXPORT.symbols}
    return {'base': mapped, 'entry': mapped + pe.OPTIONAL_HEADER.AddressOfEntryPoint,
            'start': mapped + exports[b'StartMicroOscillation'],
            'stop': mapped + exports[b'StopMicroOscillation'],
            'exception': mapped + exception.VirtualAddress,
            'exception_count': exception.Size // 12,
            'sha256': hashlib.sha256(source).hexdigest()}

def native_hook_call(pid, base, driver, action, mapping):
    client = next((path for path in (ROOT.parent / 'ScalpelNativeDriver.exe',
                                    ROOT.parent / 'ScalpelAssist.exe',
                                    ROOT.parent / 'bin/x64/speed1000/ScalpelAssist.exe')
                   if path.is_file()), None)
    if client is None:
        raise RuntimeError('Native driver client is missing')
    blob, offset = load_payload(ROOT)
    struct.pack_into('<Q', blob, offset['image_base'], base)
    blob[offset['magic']:offset['magic'] + 8] = MAGIC
    struct.pack_into('<I', blob, offset['micro_mode'], 2 if action == 'start' and
                     not mapping.get('initialized') else 3)
    for field, value in (('micro_mapped_base', mapping['base']),
                         ('micro_mapped_entry', mapping['entry']),
                         ('micro_mapped_export', mapping[action]),
                         ('micro_exception_table', mapping['exception'])):
        struct.pack_into('<Q', blob, offset[field], value)
    struct.pack_into('<I', blob, offset['micro_exception_count'], mapping['exception_count'])
    allocation = subprocess.run([str(client), '--native-hen-alloc', str(pid), f'{base:x}'],
                                check=False, capture_output=True, text=True, timeout=20)
    if allocation.returncode:
        raise RuntimeError('Native driver allocation failed: ' +
                           (allocation.stderr.strip() or allocation.stdout.strip()))
    match = re.fullmatch(r'NATIVE_HEN_CAVE=0x([0-9a-fA-F]+)', allocation.stdout.strip())
    if not match:
        raise RuntimeError('Native driver returned an invalid allocation receipt')
    cave = int(match.group(1), 16)
    if driver.read(cave, len(blob)) != bytes(len(blob)):
        raise RuntimeError('Native driver page is not empty')
    driver.write(cave, bytes(blob))
    run = subprocess.run([str(client), '--native-hen-run', str(pid), f'{base:x}', f'{cave:x}',
                          f'{offset["driver_entry"]:x}', f'{offset["driver_hook"]:x}',
                          f'{offset["driver_state"]:x}'],
                         check=False, capture_output=True, text=True, timeout=45)
    flag = struct.unpack('<I', driver.read(cave + offset['flag'], 4))[0]
    result = struct.unpack('<I', driver.read(cave + offset['micro_result'], 4))[0]
    module = struct.unpack('<Q', driver.read(cave + offset['entity'], 8))[0]
    hook_status = struct.unpack('<I', driver.read(cave + offset['driver_state'] + 44, 4))[0]
    if run.returncode or flag != 2 or hook_status != 4 or result:
        raise RuntimeError(f'Native {action} failed: flag={flag} result={result} module=0x{module:x} '
                           f'hook={hook_status} {run.stdout.strip()} {run.stderr.strip()}')

def run_elevated():
    result_path = Path(tempfile.gettempdir()) / f'scalpel-micro-{c.windll.kernel32.GetCurrentProcessId()}.txt'
    result_path.unlink(missing_ok=True)
    command = subprocess.list2cmdline([str(Path(__file__).resolve()), args.action,
                                       '--load', str(args.load),
                                       '--elevated', '--result-file', str(result_path)])
    request = SHELLEXECUTEINFOW()
    request.cbSize = c.sizeof(request)
    request.fMask = 0x00000040
    request.lpVerb = 'runas'
    request.lpFile = sys.executable
    request.lpParameters = command
    request.lpDirectory = str(ROOT)
    request.nShow = 0
    if not shell.ShellExecuteExW(c.byref(request)):
        fail('Administrator approval failed')
    try:
        if kernel.WaitForSingleObject(request.hProcess, 60000) != WAIT_OBJECT_0:
            raise RuntimeError('Elevated native command timed out')
        code = w.DWORD()
        if not kernel.GetExitCodeProcess(request.hProcess, c.byref(code)):
            fail('Elevated command status failed')
        result = result_path.read_text(encoding='utf-8').strip() if result_path.exists() else ''
        if code.value:
            raise RuntimeError(result or f'Elevated native command failed, exit={code.value}')
        print(result or f'MICRO_OSCILLATION {"running" if args.action == "start" else "stopped"}')
    finally:
        kernel.CloseHandle(request.hProcess)
        result_path.unlink(missing_ok=True)

def run():
    if not 1 <= args.load <= 100:
        raise RuntimeError('Micro-oscillation load must be from 1 to 100 percent')
    if struct.calcsize('P') != 8:
        raise RuntimeError('Use 64-bit Python')
    if not DLL.is_file():
        raise RuntimeError('Build native_micro_oscillation.dll first')
    if hashlib.sha256(GAME.read_bytes()).hexdigest() != GAME_SHA256:
        raise RuntimeError('Arma executable does not match the pinned build')
    if args.action == 'check':
        export_rva(b'StartMicroOscillation')
        export_rva(b'StopMicroOscillation')
        load_payload(ROOT)
        print('MICRO_OSCILLATION build=ok')
        return
    found = processes()
    if len(found) != 1:
        raise RuntimeError(f'Expected one Arma process, found {len(found)}')
    pid = found[0]
    process = kernel.OpenProcess(0x1000, False, pid)
    if not process:
        if c.get_last_error() == 5:
            raise RuntimeError('Windows denied native access to the Arma process (Win32=5). Check the game protection and process permissions')
        fail('OpenProcess failed')
    try:
        if process_image(process) != GAME:
            raise RuntimeError('Running Arma executable path differs from the pinned build')
        created = process_created(process)
        with SharedDriver(pid) as driver:
            module_map = modules(process, driver)
            base = driver.image_base()
            if module_map.get('arma3_x64.exe') != base:
                raise RuntimeError('Arma module base differs from the driver')
            record_path = mapping_record(pid)
            if args.action in ('start', 'set-load'):
                load_path = record_path.parent / f'micro-{pid}.load'
                temporary_load_path = load_path.with_suffix('.load.tmp')
                temporary_load_path.write_text(str(args.load), encoding='ascii')
                os.replace(temporary_load_path, load_path)
            if args.action == 'set-load':
                message = f'MICRO_OSCILLATION load={args.load}% pid={pid}'
                if args.result_file:
                    Path(args.result_file).write_text(message, encoding='utf-8')
                print(message)
                return
            mapping = json.loads(record_path.read_text(encoding='utf-8')) if record_path.exists() else None
            if mapping is not None:
                if (mapping.get('pid') == pid and mapping.get('game_base') == base and
                    mapping.get('process_created') == created and
                    mapping.get('sha256') != hashlib.sha256(DLL.read_bytes()).hexdigest()):
                    raise RuntimeError('Previous DLL version is mapped in this Arma session; restart Arma before injecting the updated DLL')
                if (mapping.get('pid') != pid or mapping.get('game_base') != base or
                    (mapping.get('process_created') is not None and
                     mapping['process_created'] != created) or
                    mapping.get('sha256') != hashlib.sha256(DLL.read_bytes()).hexdigest() or
                    driver.read(mapping['base'], 2) != b'MZ'):
                    mapping = None
            if mapping is None and args.action == 'stop':
                print('MICRO_OSCILLATION stopped')
                return
            if mapping is None:
                if driver.read(base + FRAME_RVA, len(EXPECTED_PROLOGUE)) != EXPECTED_PROLOGUE:
                    raise RuntimeError('Frame hook prologue differs from the pinned build')
                mapping = manual_map(driver, module_map)
                mapping.update(pid=pid, game_base=base, process_created=created)
                record_path.write_text(json.dumps(mapping), encoding='utf-8')
            native_hook_call(pid, base, driver, args.action, mapping)
            if args.action == 'start':
                mapping['initialized'] = True
                mapping['process_created'] = created
                record_path.write_text(json.dumps(mapping), encoding='utf-8')
            message = f'MICRO_OSCILLATION {"running" if args.action == "start" else "stopped"} pid={pid}'
            if args.result_file:
                Path(args.result_file).write_text(message, encoding='utf-8')
            print(message)
    finally:
        kernel.CloseHandle(process)

if __name__ == '__main__':
    try:
        if args.action != 'check' and not shell.IsUserAnAdmin():
            if args.elevated:
                raise RuntimeError('Administrator rights are unavailable')
            run_elevated()
        else:
            run()
    except (OSError, RuntimeError) as error:
        message = f'MICRO_OSCILLATION error={error}'
        if args.result_file:
            Path(args.result_file).write_text(message, encoding='utf-8')
        print(message, file=sys.stderr)
        sys.exit(1)
