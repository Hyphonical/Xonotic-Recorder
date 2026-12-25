// cl_rec.h - Movement recorder: player snapshot, race state, goal, strafe optimum.
//
// Rec_Init, Rec_Frame and Rec_Draw are the only entry points. The shared types
// below are the recorder's internal snapshot format, also used by the log writer
// in cl_reclog.h. The contract for how the snapshot is read lives in cl_rec.c.
#ifndef CL_REC_H
#define CL_REC_H

#define RECSTATE_GROUNDED  0x01
#define RECSTATE_CROUCHED  0x02
#define RECSTATE_SLICK     0x04
#define RECSTATE_WATER     0x08

typedef struct recstate_s
{
	vec3_t origin;
	vec3_t velocity;
	vec3_t eye;          // origin plus view height
	float  speed;        // horizontal, qu/s
	float  velocity_yaw; // degrees
	int    health;
	int    bits;         // RECSTATE_* bits
	qbool  has_origin;   // false when no source gave a position
}
recstate_t;

typedef struct recgame_s
{
	float spectatee;       // 0 while playing
	float checkpoint;      // index of the last checkpoint hit
	float checkpoint_time; // CSQC time of that hit
	float lap_time;        // CSQC time the run started, 0 when cleared
}
recgame_t;

typedef struct strafe_s
{
	float left;  // degrees to turn from the view yaw, + is left
	float right; // degrees to turn from the view yaw, + is left
	qbool is_valid;
}
strafe_t;

typedef struct goal_s
{
	vec3_t point; // world space
	qbool  is_valid;
}
goal_t;

void Rec_Init(void);
void Rec_Frame(void);
void Rec_Draw(void);

#endif