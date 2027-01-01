/* The earlier Master Chiefs of the player's own copies (HALO2_PORT_CHIEF, chief_models.cpp). */

#ifndef PORT_CHIEF_MODELS_H
#define PORT_CHIEF_MODELS_H

/* before a read of a map file (tag_changes.cpp): a map's tags have arrived by then */
void chief_models_apply(void);

/* a read's file and offset, changed to the pack's where the location is one of the pack's */
void chief_models_read(HANDLE *file, dword *offset);

#endif
