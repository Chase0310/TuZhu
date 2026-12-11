"""Win32 interop for the desktop-isolated Release integration tests."""

import ctypes as C
from ctypes import wintypes as W


def bind(library, name, restype, *argtypes):
    function = getattr(library, name)
    function.restype = restype
    function.argtypes = argtypes
    return function


USER = C.WinDLL("user32", use_last_error=True)
KERNEL = C.WinDLL("kernel32", use_last_error=True)
GDI = C.WinDLL("gdi32", use_last_error=True)
HANDLE = W.HANDLE
UINT_PTR = C.c_size_t
LONG_PTR = C.c_ssize_t


class STARTUPINFO(C.Structure):
    _fields_ = [
        ("cb", W.DWORD), ("lpReserved", W.LPWSTR), ("lpDesktop", W.LPWSTR),
        ("lpTitle", W.LPWSTR), ("dwX", W.DWORD), ("dwY", W.DWORD),
        ("dwXSize", W.DWORD), ("dwYSize", W.DWORD), ("dwXCountChars", W.DWORD),
        ("dwYCountChars", W.DWORD), ("dwFillAttribute", W.DWORD),
        ("dwFlags", W.DWORD), ("wShowWindow", W.WORD),
        ("cbReserved2", W.WORD), ("lpReserved2", C.c_void_p),
        ("hStdInput", HANDLE), ("hStdOutput", HANDLE), ("hStdError", HANDLE),
    ]


class PROCESS_INFORMATION(C.Structure):
    _fields_ = [
        ("hProcess", HANDLE), ("hThread", HANDLE),
        ("dwProcessId", W.DWORD), ("dwThreadId", W.DWORD),
    ]


class BITMAPINFOHEADER(C.Structure):
    _fields_ = [
        ("biSize", W.DWORD), ("biWidth", W.LONG), ("biHeight", W.LONG),
        ("biPlanes", W.WORD), ("biBitCount", W.WORD),
        ("biCompression", W.DWORD), ("biSizeImage", W.DWORD),
        ("biXPelsPerMeter", W.LONG), ("biYPelsPerMeter", W.LONG),
        ("biClrUsed", W.DWORD), ("biClrImportant", W.DWORD),
    ]


ENUMPROC = C.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)


GetProcessWindowStation = bind(USER, "GetProcessWindowStation", HANDLE)
GetThreadDesktop = bind(USER, "GetThreadDesktop", HANDLE, W.DWORD)
GetCurrentThreadId = bind(KERNEL, "GetCurrentThreadId", W.DWORD)
GetUserObjectInformation = bind(USER, "GetUserObjectInformationW", W.BOOL, HANDLE, C.c_int, C.c_void_p, W.DWORD, C.POINTER(W.DWORD))
CreateWindowStation = bind(USER, "CreateWindowStationW", HANDLE, W.LPCWSTR, W.DWORD, W.DWORD, C.c_void_p)
SetProcessWindowStation = bind(USER, "SetProcessWindowStation", W.BOOL, HANDLE)
CloseWindowStation = bind(USER, "CloseWindowStation", W.BOOL, HANDLE)
CreateDesktop = bind(USER, "CreateDesktopW", HANDLE, W.LPCWSTR, W.LPCWSTR, C.c_void_p, W.DWORD, W.DWORD, C.c_void_p)
SetThreadDesktop = bind(USER, "SetThreadDesktop", W.BOOL, HANDLE)
CloseDesktop = bind(USER, "CloseDesktop", W.BOOL, HANDLE)
GetSystemMetrics = bind(USER, "GetSystemMetrics", C.c_int, C.c_int)
GetDpiForSystem = bind(USER, "GetDpiForSystem", W.UINT)
SetProcessDpiAwarenessContext = bind(USER, "SetProcessDpiAwarenessContext", W.BOOL, HANDLE)
GetDC = bind(USER, "GetDC", HANDLE, W.HWND)
ReleaseDC = bind(USER, "ReleaseDC", C.c_int, W.HWND, HANDLE)
CreateCompatibleDC = bind(GDI, "CreateCompatibleDC", HANDLE, HANDLE)
CreateCompatibleBitmap = bind(GDI, "CreateCompatibleBitmap", HANDLE, HANDLE, C.c_int, C.c_int)
CreateDIBSection = bind(GDI, "CreateDIBSection", HANDLE, HANDLE, C.POINTER(BITMAPINFOHEADER), W.UINT, C.POINTER(C.c_void_p), HANDLE, W.DWORD)
GdiFlush = bind(GDI, "GdiFlush", W.BOOL)
CreateFont = bind(GDI, "CreateFontW", HANDLE, *([C.c_int] * 5), *([W.DWORD] * 8), W.LPCWSTR)
SelectObject = bind(GDI, "SelectObject", HANDLE, HANDLE, HANDLE)
DeleteObject = bind(GDI, "DeleteObject", W.BOOL, HANDLE)
DeleteDC = bind(GDI, "DeleteDC", W.BOOL, HANDLE)
BitBlt = bind(GDI, "BitBlt", W.BOOL, HANDLE, C.c_int, C.c_int, C.c_int, C.c_int, HANDLE, C.c_int, C.c_int, W.DWORD)
CreateSolidBrush = bind(GDI, "CreateSolidBrush", HANDLE, W.DWORD)
FillRect = bind(USER, "FillRect", C.c_int, HANDLE, C.POINTER(W.RECT), HANDLE)
SetTextColor = bind(GDI, "SetTextColor", W.DWORD, HANDLE, W.DWORD)
SetBkMode = bind(GDI, "SetBkMode", C.c_int, HANDLE, C.c_int)
DrawText = bind(USER, "DrawTextW", C.c_int, HANDLE, W.LPCWSTR, C.c_int, C.POINTER(W.RECT), W.UINT)
PeekMessage = bind(USER, "PeekMessageW", W.BOOL, C.POINTER(W.MSG), W.HWND, W.UINT, W.UINT, W.UINT)
TranslateMessage = bind(USER, "TranslateMessage", W.BOOL, C.POINTER(W.MSG))
DispatchMessage = bind(USER, "DispatchMessageW", LONG_PTR, C.POINTER(W.MSG))
GetClipboardSequenceNumber = bind(USER, "GetClipboardSequenceNumber", W.DWORD)
CreateProcess = bind(KERNEL, "CreateProcessW", W.BOOL, W.LPCWSTR, W.LPWSTR, C.c_void_p, C.c_void_p, W.BOOL, W.DWORD, C.c_void_p, W.LPCWSTR, C.POINTER(STARTUPINFO), C.POINTER(PROCESS_INFORMATION))
CloseHandle = bind(KERNEL, "CloseHandle", W.BOOL, HANDLE)
WaitForSingleObject = bind(KERNEL, "WaitForSingleObject", W.DWORD, HANDLE, W.DWORD)
TerminateProcess = bind(KERNEL, "TerminateProcess", W.BOOL, HANDLE, W.UINT)
GetExitCodeProcess = bind(KERNEL, "GetExitCodeProcess", W.BOOL, HANDLE, C.POINTER(W.DWORD))
GetWindowThreadProcessId = bind(USER, "GetWindowThreadProcessId", W.DWORD, W.HWND, C.POINTER(W.DWORD))
EnumDesktopWindows = bind(USER, "EnumDesktopWindows", W.BOOL, HANDLE, ENUMPROC, W.LPARAM)
EnumChildWindows = bind(USER, "EnumChildWindows", W.BOOL, W.HWND, ENUMPROC, W.LPARAM)
GetClassName = bind(USER, "GetClassNameW", C.c_int, W.HWND, W.LPWSTR, C.c_int)
GetDlgCtrlID = bind(USER, "GetDlgCtrlID", C.c_int, W.HWND)
GetWindowLong = bind(USER, "GetWindowLongPtrW", LONG_PTR, W.HWND, C.c_int)
GetProp = bind(USER, "GetPropW", HANDLE, W.HWND, W.LPCWSTR)
IsWindow = bind(USER, "IsWindow", W.BOOL, W.HWND)
IsWindowVisible = bind(USER, "IsWindowVisible", W.BOOL, W.HWND)
PostMessage = bind(USER, "PostMessageW", W.BOOL, W.HWND, W.UINT, W.WPARAM, W.LPARAM)
SendMessageTimeout = bind(USER, "SendMessageTimeoutW", LONG_PTR, W.HWND, W.UINT, W.WPARAM, W.LPARAM, W.UINT, W.UINT, C.POINTER(UINT_PTR))
RegisterHotKey = bind(USER, "RegisterHotKey", W.BOOL, W.HWND, C.c_int, W.UINT, W.UINT)
UnregisterHotKey = bind(USER, "UnregisterHotKey", W.BOOL, W.HWND, C.c_int)
AttachThreadInput = bind(USER, "AttachThreadInput", W.BOOL, W.DWORD, W.DWORD, W.BOOL)
GetKeyboardState = bind(USER, "GetKeyboardState", W.BOOL, C.POINTER(W.BYTE))
SetKeyboardState = bind(USER, "SetKeyboardState", W.BOOL, C.POINTER(W.BYTE))


def require(value, operation):
    if not value:
        raise OSError(f"{operation}: Win32 error {C.get_last_error()}")
    return value


def user_object_name(handle):
    buffer = C.create_unicode_buffer(260)
    require(GetUserObjectInformation(handle, 2, buffer, C.sizeof(buffer), None), "GetUserObjectInformationW")
    return buffer.value


def pump():
    message = W.MSG()
    while PeekMessage(C.byref(message), None, 0, 0, 1):
        TranslateMessage(C.byref(message))
        DispatchMessage(C.byref(message))
