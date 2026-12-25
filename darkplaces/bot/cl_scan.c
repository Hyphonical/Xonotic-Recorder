// cl_scan.c - Traces the 25 x 11 ray fan around the player's velocity direction,
// and projects the hits onto the screen in the debug view.
//
// The fan is level with the world, dense in the middle, and ordered bottom to
// top, then right to left. The player sees a dot per hit, colored by surface:
// white solid, cyan slick, red hazard, blue water. Ray lines start at the eye,
// so they show only in third person (chase_active 1). Yellow is the velocity
// direction, green the goal.
//
// CL_TraceLine has the 13-argument form in cl_collision.h:14, and trace_t
// carries hitsupercontents and hitq3surfaceflags (collision.h:58-60). The
// final hitsurfaces argument must be true or the surface flags stay zero
// (collision.c:1856,1875). Sky is a miss to the model, so it carries no hit bit.
//
// Rules: world geometry only, read-only; the debug view only draws.

#include "quakedef.h"
#include "cl_collision.h"
#include "cl_scan.h"
#include "mods.h"
#include "cl_rec.h"

// ── Constants ────────────────────────────────────────────────────────────────
#define SCAN_HALF_COLUMNS  12
#define SCAN_LEVEL_ROW     5
#define SCAN_FOV_DEGREES   90.0f // to each side
#define SCAN_UP_DEGREES    25.0f
#define SCAN_DOWN_DEGREES  65.0f
#define SCAN_COLUMN_FOCUS  1.8f
#define SCAN_ROW_FOCUS     1.4f
#define SCAN_CONTENTS      (SUPERCONTENTS_SOLID | SUPERCONTENTS_PLAYERCLIP | SUPERCONTENTS_WATER \
	| SUPERCONTENTS_SLIME | SUPERCONTENTS_LAVA | SUPERCONTENTS_SKY)

#define SCANDRAW_NEAR_UNITS     4.0f   // qu, points closer than this are not projected
#define SCANDRAW_DOT_PIXELS     3.0f
#define SCANDRAW_GOAL_PIXELS    8.0f
#define SCANDRAW_LINE_PIXELS    1.0f
#define SCANDRAW_LINE_ALPHA     0.3f
#define SCANDRAW_HEADING_UNITS  128.0f // qu

// ── Statics ──────────────────────────────────────────────────────────────────
static vec3_t scan_directions[SCAN_RAYS]; // velocity frame, +x forward, +y left

static int   Scan_Flags(const trace_t *trace);
static void  Scan_Cast(const vec3_t eye, const vec3_t direction, const vec2_t yaw, scan_ray_t *ray);
static qbool ScanDraw_Project(const vec3_t world, float *screen);
static void  ScanDraw_Line(const vec3_t from, const vec3_t to, const vec3_t color);
static void  ScanDraw_Dot(const vec3_t world, float size, const vec3_t color);
static void  ScanDraw_Color(int flags, vec3_t color);

// ── Functions ────────────────────────────────────────────────────────────────
void Scan_Init(void)
{
	int   i;
	float azimuth;
	float elevation;
	for (i = 0; i != SCAN_RAYS; i++)
	{
		azimuth   = DEG2RAD(Scan_ColumnDegrees(i % SCAN_COLUMNS));
		elevation = DEG2RAD(Scan_RowDegrees(i / SCAN_COLUMNS));

		scan_directions[i][0] = cosf(elevation) * cosf(azimuth);
		scan_directions[i][1] = cosf(elevation) * sinf(azimuth);
		scan_directions[i][2] = sinf(elevation);
	}
}

void Scan_Trace(const vec3_t eye, float yaw_degrees, scan_ray_t *rays)
{
	vec2_t yaw; // cosine, sine
	int    i;

	yaw[0] = cosf(DEG2RAD(yaw_degrees));
	yaw[1] = sinf(DEG2RAD(yaw_degrees));

	for (i = 0; i != SCAN_RAYS; i++)
		Scan_Cast(eye, scan_directions[i], yaw, &rays[i]);
}

float Scan_ColumnDegrees(int column)
{
	float t = (float)(column - SCAN_HALF_COLUMNS) / SCAN_HALF_COLUMNS;

	return copysignf(SCAN_FOV_DEGREES * powf(fabsf(t), SCAN_COLUMN_FOCUS), t);
}

float Scan_RowDegrees(int row)
{
	float t     = (float)(row - SCAN_LEVEL_ROW) / SCAN_LEVEL_ROW;
	float limit = (t >= 0.0f) ? SCAN_UP_DEGREES : SCAN_DOWN_DEGREES;

	return copysignf(limit * powf(fabsf(t), SCAN_ROW_FOCUS), t);
}

trace_t Scan_Line(const vec3_t start, const vec3_t end)
{
	// hitsurfaces true: the slick and sky surface flags are only filled then (collision.c:1856).
	return CL_TraceLine(start, end, MOVE_WORLDONLY, NULL, SCAN_CONTENTS, 0, 0, 0.0f,
		false, false, NULL, false, true);
}

void ScanDraw_Rays(const vec3_t eye, const scan_ray_t *rays)
{
	vec3_t color;
	int    i;

	for (i = 0; i != SCAN_RAYS; i++)
	{
		if (!(rays[i].flags & SCAN_HIT))
			continue;

		ScanDraw_Color(rays[i].flags, color);
		ScanDraw_Line(eye, rays[i].end, color);
		ScanDraw_Dot(rays[i].end, SCANDRAW_DOT_PIXELS, color);
	}
}

void ScanDraw_Markers(const recstate_t *state, const goal_t *goal)
{
	static const vec3_t yellow = {1.0f, 1.0f, 0.0f};
	static const vec3_t green  = {0.0f, 1.0f, 0.0f};
	vec3_t              ahead;

	VectorCopy(state->origin, ahead);
	ahead[0] += cosf(DEG2RAD(state->velocity_yaw)) * SCANDRAW_HEADING_UNITS;
	ahead[1] += sinf(DEG2RAD(state->velocity_yaw)) * SCANDRAW_HEADING_UNITS;
	ScanDraw_Line(state->origin, ahead, yellow);
	ScanDraw_Dot(ahead, SCANDRAW_DOT_PIXELS, yellow);

	if (goal->is_valid)
		ScanDraw_Dot(goal->point, SCANDRAW_GOAL_PIXELS, green);
}

// ── Helpers ──────────────────────────────────────────────────────────────────
static void Scan_Cast(const vec3_t eye, const vec3_t direction, const vec2_t yaw,
	scan_ray_t *ray)
{
	vec3_t  world;
	vec3_t  end;
	trace_t trace;

	world[0] = direction[0] * yaw[0] - direction[1] * yaw[1];
	world[1] = direction[0] * yaw[1] + direction[1] * yaw[0];
	world[2] = direction[2];
	VectorMA(eye, SCAN_MAX_RANGE, world, end);

	trace         = Scan_Line(eye, end);
	ray->flags    = Scan_Flags(&trace);
	ray->distance = trace.fraction * SCAN_MAX_RANGE;
	VectorMA(eye, ray->distance, world, ray->end);

	VectorClear(ray->normal);
	if (!(ray->flags & SCAN_HIT))
		return;

	ray->normal[0] = trace.plane.normal[0] * yaw[0] + trace.plane.normal[1] * yaw[1];
	ray->normal[1] = trace.plane.normal[1] * yaw[0] - trace.plane.normal[0] * yaw[1];
	ray->normal[2] = trace.plane.normal[2];
}

static int Scan_Flags(const trace_t *trace)
{
	int flags = SCAN_HIT;

	if (trace->fraction >= 1.0f)
		return 0;
	// Sky is a miss to the model, so it must not carry the hit bit.
	if ((trace->hitsupercontents & SUPERCONTENTS_SKY) || (trace->hitq3surfaceflags & Q3SURFACEFLAG_SKY))
		return SCAN_SKY;

	if (trace->hitsupercontents & (SUPERCONTENTS_SOLID | SUPERCONTENTS_PLAYERCLIP))
		flags |= SCAN_SOLID;
	if (trace->hitq3surfaceflags & Q3SURFACEFLAG_SLICK)
		flags |= SCAN_SLICK;
	if (trace->hitsupercontents & (SUPERCONTENTS_SLIME | SUPERCONTENTS_LAVA))
		flags |= SCAN_HAZARD;
	if (trace->hitsupercontents & SUPERCONTENTS_WATER)
		flags |= SCAN_WATER;

	return flags;
}

static qbool ScanDraw_Project(const vec3_t world, float *screen)
{
	vec3_t forward;
	vec3_t left;
	vec3_t up;
	vec3_t origin;
	vec3_t delta;
	float  depth;

	Matrix4x4_ToVectors(&r_refdef.view.matrix, forward, left, up, origin);
	VectorSubtract(world, origin, delta);
	depth = DotProduct(delta, forward);
	if (!(depth >= SCANDRAW_NEAR_UNITS))
		return false;

	screen[0] = 0.5f * vid_conwidth.integer
		* (1.0f - DotProduct(delta, left) / (depth * r_refdef.view.frustum_x));
	screen[1] = 0.5f * vid_conheight.integer
		* (1.0f - DotProduct(delta, up) / (depth * r_refdef.view.frustum_y));
	return true;
}

static void ScanDraw_Line(const vec3_t from, const vec3_t to, const vec3_t color)
{
	float a[2];
	float b[2];

	if (!ScanDraw_Project(from, a) || !ScanDraw_Project(to, b))
		return;

	DrawQ_Line(SCANDRAW_LINE_PIXELS, a[0], a[1], b[0], b[1],
		color[0], color[1], color[2], SCANDRAW_LINE_ALPHA, 0);
}

static void ScanDraw_Dot(const vec3_t world, float size, const vec3_t color)
{
	float at[2];

	if (!ScanDraw_Project(world, at))
		return;

	DrawQ_Fill(at[0] - size * 0.5f, at[1] - size * 0.5f, size, size,
		color[0], color[1], color[2], 1.0f, 0);
}

static void ScanDraw_Color(int flags, vec3_t color)
{
	if (flags & SCAN_HAZARD)
		VectorSet(color, 1.0f, 0.2f, 0.2f);
	else if (flags & SCAN_WATER)
		VectorSet(color, 0.2f, 0.4f, 1.0f);
	else if (flags & SCAN_SLICK)
		VectorSet(color, 0.2f, 1.0f, 1.0f);
	else
		VectorSet(color, 1.0f, 1.0f, 1.0f);
}
