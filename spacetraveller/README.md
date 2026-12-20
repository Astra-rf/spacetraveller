# spacetraveller
 
## Credits
Urizen 1Bit Tileset by vurmux
https://vurmux.itch.io/urizen-onebit-tileset

Godot-cpp by Godot Engine contributors
https://github.com/godotengine/godot-cpp

## Sprites

Each tileset is one small image in `gfx/`, listed in `data/tilesets/tilesets.json`.
They all share one layout: `data/tilesets/sprites.json` gives the column and row of every
sprite, counted from 0 at the top left, under the id of the thing it belongs to.
Sprites are 20 to a row with a 1 pixel gap around each one.

- **Add a sprite:** draw it in a free spot on each sheet and add one line to `sprites.json`. Until then the thing is drawn as a pink "?".
- **Move a sprite:** change its line.
- **Several looks:** list several positions, as `grass` does. List one twice to see it twice as often.
- **A look for a job:** add `<race>_<job>` under `creatures`, such as `human_guard`. Other jobs use the plain race.
- **Lying down:** add `<race>_downed` under `creatures`.
