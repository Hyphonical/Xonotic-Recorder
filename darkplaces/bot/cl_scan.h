// cl_scan.h - World-only ray fan shared by the recorder and the debug view.
#ifndef CL_SCAN_H
#define CL_SCAN_H

#include "cl_rec.h"

#define SCAN_COLUMNS    25
#define SCAN_ROWS       11
#define SCAN_RAYS       (SCAN_COLUMNS * SCAN_ROWS)
#define SCAN_MAX_RANGE  2048.0f // qu
#define SCAN_D_MIN      64.0f   // qu at which inverse depth is one half

#define SCAN_SOLID   0x01
#define SCAN_SLICK   0x02
#define SCAN_HAZARD  0x04
#define SCAN_WATER   0x08
#define SCAN_HIT     0x10
#define SCAN_SKY     0x20

typedef struct scan_ray_s
{
	vec3_t end;      // world space
	vec3_t normal;   // velocity frame, zero unless SCAN_HIT
	float  distance; // qu
	int    flags;    // SCAN_* bits
}
scan_ray_t;

void    Scan_Init(void);
void    Scan_Trace(const vec3_t eye, float yaw_degrees, scan_ray_t *rays);
float   Scan_ColumnDegrees(int column);
float   Scan_RowDegrees(int row);
trace_t Scan_Line(const vec3_t start, const vec3_t end);
void    ScanDraw_Rays(const vec3_t eye, const scan_ray_t *rays);
void    ScanDraw_Markers(const recstate_t *state, const goal_t *goal);

#endif
