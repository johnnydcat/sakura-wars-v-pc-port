// Minimal stand-ins for the platform/rvl functions swv_snd uses (swv/platform.h), so snd_test runs
// without the OS layer: the data root is set from the command line, "interrupt" callbacks run at once.
#include <cstdlib>
#include <string>

#include "swv/platform.h"

static std::string g_root = getenv("SWV_DISC_ROOT") ? getenv("SWV_DISC_ROOT") : ".";

extern "C" {
void swv_set_data_root(const char* path) { g_root = path ? path : "."; }
const char* swv_data_root(void) { return g_root.c_str(); }
void swv_irq_post(void (*fn)(void*), void* arg) { fn(arg); }
void swv_sched_leave(void) {}
void swv_sched_enter(void) {}
int swv_irq_disable(void) { return 0; }
void swv_irq_restore(int) {}
}
