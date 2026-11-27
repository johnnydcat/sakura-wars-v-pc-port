// Linked into swvgame.dll (the game's program, built on the user's machine by swv-install). The DLL has no C
// runtime (docs/installer.md, "Windows: host exe + game DLL"): this file supplies the three things a CRT would.
// It is the port's own code; it includes no header.

// 1. Static constructors. The game TUs put their constructor entries into .CRT$XCU (SWV_CTORS_SECTION in
//    pc_compat.h). The linker sorts .CRT$XC? by name, so the two markers bracket them. sakurawars5.exe calls
//    swv_game_run_ctors() from its own initialiser table, at the place the game's constructors have in the
//    one-piece build (installer/win/host_glue.c).
typedef void(__cdecl* swv_ctor)(void);
#pragma section(".CRT$XCA", read)
#pragma section(".CRT$XCZ", read)
__declspec(allocate(".CRT$XCA")) const swv_ctor swv_game_ctors_begin = 0;
__declspec(allocate(".CRT$XCZ")) const swv_ctor swv_game_ctors_end = 0;

void swv_game_run_ctors(void) {
  static int done;
  if (done) return;
  done = 1;
  const volatile unsigned begin = (unsigned)&swv_game_ctors_begin, end = (unsigned)&swv_game_ctors_end;
  for (const swv_ctor* p = (const swv_ctor*)begin + 1; (unsigned)p < end; p++)
    if (*p) (*p)();
}

// 2. The marker the compiler references from every TU that uses floating point.
int _fltused = 0x9875;

// 3. __ptmf_null (the game's symbols call it lbl_803C9750): 16 zero bytes. The platform layer has its own copy
//    (platform/rvl/src/runtime.c); the game only reads it, so a second one in the DLL is equivalent and saves a
//    data import.
__declspec(align(8)) const unsigned lbl_803C9750[4] = {0, 0, 0, 0};
