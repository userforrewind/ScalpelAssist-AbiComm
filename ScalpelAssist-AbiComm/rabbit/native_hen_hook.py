"""Dispatch the pinned native CreateAgent callback on Arma's window thread."""

import ctypes as c
from ctypes import wintypes as w
import pathlib
import struct
import time


class NativeHenState(c.Structure):
    _fields_ = [
        ('image_base', c.c_uint64), ('flag', c.c_int32), ('stage', c.c_int32),
        ('game_state', c.c_uint64), ('entity', c.c_uint64),
        ('position', c.c_float * 3), ('reserved', c.c_uint32),
        ('magic', c.c_char * 8), ('original_target', c.c_uint64),
        ('class_name', c.c_char * 16), ('placement_mode', c.c_char * 8),
        ('calls', c.c_int32), ('cancelled', c.c_int32),
        ('hook_hits', c.c_int32), ('context_rejections', c.c_int32),
        ('last_game_state', c.c_uint64),
    ]


assert c.sizeof(NativeHenState) == 112


def run(pid, base, position, read):
    user32 = c.WinDLL('user32', use_last_error=True)
    kernel32 = c.WinDLL('kernel32', use_last_error=True)
    windows = []
    enum_proc = c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
    user32.GetWindowThreadProcessId.argtypes = (w.HWND, c.POINTER(w.DWORD))
    user32.GetWindowThreadProcessId.restype = w.DWORD
    user32.IsWindowVisible.argtypes = (w.HWND,)
    user32.IsWindowVisible.restype = w.BOOL
    user32.GetWindowTextW.argtypes = (w.HWND, w.LPWSTR, c.c_int)
    user32.GetWindowTextW.restype = c.c_int
    user32.EnumWindows.argtypes = (enum_proc, w.LPARAM)
    user32.EnumWindows.restype = w.BOOL

    @enum_proc
    def collect(hwnd, _):
        owner = w.DWORD()
        thread = user32.GetWindowThreadProcessId(hwnd, c.byref(owner))
        if owner.value == pid and thread and user32.IsWindowVisible(hwnd):
            windows.append((hwnd, thread))
        return True

    if not user32.EnumWindows(collect, 0) or not windows:
        raise RuntimeError('Native hen: no visible Arma window or message thread')

    game_state = struct.unpack('<Q', read(base + 0x208c080, 8))[0]
    if not game_state or not struct.unpack('<Q', read(game_state + 0x298, 8))[0]:
        raise RuntimeError('Native hen: script context unavailable')

    state = NativeHenState()
    state.image_base = base
    state.position[:] = position
    state.magic = b'NHENv2\0\0'
    state.class_name = b'Hen_random_F'
    state.placement_mode = b'NONE'

    name = f'Local\\ScalpelNativeHen_{pid}'
    kernel32.CreateFileMappingW.argtypes = (w.HANDLE, c.c_void_p, w.DWORD, w.DWORD, w.DWORD, w.LPCWSTR)
    kernel32.CreateFileMappingW.restype = w.HANDLE
    kernel32.MapViewOfFile.argtypes = (w.HANDLE, w.DWORD, w.DWORD, w.DWORD, c.c_size_t)
    kernel32.MapViewOfFile.restype = c.c_void_p
    kernel32.UnmapViewOfFile.argtypes = (c.c_void_p,)
    kernel32.UnmapViewOfFile.restype = w.BOOL
    kernel32.CloseHandle.argtypes = (w.HANDLE,)
    kernel32.CloseHandle.restype = w.BOOL
    mapping = kernel32.CreateFileMappingW(w.HANDLE(-1), None, 0x04, 0, c.sizeof(state), name)
    if not mapping:
        raise OSError(c.get_last_error(), 'CreateFileMappingW')
    if c.get_last_error() == 183:
        kernel32.CloseHandle(mapping)
        raise RuntimeError('Native hen: another attempt is active for this process')
    view = kernel32.MapViewOfFile(mapping, 0x000f001f, 0, 0, c.sizeof(state))
    if not view:
        kernel32.CloseHandle(mapping)
        raise OSError(c.get_last_error(), 'MapViewOfFile')

    hook = None
    sent_hook = None
    module = None
    try:
        c.memmove(view, c.byref(state), c.sizeof(state))
        dll = pathlib.Path(__file__).with_name('native_hen_hook.dll')
        if not dll.is_file():
            raise RuntimeError(f'Native hen hook DLL is missing: run build_native_hen.cmd ({dll})')
        module = c.WinDLL(str(dll), use_last_error=True)
        user32.SetWindowsHookExW.argtypes = (c.c_int, c.c_void_p, w.HINSTANCE, w.DWORD)
        user32.SetWindowsHookExW.restype = w.HHOOK
        user32.PostMessageW.argtypes = (w.HWND, w.UINT, w.WPARAM, w.LPARAM)
        user32.PostMessageW.restype = w.BOOL
        user32.SendMessageTimeoutW.argtypes = (w.HWND, w.UINT, w.WPARAM, w.LPARAM,
                                              w.UINT, w.UINT, c.POINTER(c.c_size_t))
        user32.SendMessageTimeoutW.restype = c.c_size_t
        user32.UnhookWindowsHookEx.argtypes = (w.HHOOK,)
        user32.UnhookWindowsHookEx.restype = w.BOOL
        hook = user32.SetWindowsHookExW(3, c.cast(module.NativeHenHook, c.c_void_p),
                                      w.HINSTANCE(module._handle), windows[0][1])
        if not hook:
            raise OSError(c.get_last_error(), 'SetWindowsHookExW')
        deadline = time.monotonic() + 30
        fallback_at = time.monotonic() + 2
        while time.monotonic() < deadline:
            if not user32.PostMessageW(windows[0][0], 0, 0, 0):
                raise OSError(c.get_last_error(), 'PostMessageW')
            if sent_hook:
                message_result = c.c_size_t()
                user32.SendMessageTimeoutW(windows[0][0], 0, 0, 0, 2, 500,
                                           c.byref(message_result))
            time.sleep(0.1)
            current = NativeHenState.from_buffer_copy(c.string_at(view, c.sizeof(state)))
            if current.flag in (2, 3, 4, 5):
                break
            if not sent_hook and current.hook_hits == 0 and time.monotonic() >= fallback_at:
                sent_hook = user32.SetWindowsHookExW(4, c.cast(module.NativeHenHook, c.c_void_p),
                                                    w.HINSTANCE(module._handle), windows[0][1])
                if not sent_hook:
                    raise OSError(c.get_last_error(), 'SetWindowsHookExW call-window fallback')
        else:
            current = NativeHenState.from_buffer_copy(c.string_at(view, c.sizeof(state)))
        if current.flag == 0 and current.hook_hits == 0:
            title = c.create_unicode_buffer(512)
            user32.GetWindowTextW(windows[0][0], title, len(title))
            launch_note = ' battleye_active=True' if '-beservice' in title.value.lower() else ''
            print(f'NATIVE_HEN reason=hook_not_delivered{launch_note}', flush=True)
        class_name = None
        if current.flag == 2 and current.entity:
            entity_type = struct.unpack('<Q', read(current.entity + 0x170, 8))[0]
            name_header = struct.unpack('<Q', read(entity_type + 0x68, 8))[0]
            name_length = struct.unpack('<I', read(name_header + 8, 4))[0]
            if 0 < name_length <= 64:
                class_name = read(name_header + 0x10, name_length).rstrip(b'\0').decode('ascii', errors='replace')
        print(f'NATIVE_HEN status={current.flag} entity={current.entity:#x} calls={current.calls} '
              f'stage={current.stage} hook_hits={current.hook_hits} '
              f'context_rejections={current.context_rejections} last_gs={current.last_game_state:#x} '
              f'class={class_name}', flush=True)
        return int(current.flag != 2 or not current.entity or current.calls != 1 or
                   current.stage != 6 or class_name != 'Hen_random_F')
    finally:
        c.c_int32.from_address(view + NativeHenState.cancelled.offset).value = 1
        if hook and not user32.UnhookWindowsHookEx(hook):
            print(f'NATIVE_HEN UnhookWindowsHookEx failed: {c.get_last_error()}', flush=True)
        if sent_hook and not user32.UnhookWindowsHookEx(sent_hook):
            print(f'NATIVE_HEN fallback unhook failed: {c.get_last_error()}', flush=True)
        kernel32.UnmapViewOfFile(view)
        kernel32.CloseHandle(mapping)
