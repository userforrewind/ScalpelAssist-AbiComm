"""Client for the NaCoreFilter shared channel used by the native hen path."""

import ctypes as c
from ctypes import wintypes as w
import time
import winreg


class Region(c.Structure):
    _pack_ = 1
    _fields_ = [('base', c.c_uint64), ('size', c.c_uint64),
                ('state', c.c_uint32), ('protect', c.c_uint32),
                ('type', c.c_uint32), ('pad', c.c_uint32)]


class Item(c.Structure):
    _pack_ = 1
    _fields_ = [('address', c.c_uint64), ('offset', c.c_uint32), ('size', c.c_uint32)]


class Shared(c.Structure):
    _pack_ = 1
    _fields_ = [('seq', c.c_long), ('seq_out', c.c_long),
                ('key', c.c_uint32), ('cmd', c.c_uint32),
                ('pid', c.c_uint32), ('size', c.c_uint32),
                ('address', c.c_uint64), ('protect', c.c_uint32),
                ('count', c.c_uint32), ('total', c.c_uint32),
                ('status', c.c_long), ('pad', c.c_uint32),
                ('region', Region), ('items', Item * 64),
                ('data', c.c_ubyte * 65536)]


class SharedDriver:
    def __init__(self, pid):
        self.pid = pid
        self.kernel = c.WinDLL('kernel32', use_last_error=True)
        self.kernel.OpenFileMappingW.argtypes = (w.DWORD, w.BOOL, w.LPCWSTR)
        self.kernel.OpenFileMappingW.restype = w.HANDLE
        self.kernel.MapViewOfFile.argtypes = (w.HANDLE, w.DWORD, w.DWORD, w.DWORD, c.c_size_t)
        self.kernel.MapViewOfFile.restype = c.c_void_p
        self.kernel.CreateMutexW.argtypes = (c.c_void_p, w.BOOL, w.LPCWSTR)
        self.kernel.CreateMutexW.restype = w.HANDLE
        self.kernel.OpenEventW.argtypes = (w.DWORD, w.BOOL, w.LPCWSTR)
        self.kernel.OpenEventW.restype = w.HANDLE
        self.kernel.WaitForSingleObject.argtypes = (w.HANDLE, w.DWORD)
        self.kernel.WaitForSingleObject.restype = w.DWORD
        self.kernel.ReleaseMutex.argtypes = (w.HANDLE,)
        self.kernel.ReleaseMutex.restype = w.BOOL
        self.kernel.SetEvent.argtypes = (w.HANDLE,)
        self.kernel.SetEvent.restype = w.BOOL
        self.kernel.UnmapViewOfFile.argtypes = (c.c_void_p,)
        self.kernel.CloseHandle.argtypes = (w.HANDLE,)
        with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r'SYSTEM\NaCoreFilter') as registry:
            self.key = winreg.QueryValueEx(registry, 'Key')[0]
            suffix = winreg.QueryValueEx(registry, 'Shm')[0]
        if not isinstance(self.key, int) or not self.key or len(suffix) != 8 or any(
                character not in '0123456789abcdefABCDEF' for character in suffix):
            raise RuntimeError('Invalid NaCoreFilter configuration')
        name = 'Global\\' + suffix
        self.mapping = self.kernel.OpenFileMappingW(0x0006, False, name)
        if not self.mapping:
            raise OSError(c.get_last_error(), 'Open NaCoreFilter mapping')
        self.view = None
        self.mutex = None
        self.event = None
        try:
            self.view = self.kernel.MapViewOfFile(self.mapping, 0x0006, 0, 0, c.sizeof(Shared))
            if not self.view:
                raise OSError(c.get_last_error(), 'Map NaCoreFilter mapping')
            self.shared = Shared.from_address(self.view)
            self.mutex = self.kernel.CreateMutexW(None, False, 'Global\\RobRunSharedMemClient')
            if not self.mutex:
                raise OSError(c.get_last_error(), 'NaCoreFilter client mutex')
            self.event = self.kernel.OpenEventW(0x0002, False, name + '_Req')
            if not self.event and c.get_last_error() != 2:
                raise OSError(c.get_last_error(), 'NaCoreFilter request event')
        except Exception:
            self.close()
            raise

    def close(self):
        for handle in (self.event, self.mutex):
            if handle:
                self.kernel.CloseHandle(handle)
        if self.view:
            self.kernel.UnmapViewOfFile(self.view)
        if self.mapping:
            self.kernel.CloseHandle(self.mapping)
        self.event = self.mutex = self.view = self.mapping = None

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()

    def send(self, command, address=0, size=0, protection=0, data=b''):
        lock = self.kernel.WaitForSingleObject(self.mutex, 15000)
        if lock not in (0, 0x80):
            raise RuntimeError('NaCoreFilter shared channel lock timed out')
        try:
            shared = self.shared
            if shared.seq != shared.seq_out:
                raise RuntimeError('NaCoreFilter shared channel is busy')
            shared.pid = self.pid
            shared.address = address
            shared.size = size
            shared.protect = protection
            if data:
                c.memmove(c.addressof(shared.data), data, len(data))
            shared.key = self.key
            shared.cmd = command
            shared.seq += 1
            target = shared.seq
            if self.event and not self.kernel.SetEvent(self.event):
                raise OSError(c.get_last_error(), 'NaCoreFilter request signal')
            deadline = time.monotonic() + (15 if command == 10 else 2)
            while shared.seq_out != target:
                if time.monotonic() >= deadline:
                    raise TimeoutError(f'NaCoreFilter command {command} timed out')
                self.kernel.SwitchToThread()
            if shared.status < 0:
                raise RuntimeError(f'NaCoreFilter command {command} NTSTATUS={shared.status}')
            return bytes(shared.data[:8 if command in (3, 7, 10) else size])
        finally:
            self.kernel.ReleaseMutex(self.mutex)

    def read(self, address, size):
        if not 0 < size <= 65536:
            raise ValueError('Invalid driver read size')
        return self.send(1, address, size)

    def write(self, address, data):
        if not 0 < len(data) <= 65536:
            raise ValueError('Invalid driver write size')
        self.send(2, address, len(data), data=data)
        if self.read(address, len(data)) != data:
            raise RuntimeError('NaCoreFilter write verification failed')

    def image_base(self):
        return int.from_bytes(self.send(3)[:8], 'little')

    def allocate(self, size, protection=0x40):
        return int.from_bytes(self.send(7, address=size, protection=protection)[:8], 'little')

    def execute(self, address):
        return int.from_bytes(self.send(10, address=address)[:4], 'little')

    def flush(self, address, size):
        self.send(12, address, size)

    def free(self, address):
        self.send(11, address)
