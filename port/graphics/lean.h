/* Leaning with the D-pad (HALO2_PORT_LEAN, lean.cpp). */

#ifndef PORT_LEAN_H
#define PORT_LEAN_H

/* before the player's action of a picture is made (frame_rate_controls.cpp) */
void port_lean_turn_view(long user_index, real seconds);

/* around the drawing of a picture (held_frames.cpp) */
void port_lean_tilt_begin(void);
void port_lean_tilt_end(void);

#endif
