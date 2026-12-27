/* The places between two steps of the world, for 60 pictures a second (frame_rate_poses.cpp).
   Without HALO2_PORT_FRAME_RATE=60 these do nothing. */

#ifndef PORT_FRAME_RATE_POSES_H
#define PORT_FRAME_RATE_POSES_H

/* before the steps of a picture (frame_rate_controls.cpp) */
void port_poses_note(void);

/* around the drawing of a picture (held_frames.cpp) */
void port_poses_begin(void);
void port_poses_end(void);

#endif
