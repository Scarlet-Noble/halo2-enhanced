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
- **60 or 120 frames a second** changes only what is shown. The game's own steps stay at 30 a second, and network games are
  shown at 30. With 120 the menus stay at 60, and a display that shows fewer than 120 gets 60.

- **The field of view** is a row of the campaign's pause menu: 70 (the Xbox's) to 110, left and right change it. Only the
  drawing knows of it: aiming, saves and network games stay as they are. Cutscenes keep their own view and scopes their
  magnification. "OG Xbox" has no such row.

- **The gun and arms** keep the Xbox's size however wide the view is. "Gun FOV" in the options window draws them larger
  or smaller (`HALO2_PORT_GUN_FIELD_OF_VIEW`, 50 to 110, or `same` as the view).
- **Stencil shadows**, off until chosen, are shadows with sharp edges that fall on the level, on other characters and on
  the character itself, in cutscenes too. Scenery and objects cast them, and gunfire and explosions throw them from the
  level's walls. The Xbox's are soft and fall on the level alone. "OG Xbox" and "Sharper" keep the Xbox's. The method is
  shadow volumes; ideas for it came from id Software's released source of Doom 3 (GPL-3.0).
- **Brighter gunfire**, off until chosen: gunfire, grenades and explosions light further around them and shine on metal,
  plasma shots light what they pass, and the red lamps that turn on Cairo Station's walls cast shadows.
- **Draw distance**, off until chosen: objects are seen from further away, with their shadows.
- **Earlier Master Chiefs**, the finished one until chosen: the Mark V of the 2003 build or the Mark VI of the E3 demo,
  body and arms. The app has nothing of either, so their entries in the window can be chosen only once you have made the
  packs from your own copies of both and of the game (unpacked: after a disc image, it is the folder `game` beside
  `options.txt`):

      python3 -I "/Applications/Halo 2 Enhanced.app/Contents/Resources/chief_models.py" --game GAME --beta BUILD2003 --e3 DEMO

| Setting in `options.txt` | Values | Without it |
| --- | --- | --- |
| `HALO2_PORT_PRESET` | `xbox`, `sharper`, `custom` | the window works it out from the others |
| `HALO2_PORT_PICTURE` | `1080`, `1440`, `2160` | the Xbox's picture |
| `HALO2_PORT_FRAME_RATE` | `60`, `120` | 30 |
| `HALO2_PORT_FIELD_OF_VIEW` | `70` to `110`: the view before one is chosen in the pause menu | 70 |
| `HALO2_PORT_STENCIL_SHADOWS` | `1`: stencil shadows | the Xbox's shadows |
| `HALO2_PORT_MUZZLE_LIGHT` | `1`: brighter gunfire, plasma shots, Cairo's lamps | the Xbox's lights |
| `HALO2_PORT_DRAW_DISTANCE` | `1` to `8` times as far (the window's box: `4`) | the Xbox's distances |
| `HALO2_PORT_LEAN` | `1`: lean round a corner with D-pad left and right (the arrow keys) | no leaning |
| `HALO2_PORT_RIFLE` | `single`: in the campaign the battle rifle fires one shot for each pull | bursts of three |
| `HALO2_PORT_CHIEF` | `markv` or `2003`: an earlier Master Chief, from a pack of your own copies (below) | the finished game's |
| `HALO2_PORT_ASK_OPTIONS` | `0`: the game starts without the window | the window comes first |
