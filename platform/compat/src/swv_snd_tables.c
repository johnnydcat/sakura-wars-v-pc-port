/* The one table of the game's sound library that the port's sound player (platform/snd) cannot compute: the attack
 * table of nw4r's EnvGenerator (128 big-endian floats at 0x803D5410 in main.dol). It is not in this repository:
 * the build takes it from the player's main.dol like the other asset includes (the decomp's config.yml `extract:`
 * list; the installer writes the same file from the dol it reads, docs/installer.md). Built as part of swv_game, so
 * that it is in the game objects and never in the prebuilt platform part; src/main/main.cpp hands it to swv_snd
 * (swv_snd_set_attack_table), which converts and checks it. docs/sound.md, "Envelope tables". */
const unsigned char swv_snd_attack_table_be[0x200] = {
#include "assets/lbl_803D5410.inc"
};
