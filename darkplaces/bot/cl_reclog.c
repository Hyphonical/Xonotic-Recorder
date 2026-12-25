// cl_reclog.c - Writes one recording per map into recordings/.
//
// The player sees nothing unless a write fails, which stops recording until
// cl_rec is turned off and on again. Existing files are never overwritten:
// the name carries a one-second timestamp, and a collision just retries on
// the next second. FS_OpenRealFile creates the recordings/ directory in
// write mode (fs.c:2914-2917). Sys_TimeString fills a caller buffer and
// returns its length (sys.h:205). Lines are built in C, so QuakeC string
// limits do not apply.
//
// Rules: append-only; a write failure is the one visible error.

#include "quakedef.h"
#include "cl_reclog.h"
#include "mods.h"

// ── Constants ────────────────────────────────────────────────────────────────
#define RECLOG_LINE_BYTES  16384  // a worst-case sample is near 6500
#define RECLOG_INVERSE     999.0f // inverse depth at distance zero
#define RECLOG_NORMAL      100.0f // normal components are stored in hundredths

#define RECLOG_PRINT(...) RecLog_Advance(dpsnprintf(reclog_line + reclog_length, \
	sizeof(reclog_line) - reclog_length, __VA_ARGS__))

// ── Statics ──────────────────────────────────────────────────────────────────
static qfile_t *reclog_file;
static char     reclog_map[MAX_QPATH];
static char     reclog_line[RECLOG_LINE_BYTES];
static size_t   reclog_length;
static qbool    reclog_has_failed;

static void RecLog_Header(float min_speed);
static void RecLog_Angles(const char *name, int count, float (*degrees)(int));
static void RecLog_Scan(const scan_ray_t *rays);
static void RecLog_Ray(const scan_ray_t *ray);
static void RecLog_Advance(int written);
static void RecLog_Flush(void);

// ── Functions ────────────────────────────────────────────────────────────────
qbool RecLog_Open(float min_speed)
{
	char path[MAX_QPATH];
	char stamp[MAX_QPATH];

	if (reclog_has_failed)
		return false;

	Sys_TimeString(stamp, sizeof(stamp), "%Y-%m-%d_%H-%M-%S"); // sys.h:205: fills a caller buffer
	dpsnprintf(path, sizeof(path), "recordings/%s_%s.log", stamp, cl.worldbasename);
	// The next second yields a new name, so waiting is enough.
	if (FS_FileExists(path))
		return false;

	reclog_file = FS_OpenRealFile(path, "wb", false);
	if (!reclog_file)
	{
		reclog_has_failed = true;
		Con_Printf("cl_rec: cannot create %s, recording stopped\n", path);
		return false;
	}

	dp_strlcpy(reclog_map, cl.worldbasename, sizeof(reclog_map));
	RecLog_Header(min_speed);
	return reclog_file != NULL;
}

qbool RecLog_IsOpen(void)
{
	return reclog_file != NULL;
}

qbool RecLog_IsMap(const char *map)
{
	return !strcmp(reclog_map, map);
}

void RecLog_Sample(const reclog_sample_t *sample, const scan_ray_t *rays)
{
	const recstate_t *s = &sample->state;

	if (!reclog_file)
		return;

	RECLOG_PRINT("T;%.4f;%.4f;", cl.time, sample->dt);
	RECLOG_PRINT("%.2f;%.2f;%.2f;", s->origin[0], s->origin[1], s->origin[2]);
	RECLOG_PRINT("%.2f;%.2f;%.2f;", s->velocity[0], s->velocity[1], s->velocity[2]);
	RECLOG_PRINT("%.4f;%.4f;", sample->view[PITCH], sample->view[YAW]);
	RECLOG_PRINT("%.4f;%.4f;", sample->cmd_view[PITCH], sample->cmd_view[YAW]);
	RECLOG_PRINT("%.0f;%.0f;", sample->forward, sample->side);
	RECLOG_PRINT("%d;%d;%d;", sample->has_jumped, sample->is_crouching, s->bits);
	RECLOG_PRINT("%.4f;%.4f;", sample->strafe.left, sample->strafe.right);
	RECLOG_PRINT("%d;", sample->strafe.is_valid);
	RECLOG_PRINT("%.2f;%.2f;", sample->goal.point[0], sample->goal.point[1]);
	RECLOG_PRINT("%.2f;%d;", sample->goal.point[2], sample->goal.is_valid);
	RecLog_Scan(rays);
	RecLog_Flush();
}

void RecLog_Event(double time, const char *type, int value)
{
	if (!reclog_file)
		return;

	RECLOG_PRINT("E;%.4f;%s;%d\n", time, type, value);
	RecLog_Flush();
}

void RecLog_Close(void)
{
	if (!reclog_file)
		return;

	FS_Close(reclog_file);
	reclog_file = NULL;
}

void RecLog_ClearFailure(void)
{
	reclog_has_failed = false;
}

// ── Helpers ──────────────────────────────────────────────────────────────────
static void RecLog_Header(float min_speed)
{
	char stamp[MAX_QPATH];

	RECLOG_PRINT("{\"format\":1,\"map\":\"%s\",", reclog_map);
	Sys_TimeString(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%S");
	RECLOG_PRINT("\"started\":\"%s\",", stamp);
	RECLOG_PRINT("\"rate_hz\":%d,\"min_speed\":%g,", RECLOG_RATE_HZ, min_speed);

	RECLOG_PRINT("\"scanner\":{");
	RecLog_Angles("column_angles", SCAN_COLUMNS, Scan_ColumnDegrees);
	RecLog_Angles("row_angles", SCAN_ROWS, Scan_RowDegrees);
	RECLOG_PRINT("\"max_range\":%g,\"d_min\":%g},", SCAN_MAX_RANGE, SCAN_D_MIN);

	RECLOG_PRINT("\"physics\":{\"sv_maxspeed\":%g,", cl.movevars_maxspeed);
	RECLOG_PRINT("\"sv_maxairspeed\":%g,", cl.movevars_maxairspeed);
	RECLOG_PRINT("\"sv_accelerate\":%g,", cl.movevars_accelerate);
	RECLOG_PRINT("\"sv_airaccelerate\":%g,", cl.movevars_airaccelerate);
	RECLOG_PRINT("\"sv_airstrafeaccelerate\":%g,", cl.movevars_airstrafeaccelerate);
	RECLOG_PRINT("\"sv_aircontrol\":%g,", cl.movevars_aircontrol);
	RECLOG_PRINT("\"sv_friction\":%g,", cl.movevars_friction);
	RECLOG_PRINT("\"sv_gravity\":%g,", cl.movevars_gravity);
	RECLOG_PRINT("\"sv_jumpvelocity\":%g}}\n", cl.movevars_jumpvelocity);
	RecLog_Flush();
}

static void RecLog_Angles(const char *name, int count, float (*degrees)(int))
{
	int i;

	RECLOG_PRINT("\"%s\":[", name);
	for (i = 0; i != count; i++)
		RECLOG_PRINT("%s%.4f", i ? "," : "", degrees(i));
	RECLOG_PRINT("],");
}

static void RecLog_Scan(const scan_ray_t *rays)
{
	int i;

	for (i = 0; i != SCAN_RAYS; i++)
	{
		if (i)
			RECLOG_PRINT("|");
		RecLog_Ray(&rays[i]);
	}
	RECLOG_PRINT("\n");
}

static void RecLog_Ray(const scan_ray_t *ray)
{
	float inverse = 0.0f;

	if (ray->flags & SCAN_HIT)
		inverse = RECLOG_INVERSE * SCAN_D_MIN / (ray->distance + SCAN_D_MIN);

	// Integers, because %.0f prints small negative normals as -0.
	RECLOG_PRINT("%d,%d,%d,%d,%02X", (int)lrintf(inverse),
		(int)lrintf(ray->normal[0] * RECLOG_NORMAL),
		(int)lrintf(ray->normal[1] * RECLOG_NORMAL),
		(int)lrintf(ray->normal[2] * RECLOG_NORMAL), (unsigned)ray->flags);
}

static void RecLog_Advance(int written)
{
	// dpsnprintf returns -1 on truncation; a full buffer is caught by Flush.
	reclog_length = (written >= 0) ? reclog_length + written : sizeof(reclog_line);
}

static void RecLog_Flush(void)
{
	size_t length = reclog_length;

	reclog_length = 0;
	if (!(length >= sizeof(reclog_line))
		&& FS_Write(reclog_file, reclog_line, length) == (fs_offset_t)length)
		return;

	reclog_has_failed = true;
	Con_Printf("cl_rec: write failed, recording stopped\n");
	RecLog_Close();
}