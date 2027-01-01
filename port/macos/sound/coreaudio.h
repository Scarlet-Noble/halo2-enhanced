/* port/macos/sound/coreaudio.h declares the Mac entry in output.c's table.
   Start at open_wanted there for speaker selection and host_output.h for the writer's calls. */
#ifndef PORT_MACOS_SOUND_COREAUDIO_H
#define PORT_MACOS_SOUND_COREAUDIO_H
#include "../../sound/host_output.h"
extern const struct sound_host sound_coreaudio_host;
int sound_coreaudio_open(void);
unsigned sound_coreaudio_speakers(void);
#endif
