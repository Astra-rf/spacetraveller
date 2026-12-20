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
- **Joining up (walls, fences, tables):** write `{"at": [[0, 24]], "autotile": true}` and draw 16 pieces in a row from there. The piece number is the sum of the sides it joins: north 1, east 2, south 4, west 8. Tiles join when they have the same `joins` value in `data/tiles/`. Only tilesets with `"autotile": true` in `tilesets.json` do this. The same goes for the next five points. Other tilesets use the first picture.
- **Thick walls (rock, earth, stone brick):** add `"joins_unseen": true` so it also joins tiles the player has not seen yet.
- **Tall sprites:** write `{"at": [[8, 31]], "tall": true}`. The cell above that position holds the part that stands up over the tile behind.
- **Turning (chairs):** give the tile a `faces` list in `data/tiles/` and four positions: facing south, west, north and east.
- **See-through furniture:** give the tile a `floor`. The floor around it is drawn underneath, or that one if there is none.
- **Wall shadows:** tiles with `casts_shadow` darken the tiles below and to the right of them.
- **A look for a job:** add `<race>_<job>` under `creatures`, such as `human_guard`. Other jobs use the plain race.
- **Lying down:** add `<race>_downed` under `creatures`.
