// mods.h - Recorder dispatcher: recorder wiring and shared frame context.
//
// Mods_Context() exposes connection and health data once per frame; the
// weapon fields stay unused in this recorder-only build. The dispatcher
// owns the engine and CSQC lookups; its design contract lives in mods.c.
// Read-only, silent, and fail-open when game data is unavailable.
#ifndef MODS_H
#define MODS_H

#define MODS_WEAPON_UNKNOWN 0

typedef struct mods_context_s
{
	qbool is_connected;
	qbool is_alive;
	qbool has_direct_fire;
	int   weapon;
	float weapon_accuracy;
}
mods_context_t;

void Mods_Init(void);
void Mods_Frame(void);
const mods_context_t *Mods_Context(void);
qbool Mods_IsCts(prvm_prog_t *prog);

#endif
