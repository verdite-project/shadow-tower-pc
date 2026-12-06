# The automap

A floor plan of the area the player is in, built from the area's own collision model and map blocks, drawn
over the game as a full map and a corner minimap. It follows KF4 holyland's automap mod (`port/overlay/automap_view.cpp`,
`game/automap.c` there). The plan, the milestones and the owner's decisions are in the automap plan (M0 to M7).

The decomp stays as it is. The map only reads the game's memory, from the host's side at the vblank, and never
writes it.

## Data

These are the facts the map is built on, from the decomp at its pin (`decomp/`, paths relative to it). The numbers
were checked on the retail disc (USA) with `--automap-dump`.

### Areas and blocks

- There are 36 areas: 0-6, 8-15, 17, 18, 20, 21, 23-28, 30, 32, 33, 37, 38, 40, 41 and 44-47.
  - Areas 0, 40 and 41 are the stairwell. All three run area 0's overlay (`FDAT_002.BIN`), so the overlay
    installed (`port_overlay_area`) does not name the area. `area_state.area` does.
  - Areas 44-47 are the shops.
- **Map blocks.** An area is at most 512 map blocks: `MapBlock vis_records[512]` (`include/game/world/vis.h`).
  - Each record is 12 bytes: `part` at 0, `turn` at 3 (bits 0-1), `zone` at 7, `cell_x`/`cell_y`/`cell_z` at
    8-10, `y_offset` at 11.
  - Unused records have cell (255, 0, 0). The areas use 1 to 508 of the 512.
- **Block origin** (`collision_source_positions`, `src/game/world/vis_sources.c:71-80`):
  - x = `cell_x << 12`
  - y = `(cell_y << 12) + ((y_offset - 128) << 7)`
  - z = `cell_z << 12`
- **Units.** A cell is 4096 units, and y grows downward.
- **Size.** Measured across all 36 areas, the blocks span cells x 38-101 and z 45-88. The biggest area (23) is
  about 177,000 by 137,000 units.
- **Where the records come from.** FDAT.T member `area * 10 + 1` (0xF800 bytes) holds the records at offset 0.
  Then come 512 source masks of 64 bytes and 3 × 128 axis masks. `area_load_update` copies the member verbatim
  (`src/game/area/area_load.c:600`).

### The collision model

- **Where it is.** FDAT.T member `world * 10 + 5` is read straight into `area_collision_buffer` (0x9800 bytes,
  `area_load.c:731`).
  - No pointers are fixed up: every offset in it counts from the file's start + 12.
  - The world is the area itself whenever a warp loads an area (`area_request_load(area, area, ...)`).
  - On the disc the members are 12 to 39 KB.
- **The file.** It is an ordinary model file (`world_draw` can draw it: `world_state.draw_collision`).
  - A 12-byte header comes first.
  - Then come the 40-byte `CollisionPart` headers, indexed by `MapBlock.part` (`vis.h:122-137`, the same record
    as `MeshHeader`).
- **A part's faces** come after its four render face lists, in this order (`collision.c:131-135`):

  | List | Bytes each | Count field |
  |---|---|---|
  | FT3 | 20 | `n18` |
  | FT4 | 28 | `n1c` |
  | GT3 | 24 | `n1a` |
  | GT4 | 32 | `n1e` |

  Then come `n_tris` `CollisionTri` (12 bytes) and `n_quads` `CollisionQuad` (16 bytes).
- **A face record:** `push_x`, `push_z`, `u16 flags`, `u16 normal`, `u16 v[3 or 4]`.
  - A vertex is the `SVECTOR` at `part.vertices + v` (v is a byte offset).
  - Its coordinates are relative to the block's origin: about -2048 to 2048 in x and z, and up to -4096 in y
    (up).
  - A quad's triangles are (0, 1, 2) and (1, 3, 2).
- **The turn.** A vertex is turned by `quarter_turn_matrices[turn & 3]` (`src/game/core/tables.c:48-53`), then
  moved to the block's origin:

  | Turn | x' | z' |
  |---|---|---|
  | 0 | x | z |
  | 1 | -z | x |
  | 2 | -x | -z |
  | 3 | z | -x |

### Face flags (`collision_test_triangles`, `src/game/collision/collision.c:205-290`)

Floor, wall and ceiling are decided by the flag bits alone (1, 2 and 4). A face can carry more than one.

| Bit | Meaning | On the map |
|---|---|---|
| 1 | floor | a floor layer |
| 2 | wall | wall spans; a floor with a wall rising from it is drawn as wall |
| 4 | ceiling | ignored |
| 0x10, 0x20 | footstep sounds 1 and 2 (`play_footstep_sound`, `src/game/sound/sound.c:42-55`) | plain floor |
| 0x40 | water surface (`player_update_submersion`, `src/game/player/player_status.c:50-56`) | water |
| 0x80 | fire floor: 150 fire damage (`src/game/player/player_update.c:673-678`) | fire |
| 0x100 | poison floor (`player_update.c:661-665`) | poison |
| 0x200 | acid floor or pool: `STATUS_FLOOR_HIT`, `SOUND_FLOOR_DAMAGE`, wears the boots (`player_update.c:667-750`) | hurt (acid) |
| 0x400 | not a solid floor: its kinds count, it is never stood on (`collision.c:257-260`) | a surface: its kind goes to the floors under it |
| 0x800 | safe patch: clears fire, poison and acid (`collision.c:225-229`) | plain floor |

- **Floor kinds switched off by the story.** `vis_lists.floor_kinds_off` switches kinds off as the story goes on:
  - area 21's acid once the bridge is up (`src/maps/212_sunken_river_area/map.c:45-62`);
  - area 24's fire after its scene (`src/maps/242_molten_cavern/step_creature.c:96-98`);
  - area 27's poison (`src/maps/272_poisonous_cavern/map.c:78-81`).

  The map shows the faces' kinds. Following `floor_kinds_off` is left for later.
- **Death by falling.** It depends on the fall alone, not on a floor kind: `vertical_speed >= 1152` and
  `floor_dist >= 1600` (`player_status.c:41-46`). No layer is a death floor.

### The player and the axes

- **Fields.** In `Viewer viewer` (`include/game/core/data.h`):
  - `position` (+0x248) is the eye, 1600 above the floor (measured: the floor under the player is 1600 below
    `position.vy` in areas 1, 3, 12, 18, 23 and 41);
  - `view_rot.vy` (+0x278) is the heading, 4096 a turn;
  - `block` (+0x178) is the block he stands in (-1 for a moment after a warp).
- **Forward** is (x, z) = (-sin h, cos h).
  - Measured: at heading 3072, walking forward raises x.
  - Turning right lowers the heading (the mouse's right turn, docs/CONTROLS.md).
- **The map's axes.** On the map, screen right is +x and screen up is +z (seen from above: y grows down, away from
  the eye). This is not mirrored: a right turn turns the arrow clockwise.

### Doors, overlays and what the game keeps per area

- **Doors change the geometry.**
  - Door kinds 0 and 1 swap `vis_records[block_a + n].part` with `vis_records[block_b + n].part` (`SWAP_RECORDS`,
    `src/game/object/objects_update.c:43-50`). This happens when they start to open and when they finish
    closing.
  - `area_restore_snapshot` swaps them back in for finished doors when an area is entered
    (`src/game/save/save.c:214-265`).
  - So the live plan is built from the live records, and rebuilt when the layout hash (the parts and turns)
    changes. On the disc the records hold every door shut.
- **Overlays.**
  - No overlay installs `load_object`.
  - `update_object` is installed only by 272, for a scene, not geometry.
  - Every door, gate, warp and lift is resident code.
- **Overlays that move geometry by script:**
  - 272 swaps the parts of blocks 38 and 330 on story flag 29 (`src/maps/272_poisonous_cavern/map.c:126-131`);
  - 282 opens doors 1-3 in scenes (`src/maps/282_stone_cavern/doors.c:214-270`).
- **What the game keeps per area.**
  - `game_progress.objects_removed`, `objects_unlocked` and `objects_finished` (`[48][8]` bits each) are written
    only by `area_save_snapshot` (`save.c:171-190`), from table B.
  - A browsed area off the disc (M5) applies the finished doors' swaps from them.
- **The kill table.** The Triangle page's per-area kill % divides by a hard-coded
  `u8 total[48]` (`src/game/menu/menu_draw.c:290-338`).
  - Its value is 255 for every area without a total: 0, 30, 40, 41, 44-46, and the unused ids 7, 16, 19, 22, 29,
    31, 34-36 and 39.
  - Area 47 has 0.
  - The others:

  | Area | 1 | 2 | 3 | 4 | 5 | 6 | 8 | 9 | 10 | 11 | 12 | 13 | 14 | 15 | 17 | 18 | 20 | 21 | 23 | 24 | 25 | 26 | 27 | 28 | 32 | 33 | 37 | 38 |
  |---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
  | Total | 18 | 25 | 21 | 20 | 19 | 20 | 25 | 27 | 29 | 32 | 28 | 24 | 26 | 23 | 19 | 25 | 27 | 13 | 22 | 24 | 23 | 22 | 32 | 24 | 32 | 12 | 11 | 4 |

### Names

The area, world, creature and item names are glyph indices into each STAT.T member's own font, not text. They are
decoded by the names decoder (`port/include/port/names.h`, PR #38). Until the map uses it (M4), the map labels
areas by number through one function, `automap_area_name`.

## The plan

The plan builder is `port/automap/automap_plan.c`. It is pure code: it takes the area's records and its collision
file as bytes, from the game's memory or from the disc.

- **The grid.** It covers the area in cells of 256 units, so a block is 16 × 16 cells.
  - The automap plan's 128 would make up to 1400 × 1100 cells in area 23, with ten times the memory and drawing.
  - At 256 a corridor (1536) is 6 cells and a doorway 3 or 4.
- **Floors.** Each floor face is rastered at the cells whose centre it covers. A face too small to cover one gets
  the cell of its centroid.
  - Each cell keeps its floor's height and kind.
  - A cell keeps up to 4 floors one above the other, from the highest: the levels of a multi-level area, a
    ramp over a passage.
  - Floors within 96 of each other are one.
- **Walls.** Wall faces leave wall spans (top and bottom y) in the cells their edges and their area cross. A wall on
  a cell border goes in both cells.
  - A floor is flagged as wall (`PORT_AUTOMAP_WALL`) when a span rises at least 600 above it and starts less
    than 1200 over it.
  - A stair's riser (256) is not a wall.
- **Surfaces.** A surface (0x400) gives its kind to the floors at most 6000 under it.
- **The layout hash.** It is FNV over every record's part and turn, plus the area. A door's swap changes it, and
  the plan is rebuilt.
- **Cost.** Building a plan takes a few milliseconds.
- **Memory.** A plan's memory is 65 bytes a cell: 24 MB for area 23, the biggest, about 1 MB for a typical
  corridor area.

### When the map may read the game

The poll runs on the host's stack at the end of each vblank (`port/platform/savestate.c` `host_vblank`). The game is
then parked in `port_vblank`.

It reads only when all of these hold (`game/st_automap.c`):
- ST.EXE runs;
- the area's frame hook ran in the last 6 vblanks (it never runs while an area loads, `game/st_overlay.c`);
- `area_state.loading` is 0;
- `request_area` is unset (0xff) or the area itself.

While a scene holds the main loop (area 4's first arrival point, for one), the hook does not run, and the map keeps
what it had.

## Options

| Option | Meaning |
| --- | --- |
| `--automap-dump DIR[@VBLANK]` | once in play (and not before VBLANK), every area's plan built from the disc as `DIR/area_NN.png` and `DIR/area_NN.txt`; then the player's area built from memory, which must match the disc's within 5% and have the player on a floor 1600 under his eye. Exits 1 if anything failed |

The dump's picture is the top view, with screen up as +z. It shows each cell's highest open floor, lighter the
higher, coloured as follows:

| Colour | Means |
|---|---|
| tan | wall |
| blue | water |
| orange | fire |
| green | poison |
| purple | acid |
| grey-brown | wall spans with no floor |

## Tests

- `st_automap_test` (`port/automap/tests/test_plan.c`) builds plans from synthetic collision parts. It checks:
  - a room: the floor, the walls on its edges, the open cells;
  - a ramp under each of the four quarter turns: its high end where the turn puts it;
  - two blocks one above the other: two layers, 4096 + 256 apart, each with its block, and the `y_offset` step;
  - a water surface over part of a floor;
  - a stair riser that is not a wall;
  - the layout hash following a part swap;
  - bad input: no blocks, a part the file does not have, a short file.
- `automap_dump` (with the disc, `cmake/automap_dump.cmake`) teleports to area 12 and dumps every area. It
  checks:
  - all 36 areas have a plan and a picture;
  - each area's floor cells are within 5% of `tools/automap/expected_counts.tsv`;
  - the plan of area 12 built from memory matches the disc's, with the player on its floor.

  When the builder changes on purpose, look at the pictures, then write the new counts into the file.
