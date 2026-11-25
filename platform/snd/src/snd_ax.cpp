// RVL SDK AX / AI / MIX calls made directly by game code. The real mixing is swv_snd's own; these keep the
// state the game reads back (callbacks, aux return volumes). The registered AX frame callback is delivered
// through swv_irq_post once per 3 ms AX frame (coalesced) by the mixer (snd_engine.cpp).
#include "snd_engine.h"
#include "swv/snd_nw4r_api.h"

using namespace swvsnd;
using Lock = std::lock_guard<std::recursive_mutex>;

extern "C" {

void AIInit(void*) {}

void* AIRegisterDMACallback(void* cb) {
    Lock lk(E().m);
    void* old = reinterpret_cast<void*>(E().aiDmaCallback);
    E().aiDmaCallback = reinterpret_cast<void (*)(void)>(cb);
    return old;
}

void AXInit(void) {
    Lock lk(E().m);
    E().axInit = true;
}

void AXQuit(void) {
    Lock lk(E().m);
    E().axInit = false;
    E().axCallback = nullptr;
}

void* AXRegisterCallback(void* cb) {
    Lock lk(E().m);
    void* old = reinterpret_cast<void*>(E().axCallback);
    E().axCallback = reinterpret_cast<void (*)(void)>(cb);
    return old;
}

uint16_t AXGetAuxAReturnVolume(void) { return E().auxReturn[0]; }
uint16_t AXGetAuxBReturnVolume(void) { return E().auxReturn[1]; }
uint16_t AXGetAuxCReturnVolume(void) { return E().auxReturn[2]; }
void AXSetAuxAReturnVolume(uint16_t v) { E().auxReturn[0] = v; }
void AXSetAuxBReturnVolume(uint16_t v) { E().auxReturn[1] = v; }
void AXSetAuxCReturnVolume(uint16_t v) { E().auxReturn[2] = v; }

void MIXInit(void) {}
void MIXUpdateSettings(void) {}

}  // extern "C"
