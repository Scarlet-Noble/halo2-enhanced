/* The player's field of view (HALO2_PORT_FIELD_OF_VIEW, field_of_view.cpp). */

#ifndef PORT_FIELD_OF_VIEW_H
#define PORT_FIELD_OF_VIEW_H

/* graphics_view.c */
extern "C" int __cdecl port_view_degrees(void);
extern "C" void __cdecl port_view_step(int way, int around);

/* around the drawing of a picture (held_frames.cpp) */
void port_field_of_view_begin(void);
void port_field_of_view_end(void);

#endif
