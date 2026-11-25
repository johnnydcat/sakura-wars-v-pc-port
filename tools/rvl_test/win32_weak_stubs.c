/* Windows only: COFF has no weak undefined references, so the game symbols that platform/rvl references weakly
 * on ELF (SWV_WEAK_REF, null when the game is not linked) get no-op definitions for the standalone test. */
void GnkDeleteArray(void *p) { (void)p; }
