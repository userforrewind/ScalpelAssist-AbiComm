"""Python, Arma 3 x64 pinned build, client SQF VM: inject and verify SQF."""
import argparse
import ctypes as c
from collections import deque
import hashlib
import pathlib
import re
import secrets
import struct
import subprocess
import sys
import tempfile
import time
import winreg
from ctypes import wintypes as w
from descriptor_selection import select_descriptors
import payloads

parser = argparse.ArgumentParser(description='Inject and verify Arma 3 SQF through AbiComm')
parser.add_argument('payload_file', nargs='?')
parser.add_argument('--stage', choices=(*payloads.STAGES, 'state_clobber', 'chat_flood', 'kill_all'))
parser.add_argument('--run-id')
parser.add_argument('--dry-run', action='store_true')
parser.add_argument('--abort', action='store_true')
parser.add_argument('--strict', action='store_true')
parser.add_argument('--ping-only', action='store_true', help=argparse.SUPPRESS)
parser.add_argument('--expect-receipt', help=argparse.SUPPRESS)
parser.add_argument('--native-hen', action='store_true', help='Create one Hen_random_F through the native C++ callback')
parser.add_argument('--hen-batch', type=int, default=1, help='Create this many hens in one native callback')
parser.add_argument('--native-hen-check', action='store_true', help='Check native hen prerequisites without creating an object')
args = parser.parse_args()
if args.native_hen_check:
    args.native_hen = True
if args.native_hen and (args.payload_file or args.stage or args.abort or args.ping_only or args.dry_run or args.expect_receipt):
    parser.error('--native-hen is a standalone single-object test')
if args.hen_batch < 1 or args.hen_batch > 10000 or (args.hen_batch != 1 and not args.native_hen):
    parser.error('--hen-batch requires --native-hen and a value from 1 to 10000')

if args.stage or args.abort:
    if args.payload_file or args.ping_only:
        parser.error('stage/abort cannot be combined with a positional payload or --ping-only')
    run_id = args.run_id or secrets.token_hex(3)
    stages = payloads.STAGES if args.stage == 'kill_all' else (('abort',) if args.abort else (args.stage,))
    failures = []
    with tempfile.TemporaryDirectory(prefix='rabbit_') as temp_dir:
        for index, stage in enumerate(stages):
            script, receipt = getattr(payloads, stage)(run_id)
            print(f'run_id={run_id} stage={stage} receipt={receipt}')
            if args.dry_run:
                print(script)
                continue
            script_path = pathlib.Path(temp_dir) / (stage + '.sqf')
            script_path.write_text(script, encoding='utf-8')
            result = subprocess.run([sys.executable, __file__, str(script_path),
                                     '--expect-receipt', receipt], check=False)
            if result.returncode:
                failures.append(stage)
                print(f'stage failed: {stage} (exit={result.returncode})', file=sys.stderr)
                if args.strict or args.stage != 'kill_all':
                    break
            if args.stage == 'kill_all' and index < len(stages) - 1 and not args.dry_run:
                time.sleep(5)
    if failures:
        print('failed stages: ' + ', '.join(failures), file=sys.stderr)
        sys.exit(1)
    sys.exit(0)

# Pinned build/session configuration. Re-resolve live VAs after a game restart.
PID = None
BASE = None
CAVE = None
DESCRIPTORS = None
EXE = pathlib.Path(r'C:\Program Files (x86)\Steam\steamapps\common\Arma 3\arma3_x64.exe')
RPT_DIR = pathlib.Path.home() / 'AppData/Local/Arma 3'
_ping_only = args.ping_only
_native_hen = args.native_hen
_payload_file = pathlib.Path(args.payload_file) if args.payload_file else None
if not _ping_only and not _native_hen:
    ping = subprocess.run([sys.executable, __file__, '--ping-only'], check=False)
    if ping.returncode:
        raise RuntimeError('injection/RPT not working: PING was not confirmed; payload skipped')
if _native_hen:
    PAYLOAD = b''
elif _ping_only:
    PAYLOAD = b'diag_log "PING";\0'
elif _payload_file:
    source = _payload_file.read_bytes()
    PAYLOAD = source + (b'' if source.endswith(b'\0') else b'\0')
else:
    PAYLOAD = (
        'if (hasInterface && {!isNull player}) then {'
        'private _old=missionNamespace getVariable ["TUL_oneRabbit",objNull];'
        'if (isNull _old) then {'
        'private _r=createAgent ["Rabbit_F",player modelToWorld [0,5,0],[],0,"NONE"];'
        'missionNamespace setVariable ["TUL_oneRabbit",_r];'
        'diag_log format ["[TulipeniRabbit] created=%1 type=%2 netId=%3",!isNull _r,typeOf _r,netId _r];'
        'systemChat format ["TulipeniRabbit: %1",typeOf _r]'
        '} else {diag_log "[TulipeniRabbit] already_active"}'
        '};'
    ).encode('ascii') + b'\0'
if len(PAYLOAD) > 0x7e0: raise RuntimeError('payload too large')
if hashlib.sha256(EXE.read_bytes()).hexdigest() != '3046ad023cffafdf48e1acff4898ca0463295287efa3635665860c4a9683b8bc':
    raise RuntimeError('wrong game build')
if _native_hen:
    from native_hen_profile import load_payload, configure_payload, MAGIC, CREATE_AGENT_RVA
    blob, offset = load_payload()
else:
    blob = bytearray(pathlib.Path(__file__).with_name('compile_probe.bin').read_bytes())
    assert len(blob) == 3832
    offset = {'flag':304,'instruction_count':308,'captured_gs':312,'captured_source':320,
              'captured_context':328,'result_ptr':336,'compile_target':344,'original_target':352,
              'call_target':360,'code_value_vtable':368,'payload_size':1808,'payload':1816}
    struct.pack_into('<Q',blob,offset['payload_size'],len(PAYLOAD))
    blob[offset['payload']:offset['payload']+len(PAYLOAD)] = PAYLOAD

with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r'SYSTEM\CurrentControlSet\Control\Session Manager\Memory Management\PrefetchParameters') as reg:
    boot, _ = winreg.QueryValueEx(reg, 'BootId')
key = (boot ^ 0x8F2A9C4B) & 0xffffffff
key ^= (key << 13) & 0xffffffff; key ^= key >> 17; key ^= (key << 5) & 0xffffffff; key &= 0xffffffff
if not key: key = 0xa5a5a5a5
k = c.WinDLL('kernel32',use_last_error=True)
k.CreateFileW.argtypes=(w.LPCWSTR,w.DWORD,w.DWORD,c.c_void_p,w.DWORD,w.DWORD,w.HANDLE);k.CreateFileW.restype=w.HANDLE
k.DeviceIoControl.argtypes=(w.HANDLE,w.DWORD,c.c_void_p,w.DWORD,c.c_void_p,w.DWORD,c.POINTER(w.DWORD),c.c_void_p);k.DeviceIoControl.restype=w.BOOL
k.OpenProcess.argtypes=(w.DWORD,w.BOOL,w.DWORD);k.OpenProcess.restype=w.HANDLE
k.WaitForSingleObject.argtypes=(w.HANDLE,w.DWORD);k.WaitForSingleObject.restype=w.DWORD
class PROCESSENTRY32W(c.Structure):
    _fields_=[('dwSize',w.DWORD),('cntUsage',w.DWORD),('th32ProcessID',w.DWORD),('th32DefaultHeapID',c.c_size_t),('th32ModuleID',w.DWORD),('cntThreads',w.DWORD),('th32ParentProcessID',w.DWORD),('pcPriClassBase',c.c_long),('dwFlags',w.DWORD),('szExeFile',w.WCHAR*260)]
class MBI(c.Structure):
    _fields_=[('BaseAddress',c.c_void_p),('AllocationBase',c.c_void_p),('AllocationProtect',w.DWORD),('PartitionId',w.WORD),('RegionSize',c.c_size_t),('State',w.DWORD),('Protect',w.DWORD),('Type',w.DWORD)]
k.CreateToolhelp32Snapshot.argtypes=(w.DWORD,w.DWORD);k.CreateToolhelp32Snapshot.restype=w.HANDLE
k.Process32FirstW.argtypes=(w.HANDLE,c.POINTER(PROCESSENTRY32W));k.Process32FirstW.restype=w.BOOL
k.Process32NextW.argtypes=k.Process32FirstW.argtypes;k.Process32NextW.restype=w.BOOL
k.VirtualQueryEx.argtypes=(w.HANDLE,c.c_void_p,c.POINTER(MBI),c.c_size_t);k.VirtualQueryEx.restype=c.c_size_t
k.VirtualAllocEx.argtypes=(w.HANDLE,c.c_void_p,c.c_size_t,w.DWORD,w.DWORD);k.VirtualAllocEx.restype=c.c_void_p
k.VirtualProtectEx.argtypes=(w.HANDLE,c.c_void_p,c.c_size_t,w.DWORD,c.POINTER(w.DWORD));k.VirtualProtectEx.restype=w.BOOL
k.FlushInstructionCache.argtypes=(w.HANDLE,c.c_void_p,c.c_size_t);k.FlushInstructionCache.restype=w.BOOL
snapshot=k.CreateToolhelp32Snapshot(2,0)
if snapshot==w.HANDLE(-1).value:raise OSError(c.get_last_error(),'process snapshot')
entry=PROCESSENTRY32W();entry.dwSize=c.sizeof(entry);pids=[]
ok=k.Process32FirstW(snapshot,c.byref(entry))
while ok:
    if entry.szExeFile.lower()=='arma3_x64.exe':pids.append(entry.th32ProcessID)
    ok=k.Process32NextW(snapshot,c.byref(entry))
k.CloseHandle(snapshot)
if len(pids)!=1:raise RuntimeError(f'expected one arma3_x64.exe process, found {len(pids)}')
PID=pids[0]
h=k.CreateFileW(r'\\.\AbiComm',0x80000000,3,None,3,0,None)
process=k.OpenProcess(0x100400 if _native_hen else 0x100408,False,PID)
if h==w.HANDLE(-1).value or not process: raise OSError(c.get_last_error(),'open')
cmd=c.create_string_buffer(struct.pack('<IIQQ',key,PID,0,0));base_out=c.create_string_buffer(8);ret=w.DWORD()
if not k.DeviceIoControl(h,0x222008,cmd,24,base_out,8,c.byref(ret),None) or ret.value!=8:
    raise OSError(c.get_last_error(),'AbiComm get base')
BASE=struct.unpack('<Q',base_out.raw)[0];ORIGINAL=BASE+0x2e4e80
if not _native_hen:
    for field,value in [('compile_target',BASE+0x2ee2c0),('original_target',ORIGINAL),('call_target',ORIGINAL),('code_value_vtable',BASE+0x1a901d8)]:
        struct.pack_into('<Q',blob,offset[field],value)
def read(address,size):
    cmd=c.create_string_buffer(struct.pack('<IIQQ',key,PID,address,size));out=c.create_string_buffer(size);ret=w.DWORD()
    if not k.DeviceIoControl(h,0x222004,cmd,24,out,size,c.byref(ret),None) or ret.value!=size:
        raise OSError(c.get_last_error(),f'AbiComm read {address:#x}')
    return out.raw
def write(address,data,expected):
    if read(address,len(data))!=expected: raise RuntimeError(f'expected bytes changed at {address:#x}')
    payload=struct.pack('<IIQQ',key,PID,address,len(data))+data
    inp=c.create_string_buffer(payload);ret=w.DWORD()
    last_error = None
    for attempt in range(1 if _native_hen else 5):
        old_protect=w.DWORD()
        protected=False
        try:
            if attempt:
                if not k.VirtualProtectEx(process,c.c_void_p(address),len(data),0x40,c.byref(old_protect)):
                    raise OSError(c.get_last_error(),f'VirtualProtectEx {address:#x}')
                protected=True
            if not k.DeviceIoControl(h,0x222010,inp,len(payload),None,0,c.byref(ret),None):
                raise OSError(c.get_last_error(),f'AbiComm write {address:#x}')
            if not k.FlushInstructionCache(process,c.c_void_p(address),len(data)):
                raise OSError(c.get_last_error(),f'FlushInstructionCache {address:#x}')
            actual=read(address,len(data))
            if actual==data:
                return
            mismatch=next((i for i,(a,b) in enumerate(zip(actual,data)) if a!=b), None)
            last_error=RuntimeError(f'read-back mismatch at {address:#x}+{mismatch:#x}: {actual!r} != {data!r}')
        except (OSError, RuntimeError) as exc:
            last_error=exc
        finally:
            if protected:
                discarded=w.DWORD()
                if not k.VirtualProtectEx(process,c.c_void_p(address),len(data),old_protect.value,c.byref(discarded)):
                    raise OSError(c.get_last_error(),f'restore protection {address:#x}')
    raise RuntimeError(f'write failed after 5 attempts at {address:#x}: {last_error}')

if _native_hen:
    def pointer(address):
        value = struct.unpack('<Q', read(address, 8))[0]
        if not 0x10000 <= value <= 0x7ffffffeffff:
            raise RuntimeError(f'Native hen: invalid pointer at {address:#x}; open an active mission')
        return value
    def refresh_native_position():
        world = pointer(BASE + 0x22116a8)
        actor_reference = pointer(world + 0x2d80)
        actor = pointer(actor_reference + 8)
        visual_state = pointer(actor + 0xd0)
        x, height, z = struct.unpack('<3f', read(visual_state + 0x2c, 12))
        position = (x + 3.0, z + 3.0, 0.0)
        configure_payload(blob, offset, BASE, ORIGINAL, position, args.hen_batch)
        print(f'NATIVE_HEN preflight actor={actor:#x} position={position} callback={BASE + CREATE_AGENT_RVA:#x}', flush=True)
        return position
    native_position = refresh_native_position()
    allocator = pointer(BASE + 0x20880c8)
    pointer(allocator)
    if args.native_hen_check:
        expected = b'\x40\x53\x48\x83\xec\x20'
        actual = read(BASE + CREATE_AGENT_RVA, len(expected))
        if actual != expected:
            raise RuntimeError(f'native createAgent callback mismatch: {actual.hex()}')
        if read(ORIGINAL, 5) != b'\x48\x89\x5c\x24\x08':
            raise RuntimeError('call handler prologue mismatch')
        k.CloseHandle(h)
        k.CloseHandle(process)
        print('NATIVE_HEN check=ok no_object_created', flush=True)
        sys.exit(0)

    if read(BASE + CREATE_AGENT_RVA, 6) != b'\x40\x53\x48\x83\xec\x20':
        raise RuntimeError('native createAgent callback prologue mismatch')
    root = pathlib.Path(__file__).resolve().parent.parent
    client = next((path for path in (root / 'ScalpelNativeDriver.exe',
                                    root / 'ScalpelAssist.exe',
                                    root / 'bin/x64/speed1000/ScalpelAssist.exe') if path.is_file()), None)
    if client is None:
        raise RuntimeError('Native hen: ScalpelAssist.exe is missing')
    allocation = subprocess.run([str(client), '--native-hen-alloc', str(PID), f'{BASE:x}'],
                                check=False, capture_output=True, text=True, timeout=20)
    if allocation.returncode:
        raise RuntimeError('Native hen driver allocation failed: ' +
                           (allocation.stderr.strip() or allocation.stdout.strip()))
    match = re.fullmatch(r'NATIVE_HEN_CAVE=0x([0-9a-fA-F]+)', allocation.stdout.strip())
    if not match:
        raise RuntimeError('Native hen driver returned an invalid allocation receipt')
    CAVE = int(match.group(1), 16)
    if read(CAVE, len(blob)) != bytes(len(blob)):
        raise RuntimeError('Native hen driver page is not empty')
    refresh_native_position()
    write(CAVE, bytes(blob), bytes(len(blob)))
    run = subprocess.run([str(client), '--native-hen-run', str(PID), f'{BASE:x}', f'{CAVE:x}',
                          f'{offset["driver_entry"]:x}', f'{offset["driver_hook"]:x}',
                          f'{offset["driver_state"]:x}'],
                         check=False, capture_output=True, text=True, timeout=20)
    print(run.stdout.strip(), flush=True)
    if run.returncode:
        raise RuntimeError('Native hen driver hook failed: ' + run.stderr.strip())
    flag = 0
    hook_status = 0
    for _ in range(300):
        flag = struct.unpack('<i', read(CAVE + offset['flag'], 4))[0]
        hook_status = struct.unpack('<i', read(CAVE + offset['driver_state'] + 44, 4))[0]
        if flag in (2, 3, 4, 5) or hook_status in (2, 3):
            break
        time.sleep(0.1)
    if flag != 2:
        cleanup = subprocess.run([str(client), '--native-hen-cleanup', str(PID),
                                  f'{BASE:x}', f'{CAVE:x}', f'{offset["driver_cleanup"]:x}'],
                                 check=False, capture_output=True, text=True, timeout=20)
        print(cleanup.stdout.strip(), flush=True)
        if cleanup.returncode:
            print('NATIVE_HEN cleanup failed: ' + cleanup.stderr.strip(), file=sys.stderr)
    entity = struct.unpack('<Q', read(CAVE + offset['entity'], 8))[0]
    calls = struct.unpack('<i', read(CAVE + offset['calls'], 4))[0]
    stage = struct.unpack('<i', read(CAVE + offset['instruction_count'], 4))[0]
    hook_hits, context_rejections = struct.unpack('<II', read(CAVE + offset['hook_hits'], 8))
    print(f'NATIVE_HEN status={flag} entity={entity:#x} calls={calls} stage={stage} '
          f'hook_hits={hook_hits} context_rejections={context_rejections} '
          f'hook_status={hook_status}', flush=True)
    k.CloseHandle(h)
    k.CloseHandle(process)
    sys.exit(0 if flag == 2 and entity and calls == args.hen_batch and stage == 6 else 1)

def regions():
    address=0;mbi=MBI()
    while k.VirtualQueryEx(process,c.c_void_p(address),c.byref(mbi),c.sizeof(mbi)):
        start=int(mbi.BaseAddress or 0);end=start+int(mbi.RegionSize)
        if end<=address:break
        if mbi.State==0x1000 and not (mbi.Protect&0x100):yield start,end,mbi.Protect&0xff,mbi.Type
        address=end

needle=struct.pack('<Q',ORIGINAL);matches=[]
for start,end,protect,kind in regions():
    if protect not in (0x04,0x08,0x40,0x80):continue
    tail=b''
    for cursor in range(start,end,65536):
        size=min(65536,end-cursor)
        try:data=read(cursor,size)
        except OSError:tail=b'';continue
        chunk=tail+data;pos=0
        while (pos:=chunk.find(needle,pos))>=0:
            found=cursor-len(tail)+pos
            if found%8==0 and kind==0x20000:matches.append(found)
            pos+=8
        tail=data[-7:]
def is_probe_scratch(address):
    # Previous dedicated pages retain two copies of ORIGINAL at +0x160/+0x168.
    # Check the page's actual payload prologue before excluding either match.
    try:
        if read(address - 8, 8) in (b'NHENv1\0\0', b'NHENv2\0\0'): return True
    except OSError:
        return False
    page=address & ~0xfff
    if address-page not in (0x160,0x168):return False
    try:return read(page,16)==pathlib.Path(__file__).with_name('compile_probe.bin').read_bytes()[:16]
    except OSError:return False
pe_header=read(BASE,0x1000)
if pe_header[:2]!=b'MZ':raise RuntimeError('module PE header missing')
pe_offset=struct.unpack_from('<I',pe_header,0x3c)[0]
if pe_offset+0x54>len(pe_header) or pe_header[pe_offset:pe_offset+4]!=b'PE\0\0':
    raise RuntimeError('module PE signature missing')
image_size=struct.unpack_from('<I',pe_header,pe_offset+0x50)[0]
if not 0x100000<=image_size<=0x40000000:raise RuntimeError(f'invalid image size {image_size:#x}')
def executable_page(address):
    mbi=MBI()
    if not k.VirtualQueryEx(process,c.c_void_p(address),c.byref(mbi),c.sizeof(mbi)):
        return False
    return mbi.State==0x1000 and (mbi.Protect&0xff) in (0x10,0x20,0x40,0x80)
DESCRIPTORS,diagnostics=select_descriptors(matches,lambda address:read(address,8),
    executable_page,BASE,image_size,ORIGINAL,is_probe_scratch)
if _native_hen:
    # Runtime command copies can follow the two original descriptors in memory.
    # Include only candidates with the pinned command vtable and unary arity.
    expected_header = struct.pack('<QQ', BASE + 0x1ab3ab0, 1)
    native_descriptors = []
    for item in diagnostics:
        if not item['valid']:
            continue
        try:
            if read(item['address'] - 16, 16) != expected_header:
                item['valid'] = False
                item['reason'] = 'native command header mismatch'
                continue
            native_descriptors.append(item['address'])
        except OSError as exc:
            item['valid'] = False
            item['reason'] = 'native command header unreadable: ' + str(exc)
    if not native_descriptors:
        raise RuntimeError('No native command descriptors passed the structure check')
    DESCRIPTORS = tuple(sorted(native_descriptors))
for item in diagnostics:
    print(f"candidate address={item['address']:#x} value={item['value']} "
          f"in_image={item['in_image']} offset={item['offset']} aligned={item['aligned']} "
          f"executable={item['executable']} valid={item['valid']} reason={item['reason']}")
if len([item for item in diagnostics if item['valid']])>2:
    extra_descriptors = [item['address'] for item in diagnostics
                         if item['valid'] and item['address'] not in DESCRIPTORS]
    if extra_descriptors:
        print('extra valid descriptors:',*[hex(address) for address in extra_descriptors])
    for item in diagnostics:
        if item['valid']:
            try:print(f"candidate context {item['address']:#x}: {read(item['address']-32,80).hex(' ')}")
            except OSError as exc:print(f"candidate context {item['address']:#x}: {exc}")
CAVE=0 if _native_hen else int(k.VirtualAllocEx(process,None,0x1000,0x3000,0x40) or 0)
if _native_hen:
    root = pathlib.Path(__file__).resolve().parent.parent
    client = next((path for path in (root / 'ScalpelNativeDriver.exe',
                                    root / 'ScalpelAssist.exe',
                                    root / 'bin/x64/speed1000/ScalpelAssist.exe') if path.is_file()), None)
    if client is None:
        raise RuntimeError('Native hen: ScalpelAssist.exe is missing')
    allocation = subprocess.run([str(client), '--native-hen-alloc', str(PID), f'{BASE:x}'],
                                check=False, capture_output=True, text=True, timeout=20)
    if allocation.returncode:
        raise RuntimeError('Native hen driver allocation failed: ' +
                           (allocation.stderr.strip() or allocation.stdout.strip()))
    match = re.fullmatch(r'NATIVE_HEN_CAVE=0x([0-9a-fA-F]+)', allocation.stdout.strip())
    if not match:
        raise RuntimeError('Native hen driver returned an invalid allocation receipt')
    CAVE = int(match.group(1), 16)
if not CAVE:
    alloc_error=c.get_last_error()
    cmd=c.create_string_buffer(struct.pack('<IIQQ',key,PID,0,0x1000))
    alloc_out=c.create_string_buffer(8)
    ret=w.DWORD()
    if not k.DeviceIoControl(h,0x222014,cmd,24,alloc_out,8,c.byref(ret),None) or ret.value!=8:
        raise OSError(c.get_last_error(),
            f'dedicated probe page unavailable (VirtualAllocEx Win32={alloc_error}; AbiComm allocation requires updated driver)')
    CAVE=struct.unpack('<Q',alloc_out.raw)[0]
    if CAVE < 0x10000 or CAVE > 0x7ffffffeffff or CAVE % 0x1000:
        raise RuntimeError(f'AbiComm returned invalid allocation address {CAVE:#x}')
rpts=list(RPT_DIR.glob('*.rpt'))
RPT=max(rpts,key=lambda p:p.stat().st_mtime) if rpts else None
if RPT is None and not _native_hen: raise RuntimeError(f'injection/RPT not working: no RPT in {RPT_DIR}')
print(f'pid={PID} base={BASE:#x} descriptors={[hex(x) for x in DESCRIPTORS]} cave={CAVE:#x}')
old_cave=read(CAVE,len(blob))
old_ptrs=[read(address,8) for address in DESCRIPTORS]
if old_cave!=bytes(len(blob)):raise RuntimeError('dedicated probe page is not empty')
if any(value!=struct.pack('<Q',ORIGINAL) for value in old_ptrs):raise RuntimeError('descriptor mismatch')
if _native_hen:
    if read(BASE + CREATE_AGENT_RVA, 6) != b'\x40\x53\x48\x83\xec\x20':
        raise RuntimeError('native createAgent callback prologue mismatch')
elif read(BASE+0x2ee2c0,5)!=b'\x48\x89\x5c\x24\x18':raise RuntimeError('compiler prologue mismatch')
if read(BASE+0x2e4e80,5)!=b'\x48\x89\x5c\x24\x08':raise RuntimeError('call handler prologue mismatch')
if not _native_hen:
    with RPT.open('r', encoding='utf-8', errors='replace') as rpt:
        rpt.seek(0, 2)
        rpt_start = rpt.tell()
patched=[]
flag=0
instruction_count=0
rollback_errors=[]
entry_point = CAVE + offset.get('entry', 0)
try:
    if _native_hen: refresh_native_position()
    write(CAVE,bytes(blob),old_cave)
    for address,old in zip(DESCRIPTORS,old_ptrs):
        patched.append((address,old))
        write(address,struct.pack('<Q',entry_point),old)
    for _ in range(300):
        try:flag=struct.unpack('<I',read(CAVE+offset['flag'],4))[0]
        except OSError:break
        if (_native_hen and flag in (2, 3, 4, 5)) or flag==2 or k.WaitForSingleObject(process,0)!=0x102: break
        time.sleep(0.1)
    try:
        instruction_count=struct.unpack('<I',read(CAVE+offset['instruction_count'],4))[0]
        metric = 'stage' if _native_hen else 'instructions'
        print(f'flag={flag} {metric}={instruction_count} '
              f'gs={struct.unpack("<Q",read(CAVE+offset["captured_gs"],8))[0]:#x}')
    except OSError:print(f'flag={flag} scratch no longer readable')
finally:
    if _native_hen:
        try: write(CAVE + offset['cancelled'], struct.pack('<i', 1), bytes(4))
        except (OSError, RuntimeError) as exc: print(f'NATIVE_HEN cancellation state unavailable: {exc}', file=sys.stderr)
    for address,old in reversed(patched):
        try:
            if read(address,8)==struct.pack('<Q',entry_point):write(address,old,struct.pack('<Q',entry_point))
        except Exception as exc:
            rollback_errors.append(str(exc))
            print(f'ROLLBACK ERROR {address:#x}: {exc}',file=sys.stderr)
    print('descriptor pointers restored')

if _native_hen:
    try:
        flag = struct.unpack('<i', read(CAVE + offset['flag'], 4))[0]
        entity = struct.unpack('<Q', read(CAVE + offset['entity'], 8))[0]
        calls = struct.unpack('<i', read(CAVE + offset['calls'], 4))[0]
        stage = struct.unpack('<i', read(CAVE + offset['instruction_count'], 4))[0]
        hook_hits, context_rejections = struct.unpack('<II', read(CAVE + offset['hook_hits'], 8))
        last_game_state = struct.unpack('<Q', read(CAVE + offset['last_game_state'], 8))[0]
        status = {0: 'timeout_waiting_for_engine', 1: 'callback_still_running', 2: 'created',
                  3: 'engine_returned_null', 4: 'argument_allocation_failed', 5: 'cancelled_or_no_context'}.get(flag, 'unknown')
        if flag == 0 and hook_hits:
            status = 'timeout_waiting_for_context'
        print(f'NATIVE_HEN status={status} entity={entity:#x} calls={calls} stage={stage} '
              f'hook_hits={hook_hits} context_rejections={context_rejections} last_gs={last_game_state:#x}', flush=True)
        success = flag == 2 and entity != 0 and calls == 1 and stage == 6 and not rollback_errors
    finally:
        k.CloseHandle(h)
        k.CloseHandle(process)
    # Keep the hook code page mapped until process exit for in-flight callers.
    sys.exit(0 if success else 1)

expected_rpt_marker = (re.compile(r'PROBE_MARKER_OK probe_\d+(\.\d+)?')
                       if _payload_file and _payload_file.name == 'probe_marker.sqf' else None)
pattern = re.compile(r'\bPING\b') if _ping_only else (
    re.compile(re.escape(args.expect_receipt)) if args.expect_receipt else expected_rpt_marker)
observed_rpt_marker = False
recent_lines = deque(maxlen=30)
with RPT.open('r', encoding='utf-8', errors='replace') as rpt:
    rpt.seek(rpt_start)
    deadline=time.monotonic()+30
    while time.monotonic()<deadline:
        for line in rpt:
            line = line.rstrip('\r\n')
            recent_lines.append(line)
            if pattern and re.search(pattern, line):
                print('RPT:', line)
                observed_rpt_marker = True
                break
        if observed_rpt_marker or k.WaitForSingleObject(process,0)!=0x102: break
        time.sleep(0.5)
if pattern and not observed_rpt_marker:
    with RPT.open('r', encoding='utf-8', errors='replace') as rpt:
        last_lines = deque((line.rstrip('\r\n') for line in rpt), maxlen=30)
    print('RPT last 30 lines:', *last_lines, sep='\n', file=sys.stderr)
    if _ping_only and flag==2 and instruction_count>0:
        print('PING alternate evidence: completed probe flag and instruction count')
        observed_rpt_marker=True

# The engine retains references into source_header at CAVE+0x708.
# Keep this allocation until the target process exits.

k.CloseHandle(h);k.CloseHandle(process)
if pattern and not observed_rpt_marker:
    raise RuntimeError('injection/RPT not working: PING missing' if _ping_only else
                       'probe marker was not confirmed in the client RPT')
