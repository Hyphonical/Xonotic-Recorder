// mods.c - Recorder dispatcher: recorder wiring and shared frame context.
//
// The engine core calls Mods_Init once at startup and Mods_Frame once per
// client frame (cl_main.c). This dispatcher is trimmed to the movement
// recorder in bot/: it keeps the shared context and the CTS check.
//
// Design rules: read-only, silent, and fail-open if game data is
// unavailable.

#include "quakedef.h"
#include "mods.h"
#include "bot/cl_rec.h"

// ── Statics ────────────────────────────────────────────────────────────────
static mods_context_t mods_context;

static prvm_edict_t *Mods_LiveEdict(prvm_prog_t *prog, prvm_int_t number);

// ── Functions ──────────────────────────────────────────────────────────────
void Mods_Init(void)
{
	memset(&mods_context, 0, sizeof(mods_context));
	mods_context.weapon_accuracy = -1;
	Rec_Init();
}

void Mods_Frame(void)
{
	mods_context_t *ctx = &mods_context;

	memset(ctx, 0, sizeof(*ctx));
	ctx->weapon_accuracy = -1;
	Rec_Frame();
	if (cls.state != ca_connected || cls.demoplayback)
		return;

	ctx->is_connected = true;
	ctx->is_alive = cl.stats[STAT_HEALTH] > 0;
}

const mods_context_t *Mods_Context(void)
{
	return &mods_context;
}

qbool Mods_IsCts(prvm_prog_t *prog)
{
	prvm_edict_t *gametype;
	int gametype_offset, name_offset;

	if (!prog || !prog->loaded)
		return false;

	gametype_offset = PRVM_ED_FindGlobalOffset(prog, "gametype");
	name_offset = PRVM_ED_FindFieldOffset(prog, "netname");
	if (!(gametype_offset >= 0 && name_offset >= 0))
		return false;

	gametype = Mods_LiveEdict(prog, PRVM_GLOBALFIELDEDICT(gametype_offset));
	if (!gametype)
		return false;

	return !strcmp(PRVM_GetString(prog, PRVM_EDICTFIELDSTRING(gametype, name_offset)), "g_cts");
}

// ── Helpers ──────────────────────────────────────────────────────────────────
static prvm_edict_t *Mods_LiveEdict(prvm_prog_t *prog, prvm_int_t number)
{
	if (!(number >= 1) || number >= prog->num_edicts || prog->edicts[number].free)
		return NULL;
	return &prog->edicts[number];
}