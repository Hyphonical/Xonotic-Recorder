// cl_rec.c - Records a player's CTS/Defrag movement as training samples.
//
// With cl_rec 1 the client writes one log per map: 60 samples per second while
// the player is faster than cl_rec_min_speed, plus race events at any speed.
// cl_rec_debug 1 draws what the scanner sees.
//
// The dispatcher runs this after CL_Input and before CL_SendMove
// (cl_main.c:2908-2921), so cl.movement_velocity still holds the end of last
// frame's prediction replay (cl_input.c:1672-1673) while cl.cmd already holds
// this frame's fresh input: state before the input, paired with it.
// cl.cmd.buttons and cl.cmd.viewangles are only stamped inside CL_SendMove
// (cl_input.c:1840,1844), so at this point they are one frame stale; buttons
// are read from in_jump/in_button5 instead and the sent view from cl.viewangles,
// which CL_SendMove is about to copy (cl_input.c:1844). Jump is bit 2 and
// crouch is bit 16 in the stamped command (cl_input.c:1811,1814).
// A recorded log had a zero origin beside a correct velocity, so neither
// cl.movement_origin nor the entity state can be relied on for position. It is
// read from the CSQC player entity, global csqcplayer. That name is not yet
// verified against the Xonotic source. With no non-zero origin from any source,
// no samples are written.
// Race globals spectatee_status, race_checkpoint, race_checkpointtime and
// race_laptime are floats (client/main.qh:178, client/hud/panel/racetimer.qh:8-11);
// checkpoint 254 is the start line and 255 the finish (racetimer.qh:168).
// Standing view height is 35 and crouched 20 (common/physics/player.qh:342,345),
// so 28 separates them; the player box reaches 24 qu below the origin
// (player.qh:341). The strafe optimum is a first approximation from the Quake
// acceleration formula; it does not reproduce the StrafeHUD calculation
// (client/hud/panel/strafehud.qc).
//
// Rules: opt-in, read-only, silent except for write failures, fail-open.

#include "quakedef.h"
#include "cl_rec.h"
#include "mods.h"
#include "cl_scan.h"
#include "cl_reclog.h"

static cvar_t cl_rec           =
	{CF_CLIENT | CF_ARCHIVE, "cl_rec", "0", "record movement samples"};
static cvar_t cl_rec_debug     =
	{CF_CLIENT | CF_ARCHIVE, "cl_rec_debug", "0", "draw scanner rays and goal"};
static cvar_t cl_rec_min_speed =
	{CF_CLIENT | CF_ARCHIVE, "cl_rec_min_speed", "320", "sample above this qu/s"};
extern kbutton_t in_jump, in_button5; // defined in cl_input.c:57,60

// ── Constants ────────────────────────────────────────────────────────────────
#define REC_RELOAD_SECONDS            1.0   // a clock step back this large means the map reloaded
#define RECSTATE_CROUCH_VIEWHEIGHT    28    // qu, between crouched and standing eyes
#define RECSTATE_FEET_UNITS           26.0f // qu from origin to just under the player box
#define RECGAME_GLOBALS               4
#define RECEVENT_START_INDEX          254
#define RECEVENT_FINISH_INDEX         255
#define RECEVENT_TELEPORT_UNITS       64.0f // qu of movement that speed cannot explain
#define GOAL_NAME_PREFIX              "Race"
#define STRAFE_WISH_DEGREES           45.0f // wish direction of forward + strafe from the view yaw

// ── Types ────────────────────────────────────────────────────────────────────
typedef struct goal_fields_s
{
	int netname;
	int origin;
	int absmin; // optional
	int absmax; // optional
}
goal_fields_t;

// ── Statics ──────────────────────────────────────────────────────────────────
static scan_ray_t rec_rays[SCAN_RAYS];
static vec3_t     rec_view;        // view angles sent with the previous input
static double     rec_time;
static double     rec_sample_time;
static long long  rec_slot;        // index of the 1/60 s interval last sampled
static float      rec_min_speed;   // fixed per file so the header stays true
static qbool      rec_has_jumped;
static qbool      rec_is_sampling;

static int         recstate_player_global;
static int         recstate_origin_field;
static const void *recstate_defs; // identifies the csprogs the offsets came from

static const char *const recgame_names[RECGAME_GLOBALS] =
{
	"spectatee_status",
	"race_checkpoint",
	"race_checkpointtime",
	"race_laptime",
};
static int         recgame_offsets[RECGAME_GLOBALS];
static const void *recgame_defs; // identifies the csprogs the offsets came from

static recgame_t recevent_game;
static vec3_t    recevent_origin;
static double    recevent_time;
static float     recevent_speed; // 3D, qu/s
static qbool     recevent_was_alive;
static qbool     recevent_has_origin;
static qbool     recevent_has_finished;
static qbool     recevent_is_primed;

static goal_fields_t goal_fields;
static const void   *goal_defs; // identifies the csprogs the offsets came from

static qbool Rec_OpenSession(void);
static qbool Rec_CanSample(const recstate_t *state);
static void  Rec_Sample(const recstate_t *state);
static void  Rec_Pause(void);
static void  Rec_Close(void);
static qbool RecState_Read(recstate_t *state);
static qbool RecState_Origin(vec3_t origin);
static void  RecState_CsqcOrigin(vec3_t origin);
static int   RecState_Bits(const recstate_t *state);
static qbool RecGame_Read(recgame_t *game);
static qbool RecGame_Resolve(prvm_prog_t *prog);
static void  RecEvent_Reset(void);
static void  RecEvent_Update(const recstate_t *state, const recgame_t *game);
static void  RecEvent_Motion(const recstate_t *state);
static void  RecEvent_Race(const recgame_t *game);
static void  Goal_Find(const vec3_t origin, const vec3_t velocity, goal_t *goal);
static qbool Goal_Resolve(prvm_prog_t *prog);
static qbool Goal_IsMarker(prvm_prog_t *prog, prvm_edict_t *ed);
static void  Goal_ClosestPoint(prvm_edict_t *ed, const vec3_t origin, vec3_t point);
static void  Strafe_Optimum(const recstate_t *state, float view_yaw, strafe_t *strafe);
static qbool Strafe_Angle(const recstate_t *state, float *degrees);
static float Strafe_Wrap(float degrees);

// ── Functions ────────────────────────────────────────────────────────────────
void Rec_Init(void)
{
	Cvar_RegisterVariable(&cl_rec);
	Cvar_RegisterVariable(&cl_rec_debug);
	Cvar_RegisterVariable(&cl_rec_min_speed);
	Scan_Init();
}

void Rec_Frame(void)
{
	recstate_t state;
	recgame_t  game;

	if (!cl_rec.integer)
	{
		Rec_Close();
		RecLog_ClearFailure();
		return;
	}

	if (!RecState_Read(&state))
	{
		Rec_Close();
		return;
	}

	if (!RecGame_Read(&game) || game.spectatee != 0.0f)
	{
		Rec_Pause();
		RecEvent_Reset();
		return;
	}

	if (!Rec_OpenSession())
		return;

	RecEvent_Update(&state, &game);
	if (in_jump.state & 3) // the same test CL_SendMove stamps as bit 2 (cl_input.c:1811)
		rec_has_jumped = true;

	if (Rec_CanSample(&state))
		Rec_Sample(&state);
	else
		Rec_Pause();

	VectorCopy(cl.viewangles, rec_view);
	rec_time = cl.time;
}

void Rec_Draw(void)
{
	recstate_t state;
	goal_t     goal;

	if (!cl_rec_debug.integer || !RecState_Read(&state) || !state.has_origin)
		return;

	Scan_Trace(state.eye, state.velocity_yaw, rec_rays);
	Goal_Find(state.origin, state.velocity, &goal);

	ScanDraw_Rays(state.eye, rec_rays);
	ScanDraw_Markers(&state, &goal);
}

// ── Helpers ──────────────────────────────────────────────────────────────────
static qbool Rec_OpenSession(void)
{
	if (RecLog_IsOpen()
		&& (!RecLog_IsMap(cl.worldbasename) || !(cl.time >= rec_time - REC_RELOAD_SECONDS)))
		Rec_Close();
	if (RecLog_IsOpen())
		return true;

	rec_min_speed = cl_rec_min_speed.value;
	if (!RecLog_Open(rec_min_speed))
		return false;

	RecEvent_Reset();
	VectorCopy(cl.viewangles, rec_view);
	rec_slot       = -1;
	rec_has_jumped = false;
	return true;
}

static qbool Rec_CanSample(const recstate_t *state)
{
	if (!state->has_origin || !(state->health > 0) || !(state->speed > rec_min_speed))
		return false;
	if (cl.paused || cl.intermission)
		return false;

	return vid_activewindow && key_dest == key_game && !key_consoleactive;
}

static void Rec_Sample(const recstate_t *state)
{
	reclog_sample_t sample;
	long long       slot = (long long)floor(cl.time * RECLOG_RATE_HZ);

	// Also holds across gaps: the client clock can step back, and log time must only increase.
	if (!(slot > rec_slot))
		return;

	sample.state        = *state;
	sample.dt           = rec_is_sampling ? cl.time - rec_sample_time : 0.0;
	sample.forward      = cl.cmd.forwardmove;
	sample.side         = cl.cmd.sidemove;
	sample.has_jumped   = rec_has_jumped;
	sample.is_crouching = (in_button5.state & 3) != 0; // stamped as bit 16 (cl_input.c:1814)
	VectorCopy(rec_view, sample.view);
	VectorCopy(cl.viewangles, sample.cmd_view);

	Strafe_Optimum(state, rec_view[YAW], &sample.strafe);
	Goal_Find(state->origin, state->velocity, &sample.goal);
	Scan_Trace(state->eye, state->velocity_yaw, rec_rays);
	RecLog_Sample(&sample, rec_rays);

	rec_slot        = slot;
	rec_sample_time = cl.time;
	rec_is_sampling = true;
	rec_has_jumped  = false;
}

static void Rec_Pause(void)
{
	if (rec_is_sampling)
		RecLog_Event(cl.time, "gap", 0);

	rec_is_sampling = false;
	rec_has_jumped  = false;
}

static void Rec_Close(void)
{
	Rec_Pause();
	RecLog_Close();
}

static qbool RecState_Read(recstate_t *state)
{
	if (cls.state != ca_connected || cls.signon != SIGNONS || cls.demoplayback || !cl.worldmodel)
		return false;

	state->has_origin = RecState_Origin(state->origin);
	VectorCopy(cl.movement_velocity, state->velocity);
	VectorCopy(state->origin, state->eye);
	state->eye[2] += cl.stats[STAT_VIEWHEIGHT];

	state->speed        = sqrtf(state->velocity[0] * state->velocity[0]
		+ state->velocity[1] * state->velocity[1]);
	state->velocity_yaw = RAD2DEG(atan2f(state->velocity[1], state->velocity[0]));
	state->health       = cl.stats[STAT_HEALTH];
	state->bits         = RecState_Bits(state);
	return true;
}

static qbool RecState_Origin(vec3_t origin)
{
	VectorClear(origin);
	RecState_CsqcOrigin(origin);

	// Engine sources for progs that do not network the player through CSQC.
	if (VectorLength(origin) == 0.0f)
		VectorCopy(cl.movement_origin, origin);
	if (VectorLength(origin) == 0.0f)
		VectorCopy(cl.entities[cl.playerentity].state_current.origin, origin);

	return VectorLength(origin) != 0.0f;
}

static void RecState_CsqcOrigin(vec3_t origin)
{
	prvm_prog_t  *prog = CLVM_prog;
	prvm_edict_t *ed;
	int           number;

	if (!prog || !prog->loaded)
		return;
	if (recstate_defs != prog->globaldefs)
	{
		recstate_defs          = prog->globaldefs;
		recstate_player_global = PRVM_ED_FindGlobalOffset(prog, "csqcplayer");
		recstate_origin_field  = PRVM_ED_FindFieldOffset(prog, "origin");
	}
	if (!(recstate_player_global >= 0) || !(recstate_origin_field >= 0))
		return;

	number = PRVM_GLOBALFIELDEDICT(recstate_player_global);
	if (!(number > 0) || !(number < prog->num_edicts))
		return;

	ed = PRVM_EDICT_NUM(number);
	if (!ed->free)
		VectorCopy(PRVM_EDICTFIELDVECTOR(ed, recstate_origin_field), origin);
}

static int RecState_Bits(const recstate_t *state)
{
	vec3_t  feet;
	trace_t trace;
	int     bits = 0;

	if (cl.onground)
		bits |= RECSTATE_GROUNDED;
	if (!(cl.stats[STAT_VIEWHEIGHT] >= RECSTATE_CROUCH_VIEWHEIGHT))
		bits |= RECSTATE_CROUCHED;

	VectorCopy(state->origin, feet);
	feet[2] -= RECSTATE_FEET_UNITS;
	trace = Scan_Line(state->origin, feet);

	if (!(trace.fraction >= 1.0f) && (trace.hitq3surfaceflags & Q3SURFACEFLAG_SLICK))
		bits |= RECSTATE_SLICK;
	if (trace.startsupercontents & SUPERCONTENTS_WATER)
		bits |= RECSTATE_WATER;

	return bits;
}

static qbool RecGame_Read(recgame_t *game)
{
	prvm_prog_t *prog = CLVM_prog;

	if (!prog || !prog->loaded || !RecGame_Resolve(prog))
		return false;

	game->spectatee       = PRVM_GLOBALFIELDFLOAT(recgame_offsets[0]);
	game->checkpoint      = PRVM_GLOBALFIELDFLOAT(recgame_offsets[1]);
	game->checkpoint_time = PRVM_GLOBALFIELDFLOAT(recgame_offsets[2]);
	game->lap_time        = PRVM_GLOBALFIELDFLOAT(recgame_offsets[3]);
	return true;
}

static qbool RecGame_Resolve(prvm_prog_t *prog)
{
	int i;

	// Name lookup is a linear search, too slow to repeat every frame.
	if (recgame_defs != prog->globaldefs)
	{
		recgame_defs = prog->globaldefs;
		for (i = 0; i != RECGAME_GLOBALS; i++)
			recgame_offsets[i] = PRVM_ED_FindGlobalOffset(prog, recgame_names[i]);
	}

	for (i = 0; i != RECGAME_GLOBALS; i++)
		if (!(recgame_offsets[i] >= 0))
			return false;

	return true;
}

static void RecEvent_Reset(void)
{
	recevent_is_primed    = false;
	recevent_has_finished = false;
}

static void RecEvent_Update(const recstate_t *state, const recgame_t *game)
{
	if (recevent_is_primed)
	{
		if (recevent_was_alive && !(state->health > 0))
			RecLog_Event(cl.time, "death", 0);
		if (state->has_origin && recevent_has_origin)
			RecEvent_Motion(state);
		RecEvent_Race(game);
	}

	recevent_game       = *game;
	recevent_time       = cl.time;
	recevent_speed      = VectorLength(state->velocity);
	recevent_was_alive  = state->health > 0;
	recevent_has_origin = state->has_origin;
	recevent_is_primed  = true;
	VectorCopy(state->origin, recevent_origin);
}

static void RecEvent_Motion(const recstate_t *state)
{
	vec3_t moved;
	float  speed = VectorLength(state->velocity);
	float  limit;

	if (recevent_speed > speed)
		speed = recevent_speed;
	limit = speed * (float)(cl.time - recevent_time) + RECEVENT_TELEPORT_UNITS;

	VectorSubtract(state->origin, recevent_origin, moved);
	if (VectorLength(moved) > limit)
		RecLog_Event(cl.time, "teleport", 0);
}

static void RecEvent_Race(const recgame_t *game)
{
	const char *type  = "checkpoint";
	int         index = (int)game->checkpoint;

	if (game->checkpoint_time != recevent_game.checkpoint_time && game->checkpoint_time > 0.0f)
	{
		if (index == RECEVENT_START_INDEX)
		{
			type                  = "start";
			recevent_has_finished = false;
		}
		else if (index == RECEVENT_FINISH_INDEX)
		{
			type                  = "finish";
			recevent_has_finished = true;
		}
		RecLog_Event(cl.time, type, index);
	}

	// Checked second so a finish that also clears the lap is not taken for a restart.
	if (game->lap_time == 0.0f && recevent_game.lap_time != 0.0f && !recevent_has_finished)
		RecLog_Event(cl.time, "restart", 0);
}

static void Goal_Find(const vec3_t origin, const vec3_t velocity, goal_t *goal)
{
	prvm_prog_t *prog = CLVM_prog;
	vec3_t       point;
	vec3_t       offset;
	vec3_t       ahead_point;
	float        best = 0.0f;
	float        best_ahead = 0.0f;
	qbool        have_ahead = false;
	int          i;

	VectorClear(goal->point);
	VectorClear(ahead_point);
	goal->is_valid = false;
	if (!prog || !prog->loaded || !Goal_Resolve(prog))
		return;

	// Defrag maps expose every checkpoint marker, so the closest can be the
	// one just passed, behind the player. Prefer the closest marker ahead
	// of the velocity direction; fall back to closest overall (hairpins).
	for (i = 1; i != prog->num_edicts; i++)
	{
		prvm_edict_t *ed = PRVM_EDICT_NUM(i);
		float         dist;

		if (!Goal_IsMarker(prog, ed))
			continue;

		Goal_ClosestPoint(ed, origin, point);
		VectorSubtract(point, origin, offset);
		dist = VectorLength(offset);
		if (!goal->is_valid || best > dist)
		{
			best           = dist;
			goal->is_valid = true;
			VectorCopy(point, goal->point);
		}
		if (offset[0] * velocity[0] + offset[1] * velocity[1] > 0.0f
			&& (!have_ahead || best_ahead > dist))
		{
			best_ahead  = dist;
			have_ahead  = true;
			VectorCopy(point, ahead_point);
		}
	}

	if (have_ahead)
		VectorCopy(ahead_point, goal->point);
}

static qbool Goal_Resolve(prvm_prog_t *prog)
{
	if (goal_defs != prog->fielddefs)
	{
		goal_defs           = prog->fielddefs;
		goal_fields.netname = PRVM_ED_FindFieldOffset(prog, "netname");
		goal_fields.origin  = PRVM_ED_FindFieldOffset(prog, "origin");
		goal_fields.absmin  = PRVM_ED_FindFieldOffset(prog, "absmin");
		goal_fields.absmax  = PRVM_ED_FindFieldOffset(prog, "absmax");
	}

	return goal_fields.netname >= 0 && goal_fields.origin >= 0;
}

static qbool Goal_IsMarker(prvm_prog_t *prog, prvm_edict_t *ed)
{
	const char *netname;

	if (ed->free) // progsvm.h:93; priv.required has no free field
		return false;
	// An entity sitting at the world origin is a definition, not a placed marker.
	if (VectorLength(PRVM_EDICTFIELDVECTOR(ed, goal_fields.origin)) == 0.0f)
		return false;

	// CSQC sprite edicts do not reliably carry a classname; the Race* netnames
	// (RaceCheckpoint, RaceStart, RaceFinish) belong to race waypoints only.
	netname = PRVM_GetString(prog, PRVM_EDICTFIELDSTRING(ed, goal_fields.netname));
	return !strncmp(netname, GOAL_NAME_PREFIX, strlen(GOAL_NAME_PREFIX));
}

static void Goal_ClosestPoint(prvm_edict_t *ed, const vec3_t origin, vec3_t point)
{
	const prvm_vec_t *low;
	const prvm_vec_t *high;
	int               i;

	VectorCopy(PRVM_EDICTFIELDVECTOR(ed, goal_fields.origin), point);
	if (!(goal_fields.absmin >= 0) || !(goal_fields.absmax >= 0))
		return;

	low  = PRVM_EDICTFIELDVECTOR(ed, goal_fields.absmin);
	high = PRVM_EDICTFIELDVECTOR(ed, goal_fields.absmax);
	if (!(high[0] > low[0]) || !(high[1] > low[1]) || !(high[2] > low[2]))
		return;

	for (i = 0; i != 3; i++)
		point[i] = bound(low[i], origin[i], high[i]);
}

static void Strafe_Optimum(const recstate_t *state, float view_yaw, strafe_t *strafe)
{
	float angle;
	float turn;

	strafe->left     = 0.0f;
	strafe->right    = 0.0f;
	strafe->is_valid = false;
	if (!Strafe_Angle(state, &angle))
		return;

	turn             = angle - STRAFE_WISH_DEGREES;
	strafe->left     = Strafe_Wrap(state->velocity_yaw + turn - view_yaw);
	strafe->right    = Strafe_Wrap(state->velocity_yaw - turn - view_yaw);
	strafe->is_valid = true;
}

static qbool Strafe_Angle(const recstate_t *state, float *degrees)
{
	qbool is_ground = (state->bits & RECSTATE_GROUNDED) && !(state->bits & RECSTATE_SLICK);
	float wishspeed = is_ground ? cl.movevars_maxspeed : cl.movevars_maxairspeed;
	float accel     = is_ground ? cl.movevars_accelerate : cl.movevars_airaccelerate;
	float tic       = cl.movevars_ticrate;
	float speed     = state->speed;
	float gain;
	float ratio;

	if (!(tic > 0.0f) || !(wishspeed > 0.0f))
		return false;
	// Friction applies before acceleration within a ground tic.
	if (is_ground)
		speed -= max(speed, cl.movevars_stopspeed) * cl.movevars_friction * tic;
	if (!(speed > 0.0f))
		return false;

	gain  = min(accel * wishspeed * tic, wishspeed);
	ratio = (wishspeed - gain) / speed;
	if (ratio >= 1.0f)
		return false;

	*degrees = RAD2DEG(acosf(max(ratio, -1.0f)));
	return true;
}

static float Strafe_Wrap(float degrees)
{
	return degrees - 360.0f * floorf((degrees + 180.0f) / 360.0f);
}