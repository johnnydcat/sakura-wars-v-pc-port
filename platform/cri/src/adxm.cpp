// ADXM / ADXWII setup, server and lock entry points, ROFS stubs.
#include "cri_internal.h"
#include "swv/cri_api.h"

namespace swvcri {
extern void (*g_err_fn)(void* obj, const char* msg);
extern void* g_err_obj;
extern void (*g_vsync_fn)(void);
}  // namespace swvcri

using namespace swvcri;

static void (*g_user_err)(void* obj, int32_t msg) = nullptr;
static void err_trampoline(void* obj, const char* msg) {
    if (g_user_err) g_user_err(obj, (int32_t)(intptr_t)msg);
}
static int32_t g_8022FEB0 = 0;  // kept for a future reader (role unknown)
int32_t swv_cri_get_8022FEB0(void) { return g_8022FEB0; }
static int32_t g_threads_cnt = 0;

extern "C" {

void ADXM_SetCbErr(void (*fn)(void* obj, int32_t msg), int32_t obj) {
    g_user_err = fn;
    g_err_obj = (void*)(intptr_t)obj;
    g_err_fn = fn ? err_trampoline : nullptr;
}

void fn_80248F78(void) { g_vsync_fn(); }

void fn_80248F7C(void) {
    // ADXM_ExecMain. With the server thread running this only nudges it; without, it runs a pass here
    // (the game calls it once per frame from IzAdxUpdate and after synchronous file operations).
    if (!server_threaded()) swv_cri_server_exec();
    else server_wake();
}

void fn_80248F80(void) { svm_lock().lock(); }
void fn_80248F84(void) { svm_lock().unlock(); }

int32_t fn_80249700(int32_t mode, void* prm) {
    if (mode < 0 || mode > 2) return 0;
    g_threads_cnt++;
    server_ensure_started();
    return 1;
}

void fn_80249608(void) {
    // ADXM_ShutdownThrd: the original stops its threads when the count drops to zero. The server here also
    // serves mwPly/ADXF users, so it keeps running; swv_cri_server_stop() joins it at process shutdown.
    if (g_threads_cnt > 0) g_threads_cnt--;
}

void fn_80249794(int32_t* prm) {}
void fn_8022FEB0(int32_t v) { g_8022FEB0 = v; }

void fn_8028C410(void* cfg) {}
void fn_8028B574(void) {}
void fn_80229AA0(void) {}
void fn_80229AB8(void) {}
int32_t fn_80229AC4(const char* volname, const char* imgpath, void* work) {
    log("ROFS volume '%s' (%s) not supported: the PC build reads the disc's directories", volname ? volname : "",
        imgpath ? imgpath : "");
    return -1;
}
void fn_80229B9C(const char* volname) {}

int32_t ROFS_IsExistFile(const char* fname) {
    std::string h;
    return resolve_path(fname, h) ? 1 : 0;
}

void fn_8024D4C4(void) { g_vsync_fn(); }

}  // extern "C"
