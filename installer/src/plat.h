// OS layer of the installer: files, directories, processes. Paths are UTF-8 on both systems.
#ifndef SWV_INSTALL_PLAT_H
#define SWV_INSTALL_PLAT_H
#include <stdint.h>
#include <stdio.h>

#ifdef _WIN32
#define PATH_SEP '\\'
#define EXE_SUFFIX ".exe"
#else
#define PATH_SEP '/'
#define EXE_SUFFIX ""
#endif
#define PATH_MAX_LEN 4096

FILE* plat_fopen(const char* path, const char* mode);
int plat_fseek64(FILE* f, uint64_t off);
int64_t plat_file_size(const char* path);       // -1: not a file
int plat_is_dir(const char* path);
int plat_mkdirs(const char* path);              // mkdir -p; 0 on success
int plat_remove_file(const char* path);
int plat_rename(const char* from, const char* to); // replaces `to`
int plat_remove_tree(const char* path);
int64_t plat_free_space(const char* dir);       // bytes, -1 unknown
int64_t plat_mtime(const char* path);           // seconds, -1 missing
int plat_cpu_count(void);
double plat_now(void);                          // seconds, monotonic
void plat_exe_dir(char* out, size_t n);         // directory of this program
void plat_abspath(const char* in, char* out, size_t n);
int plat_find_program(const char* name, char* out, size_t n); // search PATH; 1 if found
void plat_init_console(void);
int plat_chmod_exec(const char* path);
int plat_copy_file(const char* from, const char* to);
// lists regular files directly in dir (names only); cb returns nothing
void plat_list_dir(const char* dir, void (*cb)(const char* name, int is_dir, void* u), void* u);

// Processes. argv is NULL terminated; output (stdout + stderr) goes to out_path (NULL: inherit).
// cwd NULL: inherit. Returns a handle (>0) or 0 on failure.
typedef intptr_t plat_proc;
plat_proc plat_spawn(const char* const* argv, const char* cwd, const char* out_path, const char* const* extra_env);
// Waits for any of n processes; returns its index and the exit code, or -1 on timeout (timeout_s < 0: none).
int plat_wait_any(plat_proc* procs, int n, int* exit_code, double timeout_s);
void plat_kill(plat_proc p);

// Interactive selection (file / folder). Returns 1 and fills out, or 0 if cancelled / unavailable.
// any_file 0: disc images are offered first; 1: no file type filter (a key file).
int plat_pick_file(const char* title, int any_file, char* out, size_t n);
int plat_pick_dir(const char* title, char* out, size_t n);
void plat_default_dest(char* out, size_t n);
int plat_stdin_is_terminal(void);          // 1 if a person can be asked on stdin
void plat_stdin_echo(int on);              // terminal echo of typed input off/on (for the key prompt)
const char* plat_getenv(const char* name);  // UTF-8 (on Windows from the wide environment); NULL if not set
void plat_unsetenv(const char* name);      // removes a variable from this process's environment (and its children's)
int plat_started_from_gui(void); // Windows: own console (double-clicked): keep the window open at the end
#endif
