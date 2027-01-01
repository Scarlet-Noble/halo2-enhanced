/* port/runtime/windows/settings_launcher.h: the first screen of halo2-settings.exe, with what most players change and a
   button that starts the game (settings_launcher.c). The window with every page (settings_window.c) stays hidden behind
   it and holds the values: the first screen reads them from its controls, puts changes into them and has them saved. */
#ifndef PORT_RUNTIME_SETTINGS_LAUNCHER_H
#define PORT_RUNTIME_SETTINGS_LAUNCHER_H

#include "settings_window_calls.h"

/* Creates the first screen, not yet shown. Returns its window, or NULL where Windows makes none. */
void *port_launcher_make(void *instance);
/* Returns 1 if the first screen is where the setting NAME is changed. */
int port_launcher_shows(const char *name);
/* Shows what the controls hold now, then the first screen with the keyboard on it. */
void port_launcher_show(void);
/* Shows what the controls hold now. */
void port_launcher_refresh(void);

/* The first screen calls these functions in settings_window.c. */

/* Returns 1 if the window has a control for the setting NAME, or 0 where the game's table has none. */
int port_launcher_has(const char *name);
/* The value that counts for the setting NAME as its control has it: the game's own where the player has set none. The
   caller frees it. */
char *port_launcher_value(const char *name);
/* Put VALUE into the control of the setting NAME. */
void port_launcher_put(const char *name, const char *value);
/* Writes what was put into the controls. Returns 1 on success, or 0 after saying why not. */
int port_launcher_save(void);
/* Reads the file again. */
void port_launcher_reread(void);
/* Puts the window with every page in the first screen's place, on the page of keys where KEYS is 1. */
void port_launcher_advanced(int keys);
/* Saves, starts the game and ends the program. */
void port_launcher_play(void);
/* Ends the program. */
void port_launcher_quit(void);

#endif
