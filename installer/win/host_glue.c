// Linked into sakurawars5.exe in the split Windows build (docs/installer.md): runs the static constructors of
// swvgame.dll from the exe's own C++ initialiser table. The object is placed right after src/main's objects on
// the link line, so the game's constructors run after those of src/main and before those of the platform
// libraries, as in the one-piece build; MEM1/MEM2 are mapped earlier (.CRT$XCA00101, platform/rvl mem_map.cpp).
__declspec(dllimport) void swv_game_run_ctors(void);
static void __cdecl swv_run_game_ctors(void) { swv_game_run_ctors(); }
#pragma section(".CRT$XCU", read)
__declspec(allocate(".CRT$XCU")) void(__cdecl* const swv_game_ctors_entry)(void) = swv_run_game_ctors;
