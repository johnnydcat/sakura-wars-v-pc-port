// SakuraWarsV-setup.exe: starts the installer's window (gui\swv_install_gui.py) with the Python that comes with
// the installer (python\pythonw.exe), from the folder this program is in. Nothing else: the window runs
// swv-install.exe, which does the work (docs/installer.md, section 7). Built by installer/package.py.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR args, int show) {
  (void)inst; (void)prev; (void)show;
  static wchar_t dir[32768], cmd[65536], py[32768];
  DWORD n = GetModuleFileNameW(NULL, dir, 32768);
  if (n == 0 || n >= 32768) return 1;
  wchar_t* slash = wcsrchr(dir, L'\\');
  if (slash) *slash = 0;
  _snwprintf(py, 32768, L"%ls\\python\\pythonw.exe", dir);
  py[32767] = 0;
  if (GetFileAttributesW(py) == INVALID_FILE_ATTRIBUTES) {
    MessageBoxW(NULL, L"The installer's folder is incomplete (python\\pythonw.exe is missing).\n\n"
                      L"Unpack the whole archive and start SakuraWarsV-setup.exe from inside it.",
                L"Sakura Wars V (PC port): install", MB_OK | MB_ICONERROR);
    return 1;
  }
  _snwprintf(cmd, 65536, L"\"%ls\" -I \"%ls\\gui\\swv_install_gui.py\" %ls", py, dir, args ? args : L"");
  cmd[65535] = 0;
  STARTUPINFOW si;
  PROCESS_INFORMATION pi;
  ZeroMemory(&si, sizeof si);
  si.cb = sizeof si;
  if (!CreateProcessW(py, cmd, NULL, NULL, FALSE, 0, NULL, dir, &si, &pi)) {
    MessageBoxW(NULL, L"The installer's window could not be started (python\\pythonw.exe).",
                L"Sakura Wars V (PC port): install", MB_OK | MB_ICONERROR);
    return 1;
  }
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return 0;
}
