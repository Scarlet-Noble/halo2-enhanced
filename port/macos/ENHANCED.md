# Halo 2 Enhanced

"Halo 2 Enhanced.app" is the Mac port with choices of the picture and the frame rate. It is built like the port
([README](README.md)) and keeps its saves and settings in `~/Library/Application Support/Halo 2 Enhanced`. On its first
start it copies the saves of "Halo 2 Port", if there are any, and never writes to them.

A window comes before the game. `open -a "Halo 2 Enhanced" --args --options` shows it also where it was switched off.

| Preset | Picture | Frames a second | Shading |
| --- | --- | --- | --- |
| OG Xbox | 640 by 480 | 30 | exact |
| Sharper | 1920 by 1440 | 60 | faster |
| Custom | any of the choices | 30, 60 or 120 | faster with a larger picture, else exact |

- **OG Xbox** leaves out every setting that would change the game's picture or play, whatever `options.txt` says
  (`app/launch.sh`). It is the preset of a first start.
- **A larger picture** is drawn larger still (4 times the Xbox's for 1080 lines, 6 times for 1440 and 2160) and averaged
  down, which smooths the edges. It is shaded in the faster way ([the lighter way](../graphics/docs/shaders.md)), so
  colours can differ slightly from the Xbox's.
- **Letters, logos and the display** are small pictures made for the Xbox's 640 by 480. In a larger picture they get
  clean edges ([how](../graphics/docs/shaders.md#small-pictures-drawn-large)). The films keep their own size.
- **60 or 120 frames a second** changes only what is shown. The game's own steps stay at 30 a second, and network games are
  shown at 30. With 120 the menus stay at 60, and a display that shows fewer than 120 gets 60.

| Setting in `options.txt` | Values | Without it |
| --- | --- | --- |
| `HALO2_PORT_PRESET` | `xbox`, `sharper`, `custom` | the window works it out from the others |
| `HALO2_PORT_PICTURE` | `1080`, `1440`, `2160` | the Xbox's picture |
| `HALO2_PORT_CLEAN_LETTERS` | `0`: letters and logos as the card enlarges them | clean edges |
| `HALO2_PORT_FRAME_RATE` | `60`, `120` | 30 |
| `HALO2_PORT_ASK_OPTIONS` | `0`: the game starts without the window | the window comes first |
