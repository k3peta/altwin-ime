#include <windows.h>
#include <shellapi.h>
#include <cstdint>

// UTF-8 input charset
#pragma execution_character_set("utf-8")

// Constants
const DWORD MARKER = 0x414C574A;
const wchar_t MUTEX_NAME[] = L"Local\\AltWinIME_Mutex";
const wchar_t CLASS_NAME[] = L"AltWinIMEWindow";
const UINT WM_NOTIFYICON = WM_APP + 1;
const UINT IDI_APP_ICON = 101;
const UINT ID_TRAY_ICON = 1;
const UINT ID_VALID = 2001;
const UINT ID_SWAP = 2003;
const UINT ID_TAP = 2004;
const UINT ID_STARTUP = 2005;
const UINT ID_LONGPRESS_STARTMENU = 2006;
const UINT ID_EXIT = 2002;

// How long the swapped Win key (physical Alt) must be held alone before
// release is treated as a "long press" rather than a plain tap.
const ULONGLONG LONG_PRESS_THRESHOLD_MS = 500;

const wchar_t REGISTRY_PATH[] = L"Software\\AltWinIME";
const wchar_t STARTUP_PATH[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t STARTUP_NAME[] = L"AltWinIME";

// Global state
HHOOK g_keyboardHook = nullptr;
HHOOK g_mouseHook = nullptr;
HWND g_hwnd = nullptr;
HANDLE g_mutex = nullptr;
HINSTANCE g_hInstance = nullptr;

// Settings (persisted in registry)
bool g_swapEnabled = true;   // default ON
bool g_tapEnabled = true;    // default ON
bool g_longPressStartMenuEnabled = false;  // default OFF
bool g_paused = false;

// State: left/right independent
struct KeyState {
    bool winDown = false;
    bool tapArmed = false;
};

KeyState g_state[2];  // 0=left, 1=right
bool g_altDown[2] = {false, false};  // physical Alt key pressed (0=left, 1=right)

// Long-press tracking for the physical Alt key (swapped-Win key)
bool g_altClean[2] = {false, false};        // no other key/mouse event since down
ULONGLONG g_altPressTime[2] = {0, 0};       // GetTickCount64() at down

// Registry utilities
DWORD readRegistryDword(HKEY root, const wchar_t* path, const wchar_t* name, DWORD defaultValue) {
    HKEY hKey = nullptr;
    DWORD result = defaultValue;

    if (RegOpenKeyExW(root, path, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD value = 0;
        DWORD size = sizeof(DWORD);
        if (RegQueryValueExW(hKey, name, nullptr, nullptr, (LPBYTE)&value, &size) == ERROR_SUCCESS) {
            result = value;
        }
        RegCloseKey(hKey);
    }

    return result;
}

void writeRegistryDword(HKEY root, const wchar_t* path, const wchar_t* name, DWORD value) {
    HKEY hKey = nullptr;

    // RegCreateKeyExW will open existing key or create new one
    if (RegCreateKeyExW(root, path, 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
        RegSetValueExW(hKey, name, 0, REG_DWORD, (const BYTE*)&value, sizeof(DWORD));
        RegCloseKey(hKey);
    }
}

// Get the full path of the current executable
bool getModulePathQuoted(wchar_t* buffer, size_t bufferSize) {
    wchar_t path[MAX_PATH];
    DWORD pathLen = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (pathLen == 0 || pathLen >= MAX_PATH) return false;

    // Quote the path
    if (bufferSize < pathLen + 3) return false;  // path + 2 quotes + null
    buffer[0] = L'"';
    wcscpy_s(buffer + 1, bufferSize - 1, path);
    wcscat_s(buffer, bufferSize, L"\"");
    return true;
}

bool isStartupRegistered() {
    HKEY hKey = nullptr;
    bool registered = false;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, STARTUP_PATH, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        wchar_t quotedPath[MAX_PATH + 2];
        wchar_t buffer[MAX_PATH + 2];
        DWORD size = sizeof(buffer);

        if (getModulePathQuoted(quotedPath, sizeof(quotedPath) / sizeof(wchar_t))) {
            if (RegQueryValueExW(hKey, STARTUP_NAME, nullptr, nullptr, (LPBYTE)buffer, &size) == ERROR_SUCCESS) {
                if (wcscmp(buffer, quotedPath) == 0) {
                    registered = true;
                }
            }
        }
        RegCloseKey(hKey);
    }

    return registered;
}

void setStartupRegistered(bool enable) {
    HKEY hKey = nullptr;

    if (RegCreateKeyExW(HKEY_CURRENT_USER, STARTUP_PATH, 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
        if (enable) {
            wchar_t quotedPath[MAX_PATH + 2];
            if (getModulePathQuoted(quotedPath, sizeof(quotedPath) / sizeof(wchar_t))) {
                RegSetValueExW(hKey, STARTUP_NAME, 0, REG_SZ, (const BYTE*)quotedPath,
                              (wcslen(quotedPath) + 1) * sizeof(wchar_t));
            }
        } else {
            RegDeleteValueW(hKey, STARTUP_NAME);
        }
        RegCloseKey(hKey);
    }
}

void loadSettings() {
    g_swapEnabled = (readRegistryDword(HKEY_CURRENT_USER, REGISTRY_PATH, L"SwapEnabled", 1) != 0);
    g_tapEnabled = (readRegistryDword(HKEY_CURRENT_USER, REGISTRY_PATH, L"TapEnabled", 1) != 0);
    g_longPressStartMenuEnabled = (readRegistryDword(HKEY_CURRENT_USER, REGISTRY_PATH, L"LongPressStartMenu", 0) != 0);
}

void saveSetting(const wchar_t* name, bool value) {
    writeRegistryDword(HKEY_CURRENT_USER, REGISTRY_PATH, name, value ? 1 : 0);
}

// VK to side: 0x5B=LWin, 0x5C=RWin
inline int vkToSide(DWORD vk) {
    return (vk == 0x5B) ? 0 : (vk == 0x5C) ? 1 : -1;
}

// Send key with marker
void sendKey(DWORD vk, DWORD scanCode, BOOL extended, BOOL keyUp) {
    INPUT input = {};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = vk;
    input.ki.wScan = scanCode;
    input.ki.dwFlags = (keyUp ? KEYEVENTF_KEYUP : 0) | (extended ? KEYEVENTF_EXTENDEDKEY : 0);
    input.ki.dwExtraInfo = MARKER;
    SendInput(1, &input, sizeof(INPUT));
}

// Cancel tap for both sides
void cancelTaps() {
    g_state[0].tapArmed = false;
    g_state[1].tapArmed = false;
}

// Cancel long-press-clean state for both sides of the physical Alt key
void cancelAltClean() {
    g_altClean[0] = false;
    g_altClean[1] = false;
}

// Release pressed keys
void releaseKeys() {
    for (int i = 0; i < 2; i++) {
        if (g_state[i].winDown) {
            // Physical Win held -> release logical Alt
            DWORD vk = (i == 0) ? 0xA4 : 0xA5;  // ALT key
            DWORD scan = 0x38;
            BOOL extended = (i == 1);
            sendKey(vk, scan, extended, TRUE);
            g_state[i].winDown = false;
            g_state[i].tapArmed = false;
        }
        if (g_altDown[i]) {
            // Physical Alt held -> release logical Win
            DWORD vk = (i == 0) ? 0x5B : 0x5C;  // WIN key
            sendKey(vk, vk, TRUE, TRUE);
            g_altDown[i] = false;
        }
    }
    cancelAltClean();
}

// Handle tap (SwapEnabled == true): send dummy + Alt up + IME key
void handleTapSwapped(int side) {
    // Dummy key down/up
    sendKey(0x07, 0x00, FALSE, FALSE);
    sendKey(0x07, 0x00, FALSE, TRUE);

    // Alt up
    DWORD altVk = (side == 0) ? 0xA4 : 0xA5;
    DWORD altScan = 0x38;
    BOOL altExt = (side == 1);
    sendKey(altVk, altScan, altExt, TRUE);

    // IME key down/up
    DWORD imeVk = (side == 0) ? 0x1D : 0x1C;  // NONCONVERT / CONVERT
    DWORD imeScan = (side == 0) ? 0x7B : 0x79;
    sendKey(imeVk, imeScan, FALSE, FALSE);
    sendKey(imeVk, imeScan, FALSE, TRUE);
}

// Handle tap (SwapEnabled == false): send dummy + Win up + IME key
void handleTapUnswapped(int side) {
    // Dummy key down/up
    sendKey(0x07, 0x00, FALSE, FALSE);
    sendKey(0x07, 0x00, FALSE, TRUE);

    // Win key up (same VK/scancode/extended flag, with marker)
    DWORD winVk = (side == 0) ? 0x5B : 0x5C;
    DWORD winScan = winVk;
    BOOL winExt = TRUE;
    sendKey(winVk, winScan, winExt, TRUE);

    // IME key down/up
    DWORD imeVk = (side == 0) ? 0x1D : 0x1C;  // NONCONVERT / CONVERT
    DWORD imeScan = (side == 0) ? 0x7B : 0x79;
    sendKey(imeVk, imeScan, FALSE, FALSE);
    sendKey(imeVk, imeScan, FALSE, TRUE);
}

// Keyboard hook
LRESULT CALLBACK KeyboardHookProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode < 0) {
        return CallNextHookEx(g_keyboardHook, nCode, wParam, lParam);
    }

    KBDLLHOOKSTRUCT* p = (KBDLLHOOKSTRUCT*)lParam;

    // Self-sent event: pass through (no state changes)
    if (p->dwExtraInfo == MARKER) {
        return CallNextHookEx(g_keyboardHook, nCode, wParam, lParam);
    }

    // Injected by other software: never remap, but counts for tap cancel
    if (p->flags & LLKHF_INJECTED) {
        if (!g_paused) { cancelTaps(); cancelAltClean(); }
        return CallNextHookEx(g_keyboardHook, nCode, wParam, lParam);
    }

    DWORD vk = p->vkCode;
    BOOL keyUp = (wParam == WM_KEYUP || wParam == WM_SYSKEYUP);

    // If paused, pass through
    if (g_paused) {
        return CallNextHookEx(g_keyboardHook, nCode, wParam, lParam);
    }

    // Check if this is Win/Alt key
    if (vk == 0x5B || vk == 0x5C) {  // LWin / RWin
        int side = vkToSide(vk);

        // Any other keyboard event cancels the opposite side's tap (SPEC 5.2-3)
        g_state[1 - side].tapArmed = false;
        // A physical Win key event also breaks long-press-clean state for both Alt sides
        cancelAltClean();

        if (!keyUp) {  // Key down
            bool isAutoRepeat = g_state[side].winDown;
            g_state[side].winDown = true;

            if (!isAutoRepeat) {
                g_state[side].tapArmed = true;
            }

            if (g_swapEnabled) {
                // SwapEnabled == true: send Alt key and block
                DWORD altVk = (side == 0) ? 0xA4 : 0xA5;
                DWORD altScan = 0x38;
                BOOL altExt = (side == 1);
                sendKey(altVk, altScan, altExt, FALSE);
                return 1;  // Block
            } else {
                // SwapEnabled == false: don't block (pass through)
                return CallNextHookEx(g_keyboardHook, nCode, wParam, lParam);
            }
        } else {  // Key up
            if (!g_state[side].winDown) {
                // Key was pressed before we started; pass through untouched
                return CallNextHookEx(g_keyboardHook, nCode, wParam, lParam);
            }

            bool tapSucceeded = g_state[side].tapArmed && g_tapEnabled;

            if (g_swapEnabled) {
                // SwapEnabled == true: always block
                if (tapSucceeded) {
                    // Tap successful: send dummy + Alt up + IME key
                    handleTapSwapped(side);
                } else {
                    // Tap failed: send Alt up only
                    DWORD altVk = (side == 0) ? 0xA4 : 0xA5;
                    DWORD altScan = 0x38;
                    BOOL altExt = (side == 1);
                    sendKey(altVk, altScan, altExt, TRUE);
                }
                g_state[side].winDown = false;
                g_state[side].tapArmed = false;
                return 1;  // Block
            } else {
                // SwapEnabled == false
                if (tapSucceeded) {
                    // Tap successful: block and send dummy + Win up + IME key
                    handleTapUnswapped(side);
                    g_state[side].winDown = false;
                    g_state[side].tapArmed = false;
                    return 1;  // Block
                } else {
                    // Tap failed or TapEnabled false: don't block (pass through)
                    g_state[side].winDown = false;
                    g_state[side].tapArmed = false;
                    return CallNextHookEx(g_keyboardHook, nCode, wParam, lParam);
                }
            }
        }
    } else if (vk == 0xA4 || vk == 0xA5) {  // LAlt / RAlt
        // Any Alt key event cancels Win-branch taps (SPEC 5.2-3)
        cancelTaps();

        int side = (vk == 0xA4) ? 0 : 1;
        // A physical Alt key event on one side breaks the other side's long-press-clean state
        g_altClean[1 - side] = false;

        if (g_swapEnabled) {
            // SwapEnabled == true: remap Alt -> Win
            if (keyUp) {
                if (!g_altDown[side]) {
                    // Key was pressed before we started; pass through untouched
                    return CallNextHookEx(g_keyboardHook, nCode, wParam, lParam);
                }
                g_altDown[side] = false;

                bool longPress = g_altClean[side] && g_longPressStartMenuEnabled &&
                                  (GetTickCount64() - g_altPressTime[side] >= LONG_PRESS_THRESHOLD_MS);
                g_altClean[side] = false;

                // Remap: Alt -> Win (release logical Win)
                DWORD winVk = (vk == 0xA4) ? 0x5B : 0x5C;
                DWORD winScan = winVk;
                BOOL winExt = TRUE;
                sendKey(winVk, winScan, winExt, TRUE);

                if (longPress) {
                    // Windows suppresses the Start Menu for a lone injected Win tap;
                    // Ctrl+Esc is the reliable synthetic equivalent.
                    sendKey(0x11, 0x1D, FALSE, FALSE);  // VK_CONTROL down
                    sendKey(0x1B, 0x01, FALSE, FALSE);  // VK_ESCAPE down
                    sendKey(0x1B, 0x01, FALSE, TRUE);   // VK_ESCAPE up
                    sendKey(0x11, 0x1D, FALSE, TRUE);   // VK_CONTROL up
                }
                return 1;  // Block
            } else {
                bool isAutoRepeat = g_altDown[side];
                g_altDown[side] = true;

                if (!isAutoRepeat) {
                    g_altPressTime[side] = GetTickCount64();
                    g_altClean[side] = true;
                }

                // Remap: Alt -> Win (send logical Win down)
                DWORD winVk = (vk == 0xA4) ? 0x5B : 0x5C;
                DWORD winScan = winVk;
                BOOL winExt = TRUE;
                sendKey(winVk, winScan, winExt, FALSE);
                return 1;  // Block
            }
        } else {
            // SwapEnabled == false: pass through (don't remap)
            return CallNextHookEx(g_keyboardHook, nCode, wParam, lParam);
        }
    } else {
        // Other key: cancel tap
        cancelTaps();
        cancelAltClean();
        return CallNextHookEx(g_keyboardHook, nCode, wParam, lParam);
    }
}

// Mouse hook
LRESULT CALLBACK MouseHookProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode < 0) {
        return CallNextHookEx(g_mouseHook, nCode, wParam, lParam);
    }

    MSLLHOOKSTRUCT* p = (MSLLHOOKSTRUCT*)lParam;

    // Self-sent event: pass through (no state changes)
    if (p->dwExtraInfo == MARKER) {
        return CallNextHookEx(g_mouseHook, nCode, wParam, lParam);
    }

    if (g_paused) {
        return CallNextHookEx(g_mouseHook, nCode, wParam, lParam);
    }

    // Injected events count only for tap cancel; never anything else
    // Check for mouse button/wheel events
    BOOL isButtonOrWheel = FALSE;
    if (wParam == WM_LBUTTONDOWN || wParam == WM_RBUTTONDOWN ||
        wParam == WM_MBUTTONDOWN || wParam == WM_XBUTTONDOWN ||
        wParam == WM_MOUSEWHEEL || wParam == WM_MOUSEHWHEEL) {
        isButtonOrWheel = TRUE;
    }

    if (isButtonOrWheel) {
        cancelTaps();
        cancelAltClean();
    }

    return CallNextHookEx(g_mouseHook, nCode, wParam, lParam);
}

// Tray icon update
void updateTrayIcon() {
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(NOTIFYICONDATAW);
    nid.hWnd = g_hwnd;
    nid.uID = ID_TRAY_ICON;
    nid.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
    nid.uCallbackMessage = WM_NOTIFYICON;
    nid.hIcon = LoadIconW(g_hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));

    if (g_paused) {
        wcscpy_s(nid.szTip, L"AltWinIME (一時停止)");
    } else {
        wcscpy_s(nid.szTip, L"AltWinIME (有効)");
    }

    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

// Toggle pause state; release held keys when entering pause (SPEC 7)
void togglePause() {
    g_paused = !g_paused;
    if (g_paused) {
        releaseKeys();
    }
    updateTrayIcon();
}

// Show context menu
void showContextMenu() {
    HMENU hMenu = CreatePopupMenu();

    // "有効" checkbox
    UINT flags = MF_STRING;
    if (!g_paused) flags |= MF_CHECKED;
    AppendMenuW(hMenu, flags, ID_VALID, L"有効");

    // Separator
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);

    // "Win/Alt を入れ替える" checkbox
    flags = MF_STRING;
    if (g_swapEnabled) flags |= MF_CHECKED;
    AppendMenuW(hMenu, flags, ID_SWAP, L"Win/Alt を入れ替える");

    // "1タップで変換/無変換" checkbox
    flags = MF_STRING;
    if (g_tapEnabled) flags |= MF_CHECKED;
    AppendMenuW(hMenu, flags, ID_TAP, L"1タップで変換/無変換");

    // "長押しでスタートメニューを許可" checkbox
    flags = MF_STRING;
    if (g_longPressStartMenuEnabled) flags |= MF_CHECKED;
    AppendMenuW(hMenu, flags, ID_LONGPRESS_STARTMENU, L"長押しでスタートメニューを許可");

    // Separator
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);

    // "スタートアップに登録" checkbox
    flags = MF_STRING;
    if (isStartupRegistered()) flags |= MF_CHECKED;
    AppendMenuW(hMenu, flags, ID_STARTUP, L"スタートアップに登録");

    // Separator
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);

    // "終了"
    AppendMenuW(hMenu, MF_STRING, ID_EXIT, L"終了");

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(g_hwnd);

    TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, 0, g_hwnd, nullptr);
    DestroyMenu(hMenu);
}

// Window proc
LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_NOTIFYICON: {
        if (lParam == WM_RBUTTONUP) {
            showContextMenu();
        } else if (lParam == WM_LBUTTONDBLCLK) {
            togglePause();
        }
        return 0;
    }
    case WM_COMMAND: {
        UINT cmd = LOWORD(wParam);
        if (cmd == ID_VALID) {
            togglePause();
            return 0;
        } else if (cmd == ID_SWAP) {
            releaseKeys();
            g_swapEnabled = !g_swapEnabled;
            saveSetting(L"SwapEnabled", g_swapEnabled);
            return 0;
        } else if (cmd == ID_TAP) {
            releaseKeys();
            g_tapEnabled = !g_tapEnabled;
            saveSetting(L"TapEnabled", g_tapEnabled);
            return 0;
        } else if (cmd == ID_LONGPRESS_STARTMENU) {
            releaseKeys();
            g_longPressStartMenuEnabled = !g_longPressStartMenuEnabled;
            saveSetting(L"LongPressStartMenu", g_longPressStartMenuEnabled);
            return 0;
        } else if (cmd == ID_STARTUP) {
            bool currentState = isStartupRegistered();
            setStartupRegistered(!currentState);
            return 0;
        } else if (cmd == ID_EXIT) {
            PostQuitMessage(0);
            return 0;
        }
        break;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// Main
int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, wchar_t* pCmdLine, int) {
    // Single instance check
    g_mutex = CreateMutexW(nullptr, TRUE, MUTEX_NAME);
    if (!g_mutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        return 0;
    }

    // Load settings from registry (creates key if needed with default values)
    loadSettings();

    g_hInstance = hInstance;

    // Register window class
    WNDCLASSW wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.lpszClassName = CLASS_NAME;
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
    RegisterClassW(&wc);

    // Create an invisible top-level window (not message-only, so that
    // TrackPopupMenu dismisses correctly when clicking outside the menu).
    // ShowWindow is never called, so it stays hidden.
    g_hwnd = CreateWindowExW(0, CLASS_NAME, L"AltWinIME", 0, 0, 0, 0, 0, nullptr, nullptr, hInstance, nullptr);
    if (!g_hwnd) {
        ReleaseMutex(g_mutex);
        CloseHandle(g_mutex);
        return 1;
    }

    // Install hooks
    g_keyboardHook = SetWindowsHookExW(WH_KEYBOARD_LL, KeyboardHookProc, hInstance, 0);
    g_mouseHook = SetWindowsHookExW(WH_MOUSE_LL, MouseHookProc, hInstance, 0);

    if (!g_keyboardHook || !g_mouseHook) {
        DestroyWindow(g_hwnd);
        if (g_keyboardHook) UnhookWindowsHookEx(g_keyboardHook);
        if (g_mouseHook) UnhookWindowsHookEx(g_mouseHook);
        ReleaseMutex(g_mutex);
        CloseHandle(g_mutex);
        return 1;
    }

    // Add tray icon
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(NOTIFYICONDATAW);
    nid.hWnd = g_hwnd;
    nid.uID = ID_TRAY_ICON;
    nid.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
    nid.uCallbackMessage = WM_NOTIFYICON;
    nid.hIcon = LoadIconW(g_hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
    wcscpy_s(nid.szTip, L"AltWinIME (有効)");

    Shell_NotifyIconW(NIM_ADD, &nid);

    // Message loop
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    // Cleanup
    releaseKeys();
    Shell_NotifyIconW(NIM_DELETE, &nid);
    UnhookWindowsHookEx(g_keyboardHook);
    UnhookWindowsHookEx(g_mouseHook);
    DestroyWindow(g_hwnd);
    ReleaseMutex(g_mutex);
    CloseHandle(g_mutex);

    return 0;
}
