"""The watch list: which game state the comparison reads each main-loop frame.

Each group names a game global (by its decomp name) and optionally a member path inside it. A group
with a count is an array of entities (one hash per entity, so a divergence names the entity). Every
scalar leaf of the group's type is watched, except:

- pointers (their values differ between the PS1 and the 64-bit port), and unions holding one;
- the paths in `exclude` (each with the reason), or everything outside `only` when it is given.

`kinds` marks leaves whose absolute value depends on how long loading took rather than on the
game's logic (see README.md, "Timing"):

- rel:  compared as the change since frame 0;
- tick: a vsync tick (cd_state.vsync_count): compared relative to frame 0's vsync_count, unless
        it is 0 or -1 (unset);
- sound_tick: an object's kind_data word, a tick only while the object is a sound source (kind 31
        or OBJECT_KIND_SOUND 236, the byte at +5): then as tick, else raw. In a freed slot
        (OBJECT_KIND_NONE 255) it is left out (0): the slot keeps whatever its last kind left, a
        tick for a sound source, which cannot be told apart (s_area frees map 0's objects when the
        lift starts, and the load time makes their ticks differ).
- sound_voice: an object's kind_data halfword, the SPU voice LIBSND gave its sound while the object
        is a sound source: then left out (0; the M0 port is silent and has no voices, and the game
        only hands the voice back to LIBSND), else raw.

gen_watch.py turns this into game/st_state_watch.inc (the port) and watch_gen.lua (PCSX-Redux).
"""

GROUPS = [
    # --- time and randomness ------------------------------------------------------------------
    # pending_ticks is left out: vblanks since the last vsync_wait_tick, so at the first frame it
    # counts the whole load, and the PS1 handles fewer vblank interrupts while loading than the
    # port (README.md, "Timing replay"); vsync_wait_tick zeroes it on the next frame
    dict(name="clock", symbol="cd_state", only=["vsync_count", "rate_vsync", "seconds"],
         kinds={"vsync_count": "rel", "rate_vsync": "rel", "seconds": "rel"}),
    # the BIOS rand() seed and the viewer's play time (play_seconds * 60 + play_frames), relative
    dict(name="special", special=["rand_seed", "play_time"]),

    # --- the player ---------------------------------------------------------------------------
    dict(name="viewer", symbol="viewer",
         exclude={
             # incremented by the vsync handler from boot: replaced by special.play_time
             "play_frames": "vsync clock (special.play_time)",
             "play_seconds": "vsync clock (special.play_time)",
             # pointer-holding animation slots are skipped automatically; these are XA state
             "xa_start": "XA audio (silent port)",
             "xa_pos": "XA audio (silent port)",
             "xa_length": "XA audio (silent port)",
         },
         kinds={"xa_start_tick": "tick"}),
    dict(name="pad", symbol="pad_state",
         exclude={"port_state": "LIBPAD driver state", "actuator_count": "LIBPAD driver state",
                  "act_align": "LIBPAD driver state"}),
    dict(name="pad_buffers", symbol="pad_buffers", only=["status", "buttons"]),
    dict(name="settings", symbol="game_settings"),
    dict(name="inventory", symbol="inventory"),
    dict(name="progress", symbol="game_progress"),

    # --- the area -----------------------------------------------------------------------------
    dict(name="area", symbol="area_state", kinds={"entry_fade_start": "tick"}),
    dict(name="camera", symbol="world_state",
         # world_state.frame, the double-buffer index, is left out: its parity at the first frame
         # depends on how many loading-screen frames were drawn
         only=["fade", "view_matrix", "pitch_matrix", "camera_pos", "camera_rot",
               "render_mode", "selected_light", "light_blend", "next_render_mode", "range_near",
               "range_mid", "tint_level", "no_plane_test", "talk_overlay_state",
               "talk_overlay_mode", "talk_fade_length", "talk_frame"],
         # game_loop's camera locals (VECTOR a; SVECTOR b) are filled by player_get_camera
         # without their pad words, so gfx_set_camera copies stack garbage there (retail: a
         # stale return address); nothing reads them (README.md, "Uninitialised locals")
         exclude={"camera_pos.pad": "uninitialised local (game_loop)",
                  "camera_rot.pad": "uninitialised local (game_loop)"}),
    dict(name="render", symbol="world_state",
         only=["drawn_frames", "frame_rate", "vertex_face_counts", "prim_count", "prim_alloc_count",
               "div_prim_count"]),
    dict(name="creature_table", symbol="vis_table_a",
         exclude={"entries": "group creature", "types": "disc records (pointers converted by the port)",
                  "script_data": "disc bytes"}),
    dict(name="creature", symbol="vis_table_a", path="entries", count=64,
         exclude={"voice": "the SPU voice LIBSND gave its script sound (the M0 port is silent and has "
                           "no voices); the game only hands it back to LIBSND and clears it when the "
                           "voice's key status is off (world_draw_creatures)"}),
    dict(name="object_table", symbol="vis_table_b", exclude={"entries": "group object"}),
    dict(name="object", symbol="vis_table_b", path="entries", count=240,
         kinds={"kind_data.snd.next_tick": "sound_tick", "kind_data.snd.voice": "sound_voice"}),
    dict(name="item_table", symbol="vis_table_c", exclude={"entries": "group ground_item"}),
    dict(name="ground_item", symbol="vis_table_c", path="entries", count=64),
    dict(name="effect_state", symbol="effects", only=["index"]),
    dict(name="effect", symbol="effects", path="slots", count=128,
         exclude={"position.pad": "uninitialised: effect_spawn copies the caller's VECTOR whole, "
                                  "and the callers' locals leave pad unset (s_combat frame 456)",
                  "velocity.pad": "uninitialised: the same, the caller's SVECTOR direction"}),
    dict(name="sound_listener", symbol="sound_state", only=["listener", "listener_rot"],
         # the same locals, through sound_set_listener
         exclude={"listener.pad": "uninitialised local (game_loop)",
                  "listener_rot.pad": "uninitialised local (game_loop)"}),
    dict(name="lighting", symbol="lighting"),
]

# The main loop's stages (README.md, "Timing replay"): each frame the PS1's vblank interrupt lands
# in the middle of the game's code once (the frame's logic and drawing take more than a vblank),
# and the game reads what the vblank handler counts (cd_state.vsync_count, the pad buffers). The
# trace records how many of these functions the main thread had entered since its last VSync when
# the interrupt came (I <clock> <n>); the port delivers that vblank on entering the next one. In
# the main loop's order; every one is an ST.EXE function called from game_loop or
# world_render_frame.
STAGES = [
    "frame_rate_update", "fade_reset", "player_update", "objects_update", "creatures_update",
    "ground_items_update", "effects_run", "area_run_frame_hook", "area_load_update",
    "player_get_camera", "sound_set_listener", "image_stream_update", "sound_bank_transfer_body",
    "world_render_frame", "gfx_begin_frame", "hud_update", "fade_draw_additive",
    "area_draw_entry_fade", "world_draw", "vis_collect_creatures", "world_draw_creatures",
    "world_draw_objects", "world_draw_ground_items", "world_draw_effects_placements",
    "gfx_end_frame", "player_update_status",
]
