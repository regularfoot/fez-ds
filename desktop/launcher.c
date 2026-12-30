/* Resolve the portable runtime relative to this executable. Never run a shell. */
#ifdef _WIN32
#include <windows.h>
#include <wchar.h>
int WINAPI wWinMain(HINSTANCE h, HINSTANCE prev, PWSTR args, int show) {
    wchar_t root[8192], cmd[20000];
    DWORD size = GetModuleFileNameW(NULL, root, 8192);
    if (!size || size >= 8192 || !wcsrchr(root,L'\\')) return 1;
    *wcsrchr(root,L'\\') = 0;
    int count = swprintf(cmd, 20000, L"\"%ls\\python\\pythonw.exe\" -E -s -B -X utf8 \"%ls\\kit\\desktop\\window.py\"%ls",
                         root, root, !wcscmp(args,L"--self-test") ? L" --self-test" : L"");
    STARTUPINFOW start = {0};
    start.cb = sizeof(start);
    PROCESS_INFORMATION process = {0};
    if (count < 0 || !CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW,
                                    NULL, root, &start, &process)) {
        MessageBoxW(NULL,L"Extract the complete ZIP before opening FEZ DS Builder.",L"FEZ DS Builder",MB_ICONERROR);
        return 1;
    }
    CloseHandle(process.hThread);
    WaitForSingleObject(process.hProcess,INFINITE);
    DWORD code=1;
    GetExitCodeProcess(process.hProcess,&code);
    CloseHandle(process.hProcess);
    return code;
}
#else
#include <mach-o/dyld.h>
#include <string.h>
#include <unistd.h>
#include <limits.h>
#include <stdlib.h>
int main(int argc, char **argv) {
    char path[PATH_MAX], actual[PATH_MAX];
    uint32_t length = sizeof path;
    if (_NSGetExecutablePath(path,&length) || !realpath(path,actual)) return 1;
    *strrchr(actual,'/') = 0;
    if (chdir(actual) || chdir("../Resources")) return 1;
    const char *python="python/bin/python3";
    const char *test = argc==2 && !strcmp(argv[1],"--self-test") ? "--self-test" : NULL;
    execl(python,python,"-E","-s","-B","-X","utf8","kit/desktop/window.py",test,(char*)0);
    return 1;
}
#endif
