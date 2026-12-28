/* 60 or 120 pictures a second in a level (HALO2_PORT_FRAME_RATE, frame_rate.cpp). */

#ifndef PORT_FRAME_RATE_H
#define PORT_FRAME_RATE_H

/* graphics_device.c: 30, 60 or 120 */
extern "C" int __cdecl port_frame_rate(void);

/* the part of a step of the world that one picture lasts: a half at 60 a second, a quarter at 120, and 1 at the console's */
float port_picture_share(void);

/* the seconds of all pictures so far */
double port_picture_clock(void);

/* with 120 a second: waits for the picture's end by halves of a blank (blank_wait.cpp). False: the game's own wait is due */
bool port_wait_by_halves(void);

/* around the showing of a level's picture (held_frames.cpp): it stays half a blank and not a whole one */
void port_pace_by_halves(bool begin);

#endif
