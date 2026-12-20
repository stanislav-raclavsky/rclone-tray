#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wchar.h>

enum { IDLE, RUNNING, FAILED };
enum { TRAY_MESSAGE = WM_APP + 1 };

typedef struct {
    DWORD state;
    DWORD code;
    FILETIME completed_at;
} Status;

static wchar_t status_path[MAX_PATH];
static wchar_t pending_path[MAX_PATH];
static wchar_t lock_path[MAX_PATH];
static HICON icons[3];
static NOTIFYICONDATA tray;
static UINT taskbar_created;

static BOOL init_paths(const wchar_t *base)
{
    wchar_t directory[MAX_PATH];
    if (base) {
        DWORD length = GetFullPathName(base, ARRAYSIZE(directory), directory, NULL);
        if (!length || length >= ARRAYSIZE(directory))
            return FALSE;
    } else if (FAILED(SHGetFolderPath(NULL, CSIDL_LOCAL_APPDATA, NULL,
                                      SHGFP_TYPE_CURRENT, directory))) {
        return FALSE;
    }

    size_t length = wcslen(directory);
    if (length + ARRAYSIZE(L"\\rclone-tray\\status.tmp") > MAX_PATH)
        return FALSE;

    if (directory[length - 1] != L'\\')
        wcscat(directory, L"\\");
    wcscat(directory, L"rclone-tray");
    int result = SHCreateDirectoryEx(NULL, directory, NULL);
    if (result != ERROR_SUCCESS && result != ERROR_ALREADY_EXISTS && result != ERROR_FILE_EXISTS)
        return FALSE;
    DWORD attributes = GetFileAttributes(directory);
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY))
        return FALSE;

    swprintf(status_path, MAX_PATH, L"%ls\\status", directory);
    swprintf(pending_path, MAX_PATH, L"%ls\\status.tmp", directory);
    swprintf(lock_path, MAX_PATH, L"%ls\\sync.lock", directory);

    return TRUE;
}

static BOOL save_status(DWORD state, DWORD code)
{
    Status status = {.state = state, .code = code};
    if (state == IDLE)
        GetSystemTimeAsFileTime(&status.completed_at);
    DWORD written;
    HANDLE file = CreateFile(pending_path, GENERIC_WRITE, 0, NULL,
                             CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return FALSE;

    BOOL ok = WriteFile(file, &status, sizeof status, &written, NULL) &&
              written == sizeof status;
    CloseHandle(file);
    
    return ok && MoveFileEx(pending_path, status_path, MOVEFILE_REPLACE_EXISTING);
}

static DWORD run_sync(wchar_t *command)
{
    /* The tray briefly holds this lock when checking for interrupted runs. */
    HANDLE lock;
    for (unsigned retries = 0; ; ++retries) {
        lock = CreateFile(lock_path, GENERIC_WRITE, 0, NULL, OPEN_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL, NULL);
        if (lock != INVALID_HANDLE_VALUE)
            break;

        DWORD error = GetLastError();
        if (error != ERROR_SHARING_VIOLATION || retries == 3)
            return error;
        Sleep(50);
    }

    STARTUPINFO startup = {.cb = sizeof startup};
    PROCESS_INFORMATION process;
    DWORD code = ERROR_WRITE_FAULT;

    if (save_status(RUNNING, 0)) {
        if (CreateProcess(NULL, command, NULL, NULL, FALSE, CREATE_NO_WINDOW,
                          NULL, NULL, &startup, &process)) {
            if (WaitForSingleObject(process.hProcess, INFINITE) != WAIT_OBJECT_0 ||
                !GetExitCodeProcess(process.hProcess, &code))
                code = GetLastError();
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
        } else {
            code = GetLastError();
        }
        if (!save_status(code ? FAILED : IDLE, code) && !code)
            code = ERROR_WRITE_FAULT;
    }

    CloseHandle(lock);
    
    return code;
}

static Status read_status(void)
{
    Status status = {0};
    HANDLE file = CreateFile(status_path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                             NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file != INVALID_HANDLE_VALUE) {
        DWORD count;
        if (!ReadFile(file, &status, sizeof status, &count, NULL) ||
            (count != sizeof status && count != FIELD_OFFSET(Status, completed_at)) ||
            status.state > FAILED)
            status = (Status){0};
        CloseHandle(file);
    }
    
    return status;
}

static void refresh_tray(DWORD operation)
{
    Status status = read_status();
    if (status.state == RUNNING) {
        HANDLE lock = CreateFile(lock_path, GENERIC_READ, 0, NULL,
                                 OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (lock != INVALID_HANDLE_VALUE) {
            status = read_status();
            if (status.state == RUNNING)
                status = (Status){.state = FAILED};
            CloseHandle(lock);
        }
    }

    tray.hIcon = icons[status.state];
    if (status.state == RUNNING)
        wcscpy(tray.szTip, L"rclone sync is running");
    else if (status.state == FAILED && status.code)
        swprintf(tray.szTip, ARRAYSIZE(tray.szTip), L"rclone sync failed (code %lu)", status.code);
    else if (status.state == FAILED)
        wcscpy(tray.szTip, L"rclone sync ended without a recorded result");
    else {
        SYSTEMTIME utc, local;
        wchar_t time[64];
        if ((status.completed_at.dwLowDateTime || status.completed_at.dwHighDateTime) &&
            FileTimeToSystemTime(&status.completed_at, &utc) &&
            SystemTimeToTzSpecificLocalTime(NULL, &utc, &local) &&
            GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS,
                            &local, NULL, time, ARRAYSIZE(time)))
            swprintf(tray.szTip, ARRAYSIZE(tray.szTip), L"Last synced at %ls", time);
        else
            wcscpy(tray.szTip, L"No sync time recorded yet");
    }

    if (!Shell_NotifyIcon(operation, &tray) && operation == NIM_MODIFY)
        Shell_NotifyIcon(NIM_ADD, &tray);
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (taskbar_created && message == taskbar_created) {
        refresh_tray(NIM_ADD);
        return 0;
    }

    switch (message) {
    case WM_TIMER:
        refresh_tray(NIM_MODIFY);
        return 0;
    case TRAY_MESSAGE:
        if (lparam == WM_RBUTTONUP) {
            POINT point;
            GetCursorPos(&point);
            HMENU menu = CreatePopupMenu();
            if (menu) {
                AppendMenu(menu, MF_STRING, 1, L"Exit");
                SetForegroundWindow(window);
                UINT choice = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                                             point.x, point.y, 0, window, NULL);
                DestroyMenu(menu);
                if (choice)
                    DestroyWindow(window);
                else
                    PostMessage(window, WM_NULL, 0, 0);
            }
        }
        return 0;
    case WM_DESTROY:
        Shell_NotifyIcon(NIM_DELETE, &tray);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(window, message, wparam, lparam);
}

static BOOL load_icons(HINSTANCE instance)
{
    for (unsigned i = 0; i < ARRAYSIZE(icons); ++i) {
        HRSRC resource = FindResource(instance, MAKEINTRESOURCE(i + 1), RT_RCDATA);
        if (!resource)
            return FALSE;

        BYTE *png = LockResource(LoadResource(instance, resource));
        if (!png)
            return FALSE;

        icons[i] = CreateIconFromResourceEx(png, SizeofResource(instance, resource),
                                            TRUE, 0x00030000, GetSystemMetrics(SM_CXSMICON),
                                            GetSystemMetrics(SM_CYSMICON), 0);
        if (!icons[i])
            return FALSE;
    }
    
    return TRUE;
}

static int run_tray(HINSTANCE instance)
{
    const wchar_t *class_name = L"RcloneTrayIndicator";
    if (FindWindow(class_name, NULL))
        return 0;

    taskbar_created = RegisterWindowMessage(L"TaskbarCreated");
    WNDCLASS window_class = {
        .lpfnWndProc = window_proc,
        .hInstance = instance,
        .lpszClassName = class_name,
    };
    if (!load_icons(instance) || !RegisterClass(&window_class))
        return 1;

    HWND window = CreateWindow(class_name, L"rclone tray", WS_OVERLAPPED,
                               0, 0, 0, 0, NULL, NULL, instance, NULL);
    if (!window)
        return 1;

    tray.cbSize = sizeof tray;
    tray.hWnd = window;
    tray.uID = 1;
    tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    tray.uCallbackMessage = TRAY_MESSAGE;
    refresh_tray(NIM_ADD);
    SetTimer(window, 1, 1000, NULL);

    MSG message;
    BOOL result;
    while ((result = GetMessage(&message, NULL, 0, 0)) > 0) {
        TranslateMessage(&message);
        DispatchMessage(&message);
    }

    for (unsigned i = 0; i < ARRAYSIZE(icons); ++i)
        DestroyIcon(icons[i]);
    
    return result < 0 ? 1 : 0;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, wchar_t *command, int show)
{
    (void)previous;
    (void)show;
    const wchar_t *base = NULL;
    wchar_t base_path[MAX_PATH];
    command += wcsspn(command, L" \t");
    if (wcsncmp(command, L"--temp-dir", 10) == 0 &&
        (command[10] == L' ' || command[10] == L'\t')) {
        command += 10;
        command += wcsspn(command, L" \t");
        BOOL quoted = *command == L'"';
        if (quoted)
            ++command;
        size_t length = wcscspn(command, quoted ? L"\"" : L" \t");
        if (!length || length >= ARRAYSIZE(base_path) ||
            (quoted && command[length] != L'"'))
            return ERROR_INVALID_PARAMETER;

        wmemcpy(base_path, command, length);
        base_path[length] = L'\0';
        base = base_path;
        command += length + quoted;
        if (*command && *command != L' ' && *command != L'\t')
            return ERROR_INVALID_PARAMETER;
        command += wcsspn(command, L" \t");
    }

    if (*command && (wcsncmp(command, L"--run", 5) != 0 ||
                     (command[5] != L' ' && command[5] != L'\t')))
        return ERROR_INVALID_PARAMETER;
    if (!init_paths(base))
        return ERROR_PATH_NOT_FOUND;
    if (*command) {
        command += 5;
        command += wcsspn(command, L" \t");
        return *command ? (int)run_sync(command) : ERROR_INVALID_PARAMETER;
    }

    return run_tray(instance);
}
