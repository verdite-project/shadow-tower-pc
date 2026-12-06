# Keyboard and mouse

The keyboard and the mouse play Shadow Tower as pad 1, together with any gamepad, through one binding table that
`settings.ini`'s `[controls]` section keeps. The mouse turns and looks. A small API lets a settings menu (the F1
menu's Controls tab) list, rebind and save all of it.

| File | What |
| --- | --- |
| `port/include/port/controls.h` | The API: actions, bindings, mouse settings, save, listen, block; the platform, renderer and game-side entry points |
| `port/platform/controls.c` | The binding table, `[controls]`, SDL events to pad bits, mouse capture, mouse look's accumulator, the lead, `--kbm-events` (SDL3 builds; stubs in `platform_none.c`) |
| `game/st_controls.c` | Game side: the `player_update_look` hook (mouse look), the game's button assignment, `pad_state.held`, menu open (`lighting.paused == 1`), `--kbm-log` |
| `game/render/st_render_world.c` | `port_controls_camera_captured()` as the tick's camera is recorded (the lead's bookkeeping) |
| `port/render/render.c`, `render_interp.c` | The mouse lead on the interpolated camera (`render_camera_turn`) |
| decomp `src/game/player/player_motion.c` | `KF_PORT_HOOK(player_update_look)`, retail-empty (decomp PR #32) |
| decomp `src/game/menu/options.c`, `creature_book_draw.c` | `KF_PORT_HOOK(menu_page_flip)`, retail-empty: the two-page screens (decomp branch `acranon/port-hooks-menu-pages`) |
| `port/ui/menu_controls.cpp` | The F1 menu's Controls tab: rebinding, keys bound to two actions highlighted |

## 1. Default controls

Shadow Tower has no run, so there is no run key. In the table, "In play" means the player is walking: `player_update_look`
ran in the last 9 vblanks and no menu or pause screen is open. Out of play means menus, the pause screen, the
front end, dialogue and door scenes.

| Action (`[controls]` key) | Keys / buttons | In play | Out of play |
| --- | --- | --- | --- |
| `forward` | W, Up | walk forward (the game's FORWARD button, UP) | UP |
| `back` | S, Down | walk back (DOWN) | DOWN |
| `strafe_left` / `strafe_right` | A / D | step sideways (L1 / R1) | LEFT / RIGHT |
| `turn_left` / `turn_right` | Q, Left / E, Right | turn (LEFT / RIGHT) | LEFT / RIGHT |
| `look_up` / `look_down` | R, PageUp / V, PageDown | look (L2 / R2) | L2 / R2 |
| `look_center` | Home | level the view (L2 and R2 together, the game's own levelling) | nothing |
| `right_hand` | Space, Mouse Left | right hand: attack (TRIANGLE) | TRIANGLE (Mouse Left: CROSS) |
| `left_hand` | Left Ctrl, Mouse Right | left hand (SQUARE) | SQUARE (Mouse Right: CIRCLE) |
| `cast_right` / `cast_left` | 1, Mouse X2 / 2, Mouse X1 | a hand's magic: CIRCLE, then the hand | nothing |
| `swap_right` / `swap_left` | G, Wheel Up / T, Wheel Down | swap the hand with its reserve: CROSS, then the hand | nothing |
| `interact` | F, Mouse Middle | examine, take, use, talk (CROSS) | CROSS: confirm |
| `quick_items` | X | the quick items (CIRCLE) | CIRCLE: cancel |
| `menu` | Escape | the menu (SELECT) | CIRCLE: back |
| `pause` | Return | pause (START) | START |
| `pad_l1` / `pad_r1` | Z / C | L1 / R1 as they are (a menu's pages) | L1 / R1 |
| `cancel` | Backspace | CIRCLE as it is | CIRCLE |
| `release_mouse` | F8 | let the mouse go, or take it back | same |
| `map` | M | the automap's full map, with the automap on ([AUTOMAP.md](AUTOMAP.md)); M, Escape or B close it | nothing |
| (mouse) | moving | turn and look | nothing |

- **The game's own button configuration.** In play, the game's actions press whatever button the in-game button
  configuration gives them (`pad_state.buttons`). W still walks after the player swaps buttons in the options.
- **Out of play.** The mouse's left and right buttons are always CROSS (confirm) and CIRCLE (back), whatever they are
  bound to.
- **Magic.** Retail casts a hand's spell with CIRCLE and then the hand's button within the combination window
  (`pad_read`, `PAD_COMBO_CAST_*`). `cast_right` and `cast_left` press CIRCLE first. They add the hand once the game
  has read CIRCLE (`pad_state.held`), and hold both while the key is down.
- **Swapping a hand with its reserve.** Retail swaps the right hand's item with the right reserve's (the left with
  the left) with CROSS (event) and then the hand's button within the combination window (`PAD_COMBO_SWAP_*`;
  `player_update_hands` calls `player_swap_hand_items` when no hand's action is under way and the reserve holds
  something). `swap_right` and `swap_left` press CROSS, add the hand once the game has read CROSS, and let both go
  once it has read the hand (a held hand would raise the shield). One press is one swap, carried through even
  when the key is let go first (a wheel notch lasts 6 vblanks).
- **The combination window.** `pad_read` pairs a press of a hand, CROSS or CIRCLE with the press before it if that
  came within `combo_window` (20) vblanks. Pressed inside a window an attack, an examine or the quick items opened,
  CROSS or CIRCLE would close that window instead of starting a combination, and would examine or open the quick
  items. So the magic and swap keys wait for the window to close before their first press (a third of a second at
  most), and a swap also waits for the hands' action to end (a swing) and for the game to hold neither CROSS nor
  the hand, giving up after 90 vblanks (1.5 seconds). Press swap during an attack, and the swap comes when the
  swing is over.
- **Why G, T and the wheel.** They were free: no default binding, host key (F1, F2, F4 to F11, Tab) or Alt+Enter
  uses them. G and T sit next to F (interact) and R (look up) under the left hand's index finger, G for the hand
  swapped more often. The wheel was unbound, and weapon switching on the wheel is the PC habit; up is the right
  hand, down the left. Out of play the swap keys and the wheel press nothing.
- **Menus are found from the game's state.** Every screen that is not play gets the menu mapping, with no list of
  screens: a nested menu loop (the main menu and its pages, the pause screen, the memory card screens, game over,
  the end-game and save prompts) stops calling `player_update_look`, and so do the shops (`VIEWER_STATE_SHOP`),
  scripted scenes and warps (`VIEWER_STATE_SCRIPTED`), the pick-up view and the front end (another program). The
  main menu and the pause screen also set `lighting.paused` to 1, so they count as menus from their first frame.
  W/S/A/D and the arrows are the d-pad there.
- **Two-page screens.** The area list (Space, TRIANGLE, in the main menu: location, Cunes, items, creatures, time,
  then the list of areas) and a creature's entry in the creature book have two pages, flipped by L1 and R1, and
  read no LEFT or RIGHT; the arrow they draw points at the other page. There the left and right keys (A, D, Q, E,
  the arrows: whatever gives LEFT or RIGHT) press L1 and R1 instead, so A/D flip the pages and W/S scroll the area
  list. The screens are marked in the decomp by `KF_PORT_HOOK(menu_page_flip)` where their loop reads L1 and R1
  (retail-empty); the keyboard uses the page mapping while that hook ran in the last 6 vblanks. The equip info
  screen also flips pages with L1/R1 but moves its cursor with LEFT/RIGHT, so it keeps Z/C for its pages. A gamepad
  is unchanged everywhere.
- **Changing modes.** A key or button held while play starts or stops is ignored until it is let go, but only if
  its buttons differ between the two modes (A, Escape, the mouse buttons, the magic and swap keys). The key that closed a
  menu does not act in play. A click in play does not confirm in the menu it opened. W held across a load or a
  door keeps walking, since it is UP either way.
- **Unchanged.** Gamepads work as before (SDL's standard layout as the PS1 pad, the left stick as the d-pad), and
  their buttons are ORed with the keyboard's. These keys also stay as they were: F2/F4/F5/F6/F7/F9/F10 (save
  states, quick saves, teleport), F11 and Alt+Enter (full screen), and Tab (fast forward). Alt+Enter never presses
  START.
- **Tab, fast forward.** Held, the game runs as fast as it can, showing a picture every 8th vblank, and pacing
  starts again from the moment it is let go. It was barely faster than normal before (pace() set the vblank count
  the every-8th test read back to 0 at each fast vblank, so every picture was shown and the swap held the game to
  the display's rate), which is why a tap only made the picture stutter; it now counts its own vblanks. The
  Controls tab's help text mentions it. It is not rebindable.
- **The Controls tab** highlights a key or button bound to more than one action (each press does both, e.g.
  interact = E with turn_right = E), with a tooltip naming the other actions.

### Combinations and holds the game reads

Every place the game (ST.EXE) reads two buttons together, two in a row, or a hold, and how the keyboard does it.
The decomp's `src/game/input/pad.c` (`pad_read`) makes the combinations; the rest are in the places named.

| What | Retail | Keyboard and mouse | Dedicated key |
| --- | --- | --- | --- |
| The main menu (`PAD_COMBO_MENU`, `player_update`) | CIRCLE twice, or SELECT | Escape (SELECT) | already: `menu` |
| Swap a hand with its reserve (`PAD_COMBO_SWAP_*`) | CROSS, then the hand | G / T, the wheel | `swap_right`, `swap_left` (new) |
| A hand's magic (`PAD_COMBO_CAST_*`) | CIRCLE, then the hand | 1 / 2, Mouse X2 / X1 | already: `cast_right`, `cast_left` |
| Level the view (`player_update_look`) | L2 and R2 together | Home | already: `look_center` |
| Guard, the weapon gauge (`player_hands.c`) | hold the hand: the shield stays up, the gauge refills only when let go | hold Left Ctrl / Space | none needed |
| Scripted sequences, messages and warps (`objects_update.c`) | hold CROSS standing in or facing them | hold F | none needed |
| Quick items (`player_update`, `VIEWER_STATE_QUICK_ITEM`) | CIRCLE opens (once the window has closed), the hands choose, CROSS uses, CIRCLE closes | X, Space / Left Ctrl, F, X | suggestion: a key per quick slot |
| Arrange items as icons (`menu_main.c`) | hold R1 while choosing ARRANGE ITEMS (else the list) | hold C, then F | suggestion |
| Scroll a list by pages (arrange items, the creature book) | hold SQUARE with UP / DOWN | hold Left Ctrl with W / S | suggestion: the wheel in menus |
| The equipment's values (EQUIP INFO) | hold TRIANGLE | hold Space | none needed |
| The pause screen | START | Return | already: `pause` |

## 2. Settings (`settings.ini`, `[controls]`)

`[controls]` is a section of the renderer's `settings.ini`, which lives in the data folder, after the general keys
([M2_FEATURES.md](M2_FEATURES.md), "The settings file's layout"). The controls read only the section's keys; the
renderer's reader skips them, but takes a general key found in the section (earlier builds appended the menu's new
keys after it). With a window, a file that has no `[controls]` section
gets one at start, with the defaults. Headless runs read only the file that `--render-settings` names, and never
write.

```ini
[controls]
mouse_sensitivity = 1.000   # 1.0 turns 0.15 degrees a mouse count (0.05 .. 20)
mouse_invert_y = 0
mouse_look = 1              # turn and look with the mouse
mouse_lead = 1              # the picture turns with the mouse at once (section 3)
forward = W, Up             # up to 4 per action, comma-separated
right_hand = Space, Mouse Left
...
```

- **Names.** Keys use SDL's scancode names (`SDL_GetScancodeName`: `W`, `Up`, `Space`, `Left Ctrl`, `PageUp`,
  `Return`, `Escape`, `F8`, `1`, ...). The mouse uses `Mouse Left`, `Mouse Right`, `Mouse Middle`, `Mouse X1`,
  `Mouse X2`, `Wheel Up` and `Wheel Down`. A wheel notch counts as a press of 6 vblanks. A controller's buttons are
  `Pad ` and SDL's name (`Pad a`, `Pad b`, `Pad x`, `Pad y`, `Pad back`, `Pad start`, `Pad leftshoulder`,
  `Pad rightstick`, ...). A controller button bound to an action is that action's only: the game no longer sees it
  as its PS1 button (`port_controls_pad_reserved`, used by `platform_sdl.c`'s pad mapping).
- **Empty or unknown.** An empty value unbinds the action. An unknown name is logged and skipped.
- **Command line.** The command line wins over the file: `--mouse-sensitivity S`, `--mouse-invert-y 0|1`,
  `--mouse-look 0|1`, `--mouse-lead 0|1`.

### The API, for the F1 menu's Controls tab (`port/include/port/controls.h`)

| Call | Does |
| --- | --- |
| `port_controls_action_count()`, `_action_id(a)`, `_action_label(a)` | The actions (`PORT_ACT_*`), their settings keys and labels |
| `port_controls_binding(a, slot)`, `_set_binding(a, slot, name)` | Get or set a slot (0..3) by name. `""` or NULL clears it. Returns -1 for an unknown name |
| `port_controls_listen(a, slot)`, `_listening()` | Rebind: the next key, mouse button or wheel notch goes into the slot (Escape cancels). The game sees nothing of that press |
| `port_controls_mouse_sensitivity()` / `_set_...`, `_mouse_invert_y`, `_mouse_look`, `_mouse_lead` | The mouse settings |
| `port_controls_reset_defaults()` | Section 1's defaults |
| `port_controls_save()` | Rewrite the file's `[controls]` section and keep the rest of the file, in its layout (`render.c`'s one writer) |
| `port_controls_set_blocked(1/0)` | The overlay opened or closed: the mouse is let go, the game gets nothing from the keyboard and mouse, and keys held when it closes are ignored until let go |

`port_controls_event(const SDL_Event *)` sees every event first, in `platform_pump`. It returns 1 only for the
events it uses itself: a rebinding press, and the click that takes the mouse back. When an ImGui overlay is open,
give it the events first, but still pass key-ups to `port_controls_event` (or call `set_blocked`, which
ignores what is held) so that no key sticks.

## 3. Mouse look

**How the game turns.** Turning is digital, at the 20 Hz tick. `player_update_look` (0x80041d4c) eases
`viewer.yaw_speed` by `yaw_speed_max / 4` per tick, up to 32 units a tick while walking and 40 standing (4096
units a turn, so at most 70 degrees a second). It then adds the speed to `viewer.view_rot.vy`. Pitch works the
same way with steps of 3, up to 32, and is held to `view_rot.vx` 3396..700 (signed -700..700, about 61 degrees each
way). There is no analog path. A mouse fed in as d-pad presses could only turn in those eased steps.

**The hook.** `KF_PORT_HOOK(player_update_look)` sits at the end of `player_update_look`, after the pad's turn and
the pitch limits. Retail expands it to nothing, and the 43 images are byte-identical (`E:\code\st-wsl\verify-kbm.sh`).
The port's `port_hook_player_update_look` (`game/st_controls.c`) does three things:
1. It asks `port_controls_take_look` for whole units of yaw and pitch.
2. It adds them to `view_rot`, holding the pitch to the same limits.
3. It reports what it applied.

The turn is the game's own state, so the next tick's camera, the hands' aim, the walking direction, saves and save
states all have it, just as they would have a pad's turn. With no input the hook writes nothing.

**Precision.**
- Mouse counts become game units as a double: 1.0 sensitivity is 0.15 degrees, or 1.7067 units, a count.
- Each tick takes the whole units (rounded towards zero) and carries the rest. Nothing is lost or rounded away: three
  one-count moves turn 5 units together, where rounding each one would give 3 or 6.
- The game's resolution is 1 unit, 0.088 degrees. That is the finest step the view can take.
- At most 1000 units (88 degrees) wait between ticks. Movement past a pitch limit is dropped, not stored.
- Mouse motion only counts in play, while the mouse is held (or the events are synthetic), the window is focused
  and the F1 menu is closed.

**The mouse lead (`mouse_lead`, on by default).** M2h draws pictures between the ticks one tick behind the game.
Without the lead, a mouse turn appears only after the game's next tick takes it, and then it is interpolated over
one more tick. That is roughly 50 to 100 ms, and it feels heavy on a mouse. With the lead, each picture swaps the
mouse's part of the interpolated camera for the mouse's whole turn so far. That whole turn is what the game has
taken plus what is still waiting, with the pitch held to the limits.
- The camera of each record holds the count of the mouse turn the game had taken when it was captured
  (`port_hook_world_draw`). The picture's camera is turned by `now - (prev + tcam * (cur - prev))` of that count
  (`render_camera_turn`): the yaw about the world's vertical, the pitch about the camera's horizontal.
- The display loop samples the mouse before each picture (`port_controls_sample_mouse`, motion events only).
- The keyboard's and pad's turns, the eye's position and the models stay interpolated as M2h draws them. When the
  tick takes the turn, the picture does not move (measured in the picture log: 105.0000 degrees from the mouse's
  vblank through the tick and its interpolation).

The trade-off:
- **Gain.** The picture turns within one display refresh of the mouse moving, like a native PC game, and it stays
  smooth at any refresh rate.
- **The picture shows a heading the game has not reached yet,** by up to one tick of mouse movement. An attack or
  a click acts on the game's heading, which is at most 50 ms of mouse movement behind what is shown.
- **Culling at the screen's edge.** Models and effects the game culled at its last tick are missing at the edge,
  as they are in M2h when turning. The world's extra blocks are chosen from the turned camera, so the world does not
  pop.
- **The eye still lags.** The eye's position lags a tick while the rotation leads. Walking and turning at once is
  slightly inconsistent, and it cannot be seen.
- **Turning it off.** `mouse_lead = 0` gives M2h's pure interpolation (everything one tick behind, in step). With
  `extrapolate_camera = 1` the mouse's part is still taken from the lead (no overshoot from the mouse), and the
  keyboard's turns are extrapolated.
- **Where it applies.** The lead only acts on interpolated pictures. It never acts in the PS1 look, with
  interpolation off, in the comparison, or in headless runs without `--display-hz`.

**Capture.**
- Relative mouse mode is on while the window is focused, the player has not let go (F8), and the F1 menu is
  closed (`port_controls_set_blocked`).
- Losing focus lets the mouse go and drops everything held. Gaining focus takes it back.
- After F8, a click in the window takes the mouse back, and that click does nothing else.
- The mouse is held in the game's own menus too. Its buttons confirm and cancel there.

## 4. Determinism

What reaches the game can only be:
- pad 1's 16 buttons at each vblank (`port_controls_pad_buttons`, ORed with the gamepads' in
  `platform_pad_buttons`, read by LIBPAD's `port_pad_vblank`);
- whole yaw and pitch units at each `player_update_look`.

Both can be written in an `--input` script (comparison build):
- `<frame> press <BUTTON> <frames>` lines;
- `<frame> look <yaw> <pitch>` lines (the port's own). These are given at the first `player_update_look` at or
  after the frame, summed. Where they have been given is part of a save state.

With `--input` the keyboard, mouse and gamepads are ignored, as before. With no keyboard or mouse input the hook
adds nothing, so every state comparison matches.

The controls' host state (what is held, the movement waiting) is not in a save state. A state load drops it all
(`port_controls_state_loaded`).

## 5. Tests and tools

- `--kbm-events FILE` pushes synthetic SDL events into SDL's own queue at given vblanks, headless too, so they take
  the real event path. The lines are `<vblank> key down|up NAME`, `button down|up Mouse Left`, `pad down|up Pad y`
  (a controller's button), `motion DX DY`,
  `wheel up|down` and `focus lost|gained`.
- `--kbm-log` prints one line per `player_update_look`: the vblank, the view's yaw and signed pitch, the position,
  `pad_state.held`, and the mouse's turn this tick. Each time the hands or their reserves change it also prints
  `[kbm] vblank V hands right R reserve RR left L reserve LR` (the item ids, 65535 for none).
- ctest `kbm_headless` (`cmake/kbm_check.cmake`, events in `tools/kbm/kbm_events.txt`):
  - W walks (UP held, x grows 3360 in 20 ticks);
  - 100 counts right turns 170 units at the next tick, and 50 counts up looks 85 up;
  - Q turns with the game's easing (10, 20, 30, 40 a tick);
  - the left button is TRIANGLE, and A is L1 (a step left);
  - three one-count moves turn 5 units (the carry);
  - a second run gives the identical log;
  - at a simulated 240 Hz the lead's picture at the mouse's vblank is already at 105.0 degrees (90 without).
- `state_kbm` and `state_kbm_highfps`: save-state round trips across the same events (the loaded run replays them
  from the state's vblank).
- `kbm_menus` (events in `tools/kbm/menu_events.txt`; `--kbm-log` also prints the keyboard's pad bits and the
  mode each time they change, `[kbm] vblank V pad XXXX play|menu`): Escape opens the main menu, Space its area
  list; there D is R1 (the list shown), S is DOWN, A is L1; Backspace goes back, where D is RIGHT again and S
  moves the cursor; Escape closes the menu and W walks. `state_kbm_menus`: a save-state round trip saved with the
  area list open.
- `kbm_swap` (`cmake/kbm_swap_check.cmake`, events in `tools/kbm/swap_events.txt`): a LONG SWORD put in the right
  reserve, a SMALL SHIELD in the left hand and a BUCKLER in its reserve (`--auto-key-test`'s `equip` steps), then
  G swaps the right hand, the wheel up swaps it back, T and the wheel down do the same for the left; G pressed 6
  vblanks after an attack swaps when the swing and the window are over, with no CROSS before; G in the main menu
  presses nothing.
- `kbm_input_look` (comparison build): an `--input` script's `look` lines turn the view.

## 6. Notes for later

- Recording a session to an `--input` script (presses and looks) would make playtest bugs replayable. Everything
  needed is in place: the pad bits per vblank and the hook's take per tick.
- The decomp hooks (`player_update_look`, decomp PR #32; `menu_page_flip`, branch `acranon/port-hooks-menu-pages`)
  are byte-identical to retail: the 43 hashes match decomp main's.
