/* port/macos/pass/shared.h: the variables the game and the port's C both reach by name.
   link_game.py reads the SHARED lines as text. host_bias.cpp includes them in the same order, even for names
   absent from a file, so both use the same slot for each variable. host/window.c reserves room for 16 slots of 4 KB. */
#define SHARED_AT 0x1f000000u
#define SHARED_ROOM 0x10000u
SHARED("D3D__pDevice")
SHARED("D3D__RenderState")
SHARED("D3D__TextureState")
SHARED("D3D__DirtyFlags")
SHARED("D3DSIMPLERENDERSTATEENCODE")
SHARED("?m_PushSegmentSize@CDevice@D3D@@2KA")
SHARED("g_sound_processor_restart_count")
SHARED("port_xdevice_gamepad")
SHARED("port_xdevice_memory_unit")
SHARED("port_xdevice_voice_headphone")
SHARED("port_xdevice_voice_microphone")
