#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>

static int file_exists(const wchar_t *path)
{
    DWORD attr = GetFileAttributesW(path);
    return (attr != INVALID_FILE_ATTRIBUTES) && ((attr & FILE_ATTRIBUTE_DIRECTORY) == 0);
}

static int find_python(wchar_t *out, DWORD cap)
{
    const wchar_t *known[] = {
        L"D:\\DevTools\\Python314\\tools\\pythonw.exe",
        L"D:\\DevTools\\Python314\\tools\\python.exe",
        NULL
    };
    if (SearchPathW(NULL, L"pythonw.exe", NULL, cap, out, NULL) > 0) {
        if (wcsstr(out, L"WindowsApps") == NULL) return 1;
    }
    for (int i = 0; known[i] != NULL; ++i) {
        if (file_exists(known[i])) {
            wcsncpy(out, known[i], cap - 1);
            out[cap - 1] = L'\0';
            return 1;
        }
    }
    if (SearchPathW(NULL, L"python.exe", NULL, cap, out, NULL) > 0) {
        if (wcsstr(out, L"WindowsApps") == NULL) return 1;
    }
    return 0;
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, PWSTR pCmdLine, int nCmdShow)
{
    (void)hInst;
    (void)hPrev;
    (void)pCmdLine;
    (void)nCmdShow;

    wchar_t exe_dir[MAX_PATH];
    wchar_t script_path[MAX_PATH];
    wchar_t py_path[MAX_PATH];
    wchar_t cmdline[MAX_PATH * 3];

    if (GetModuleFileNameW(NULL, exe_dir, MAX_PATH) == 0) {
        return 1;
    }
    wchar_t *slash = wcsrchr(exe_dir, L'\\');
    if (slash) *slash = L'\0';

    /* Look for desktop_app.py next to the EXE or under dashboard\ */
    _snwprintf(script_path, MAX_PATH, L"%s\\desktop_app.py", exe_dir);
    if (!file_exists(script_path)) {
        _snwprintf(script_path, MAX_PATH, L"%s\\dashboard\\desktop_app.py", exe_dir);
        if (!file_exists(script_path)) {
            MessageBoxW(NULL, L"找不到 dashboard\\desktop_app.py，请将本程序放在项目目录或 dashboard 目录内运行。",
                        L"EBU6470U LiDAR Rover Console", MB_OK | MB_ICONERROR);
            return 2;
        }
    }

    if (!find_python(py_path, MAX_PATH)) {
        MessageBoxW(NULL, L"未找到可用的 Python 运行环境（需要 Python 3.10+ 与 fastapi/uvicorn/pywebview）。",
                    L"EBU6470U LiDAR Rover Console", MB_OK | MB_ICONERROR);
        return 3;
    }

    _snwprintf(cmdline, MAX_PATH * 3, L"\"%s\" \"%s\"", py_path, script_path);

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);

    if (!CreateProcessW(NULL, cmdline, NULL, NULL, FALSE,
                        CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP, NULL, exe_dir, &si, &pi)) {
        MessageBoxW(NULL, L"启动桌面应用失败，请确认 Python 与依赖已安装。",
                    L"EBU6470U LiDAR Rover Console", MB_OK | MB_ICONERROR);
        return 4;
    }

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}
