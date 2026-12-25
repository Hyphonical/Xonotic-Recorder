// cl_reclog.h - Writer for the recorder's text log format, version 1.
#ifndef CL_RECLOG_H
#define CL_RECLOG_H

#include "cl_rec.h"
#include "cl_scan.h"

#define RECLOG_RATE_HZ  60

typedef struct reclog_sample_s
{
	recstate_t state;
	strafe_t   strafe;
	goal_t     goal;
	vec3_t     view;     // before the input
	vec3_t     cmd_view; // sent with the input
	double     dt;       // seconds since the previous sample, 0 after a gap
	float      forward;
	float      side;
	qbool      has_jumped;
	qbool      is_crouching;
}
reclog_sample_t;

qbool RecLog_Open(float min_speed);
qbool RecLog_IsOpen(void);
qbool RecLog_IsMap(const char *map);
void  RecLog_Sample(const reclog_sample_t *sample, const scan_ray_t *rays);
void  RecLog_Event(double time, const char *type, int value);
void  RecLog_Close(void);
void  RecLog_ClearFailure(void);

#endif
