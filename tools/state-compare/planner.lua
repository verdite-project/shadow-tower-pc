-- Route planning in PCSX-Redux (README.md, "Planning a schedule"). Runs a plan, one step after
-- another, without breakpoints (fast), steering the player where told, and writes what it pressed
-- as a schedule state.lua and the port replay (schedule.txt, absolute vblanks from the start).
--
-- Plan lines (ST_PLAN):
--   load <sstate>            (first line only) load a save state at vblank 5, as the schedules do
--   at <vblank>              wait until that vblank
--   wait <n>                 wait n vblanks
--   press <BUTTON> <n>       hold a button for n vblanks, then go on (several on one line: press A+B n)
--   tap <BUTTON>             press for 2 vblanks, then wait 10
--   goto <x> <z> [tol]       walk to the cell position (x, z) (cells, floats), within tol (0.15)
--   face <yaw>               turn to the yaw (0..4095)
--   face_to <x> <z>          turn towards the cell position (x, z)
--   fight <slot|any> [reach] [limit] [retreat]  walk at a creature and attack it until its HP is 0
--                            (retreat: back off that many vblanks after each swing)
--   until_map <n> [limit]    wait until area n is loaded and the loader idle
--   until_ingame [limit]     wait until ST.EXE has placed the player (max HP, a position)
--   until_prog <n> [limit]   wait until PSX.EXE's program byte is n (1 TITLE, 2 OPTXT, 3 ST)
--   tap_until <BUTTON> <n> <period> [limit]   tap the button every period vblanks until program n
--   trace16 <addr> <a> <b>  log a halfword at each vblank and main-loop frame in vblanks a..b (ST_DEBUG=1)
--   bp <addr> <name>       log calls to an address (slow; for debugging a plan)
--   poke8 <addr> <value>     write a RAM byte now (kept in the schedule; a warp, README.md "Warps")
--   shot <name>, dump <name>, save <name>, mark <text>, quit
-- Environment: ST_OUT, ST_PLAN, ST_SPEED (default 16), ST_EVERY (log the player every n vblanks, 6)
local out = os.getenv('ST_OUT')
PCSX.settings.spu.Speed = tonumber(os.getenv('ST_SPEED') or '16')
-- with a card of the run's own (ST_CARD, run_redux.sh) slot 2 is empty, as in the port
if (os.getenv('ST_CARD') or '') ~= '' then PCSX.settings.emulator.Mcd2Inserted = false end
local every = tonumber(os.getenv('ST_EVERY') or '6')
local log = io.open(out .. '/plan.log', 'w')
local sched = io.open(out .. '/schedule.txt', 'w')
local function L(s) log:write(s .. '\n') end

local plan = {}
for line in io.lines(os.getenv('ST_PLAN')) do
  line = line:gsub('#.*$', ''):gsub('%${([%w_]+)}', function(n) return os.getenv(n) or '' end)
  local w = {}
  for t in line:gmatch('%S+') do w[#w + 1] = t end
  if #w > 0 then plan[#plan + 1] = w end
end

local mem = PCSX.getMemPtr()
local pad = PCSX.SIO0.slots[1].pads[1]
local B = PCSX.CONSTS.PAD.BUTTON
local m16 = ffi.cast('uint16_t *', mem)
local m32 = ffi.cast('int32_t *', mem)
local function r8(a) return mem[bit.band(a, 0x1fffff)] end
local function r16(a) return m16[bit.rshift(bit.band(a, 0x1fffff), 1)] end
local function r32(a) return m32[bit.rshift(bit.band(a, 0x1fffff), 2)] end
local V = 0x80198f28
local function px() return r32(V + 0x248) / 4096 end
local function pz() return r32(V + 0x250) / 4096 end
local function yaw() return bit.band(r16(V + 0x26a), 0xfff) end
local function status()
  return string.format('prog %d map %d/%d load %d | pos %.3f %.3f %.3f yaw %d pitch %d | hp %d/%d mp %d st %d',
    r8(0x800103f0), r8(0x801b5924), r8(0x801b5930), r16(0x801b5920),
    px(), r32(V + 0x24c) / 4096, pz(), yaw(), r16(V + 0x268), r16(V + 2), r16(V), r16(V + 6), r8(V + 0x218))
end

-- held buttons: name -> true; written to the schedule as runs
local held, run_start = {}, {}
local frame = 0
local function set_buttons(want)
  for b, _ in pairs(held) do
    if not want[b] then
      pad.clearOverride(B[b]); held[b] = nil
      sched:write(string.format('%d press %s %d\n', run_start[b], b, frame - run_start[b]))
    end
  end
  for b, _ in pairs(want) do
    if not held[b] then pad.setOverride(B[b]); held[b] = true; run_start[b] = frame end
  end
end

local step, step_start, wait_until, ctl = 1, 0, 0, nil
local function next_step() step = step + 1; ctl = nil; step_start = frame end
local function angdiff(a, b) local d = (a - b) % 4096; if d > 2048 then d = d - 4096 end; return d end

-- steering: LEFT turns the yaw up (about 11 a vblank), RIGHT down; UP walks along
-- (-sin yaw, cos yaw) in (x, z): yaw 3072 walks +x (measured)
local DEAD = 40
local function steer(target_yaw, walk)
  local d = angdiff(target_yaw, yaw())
  local want = {}
  -- the turn lags the press by a vblank or two: pulse it near the target
  if math.abs(d) > DEAD and (math.abs(d) > 160 or frame % 2 == 0) then
    if d > 0 then want.LEFT = true else want.RIGHT = true end
  end
  if walk and math.abs(d) < 300 then want.UP = true end
  set_buttons(want)
  return d
end

local function yaw_to(x, z)
  local a = math.atan2(-(x - px()), z - pz())
  return math.floor(a * 2048 / math.pi + 0.5) % 4096
end

local frame_counter_addr = nil
local function do_step()
  local w = plan[step]
  if not w then return end
  local c = w[1]
  if c == 'load' then
    if frame < 5 then return end
    local f = Support.File.open(w[2]); PCSX.loadSaveState(f); f:close()
    sched:write(string.format('5 load %s\n', w[3] or w[2]))
    L(string.format('f=%d load %s', frame, w[2])); next_step()
  elseif c == 'at' then
    if frame >= tonumber(w[2]) then next_step() end
  elseif c == 'wait' then
    if frame - step_start >= tonumber(w[2]) then next_step() end
  elseif c == 'press' then
    if not ctl then
      local want = {}
      for b in w[2]:gmatch('[^+]+') do want[b] = true end
      set_buttons(want); ctl = true
      L(string.format('f=%d press %s %s | %s', frame, w[2], w[3], status()))
    elseif frame - step_start >= tonumber(w[3]) then set_buttons({}); next_step() end
  elseif c == 'tap' then
    if not ctl then set_buttons({ [w[2]] = true }); ctl = true; L(string.format('f=%d tap %s', frame, w[2]))
    elseif frame - step_start == 2 then set_buttons({})
    elseif frame - step_start >= 12 then next_step() end
  elseif c == 'goto' then
    local x, z, tol = tonumber(w[2]), tonumber(w[3]), tonumber(w[4] or '0.15')
    local dist = math.sqrt((x - px()) ^ 2 + (z - pz()) ^ 2)
    if dist < tol then
      set_buttons({}); L(string.format('f=%d goto %s %s reached | %s', frame, w[2], w[3], status())); next_step()
    elseif frame - step_start > 3000 then
      set_buttons({}); L(string.format('f=%d goto %s %s GAVE UP | %s', frame, w[2], w[3], status())); next_step()
    else
      steer(yaw_to(x, z), true)
    end
  elseif c == 'fight' then
    -- fight <slot> [reach] [limit] [retreat]: walk at creature slot (table A, 0x801ba138), aim, and attack
    -- (TRIANGLE) at a full gauge once within reach (1.1 cells); done when its HP is 0 or the slot is freed
    -- slot 'any': the nearest active creature (re-picked each vblank until one dies); reach 0
    -- holds the position (fight at a choke point as they come)
    local slot = tonumber(w[2])
    if not slot then
      local best = 1e9
      slot = fight_slot or 0
      for i = 0, 47 do
        local e = 0x801ba138 + i * 212
        if r8(e) ~= 255 and r8(e + 5) == 1 and r16(e + 0x2c) > 0 and r32(e + 0x40) < best then
          best = r32(e + 0x40); slot = i
        end
      end
      if fight_slot and fight_slot ~= slot then
        local e = 0x801ba138 + fight_slot * 212
        if r16(e + 0x2c) == 0 or r8(e + 5) ~= 1 then slot = fight_slot end
      end
      fight_slot = slot
    end
    local cr = 0x801ba138 + slot * 212
    local reach, limit, retreat = tonumber(w[3] or '1.1'), tonumber(w[4] or '3000'), tonumber(w[5] or '0')
    local hp = r16(cr + 0x2c)
    if r8(cr) == 255 or hp == 0 or hp >= 0x8000 then
      fight_slot = nil; fight_back = nil
      set_buttons({}); L(string.format('f=%d fight %s won (slot %d, hp %d) | %s', frame, w[2], slot, hp, status())); next_step()
    elseif frame - step_start > limit then
      fight_slot = nil; fight_back = nil
      set_buttons({}); L(string.format('f=%d fight %s GAVE UP (hp %d) | %s', frame, w[2], hp, status())); next_step()
    else
      local cx, cz = r32(cr + 0x74) / 4096, r32(cr + 0x7c) / 4096
      local dist = math.sqrt((cx - px()) ^ 2 + (cz - pz()) ^ 2)
      local d = angdiff(yaw_to(cx, cz), yaw())
      ctl = ctl or 0
      if fight_back and fight_back < 0 then
        -- hit and run: once the swing is over (right hand idle), back off for `retreat` vblanks
        set_buttons({})
        if r16(V + 0x130) == 0xffff then fight_back = retreat end
      elseif fight_back and fight_back > 0 then
        set_buttons({ DOWN = true }); fight_back = fight_back - 1
        if fight_back == 0 then fight_back = nil end
      elseif reach > 0 and dist > reach then
        steer(yaw_to(cx, cz), true)
      elseif reach == 0 and r32(cr + 0x40) > r16(cr + 0x2e) + 900 then
        set_buttons({}) -- out of the weapon's reach: wait for it
      else
        -- aim as creature_test_player_aim tests it: the yaw at the creature's heading to the player
        -- (+0x56), the pitch (positive looks down) between its foot and its head (+0x30 height)
        d = angdiff(r16(cr + 0x56), yaw())
        local dxz = r32(cr + 0x40)
        local dy = r32(cr + 0x78) - r32(V + 0x24c)
        local want_pitch = math.floor((math.atan2(dy, dxz) + math.atan2(dy - r16(cr + 0x30), dxz)) * 1024 / math.pi + 0.5)
        local pitch = r16(V + 0x268); if pitch >= 32768 then pitch = pitch - 65536 end
        local dp = want_pitch - pitch
        if math.abs(d) > 100 or math.abs(dp) > 60 then
          local want = {}
          if math.abs(d) > 24 and (math.abs(d) > 160 or frame % 2 == 0) then
            if d > 0 then want.LEFT = true else want.RIGHT = true end
          end
          if math.abs(dp) > 24 and (math.abs(dp) > 120 or frame % 2 == 0) then
            if dp > 0 then want.R2 = true else want.L2 = true end
          end
          set_buttons(want)
          goto fight_done
        end
        -- swing at a full weapon gauge (viewer +0x17e, 5120) with the right hand idle (+0x130 -1);
        -- the gauge is the swing's power
        if ctl > 0 then ctl = ctl + 1 end
        if ctl == 0 and r16(V + 0x17e) >= 5120 and r16(V + 0x130) == 0xffff then ctl = 1 end
        if ctl > 3 then ctl = 0; if retreat > 0 then fight_back = -1 end end
        set_buttons(ctl > 0 and { TRIANGLE = true } or {})
        if ctl == 1 then L(string.format('f=%d fight %s attack (slot %d, hp %d, dist %.2f xz %d r %d h %d dyaw %d pitch %d/%d) | %s', frame, w[2], slot, hp, dist, dxz, r16(cr + 0x2e), r16(cr + 0x30), d, pitch, want_pitch, status())) end
      end
      ::fight_done::
    end
  elseif c == 'face' or c == 'face_to' then
    -- face <yaw> / face_to <x> <z>
    local target = c == 'face' and tonumber(w[2]) or yaw_to(tonumber(w[2]), tonumber(w[3]))
    local d = steer(target, false)
    if math.abs(d) <= DEAD then
      set_buttons({}); L(string.format('f=%d face %s | %s', frame, w[2], status())); next_step()
    elseif frame - step_start > 600 then
      set_buttons({}); L(string.format('f=%d face %s GAVE UP | %s', frame, w[2], status())); next_step()
    end
  elseif c == 'until_map' then
    if r8(0x801b5924) == tonumber(w[2]) and r16(0x801b5920) == 0 then
      L(string.format('f=%d map %s | %s', frame, w[2], status())); next_step()
    elseif frame - step_start > tonumber(w[3] or '3000') then
      L(string.format('f=%d until_map %s GAVE UP | %s', frame, w[2], status())); next_step()
    end
  elseif c == 'until_ingame' then
    -- the player is placed (ST.EXE's area is in): max HP and a position
    -- (RAM keeps the last session's player, so the loader must have been idle, with an area in,
    -- for a second)
    if r8(0x800103f0) == 3 and r16(V) > 0 and r16(0x801b5920) == 0 and r8(0x801b5924) ~= 99 then
      ctl = (ctl or 0) + 1
    else
      ctl = 0
    end
    if ctl >= 60 then
      L(string.format('f=%d ingame | %s', frame, status())); next_step()
    elseif frame - step_start > tonumber(w[2] or '3000') then
      L(string.format('f=%d until_ingame GAVE UP | %s', frame, status())); next_step()
    end
  elseif c == 'until_prog' then
    if r8(0x800103f0) == tonumber(w[2]) then
      L(string.format('f=%d prog %s | %s', frame, w[2], status())); next_step()
    elseif frame - step_start > tonumber(w[3] or '3000') then
      L(string.format('f=%d until_prog %s GAVE UP | %s', frame, w[2], status())); next_step()
    end
  elseif c == 'tap_until' then
    -- tap_until <BUTTON> <prog> <period> [limit]: tap the button every period vblanks until the program runs
    local period = tonumber(w[4])
    if r8(0x800103f0) == tonumber(w[3]) then
      set_buttons({}); L(string.format('f=%d tap_until prog %s | %s', frame, w[3], status())); next_step()
    elseif frame - step_start > tonumber(w[5] or '3000') then
      set_buttons({}); L(string.format('f=%d tap_until %s GAVE UP | %s', frame, w[3], status())); next_step()
    else
      local t = (frame - step_start) % period
      if t == 0 then set_buttons({ [w[2]] = true }) elseif t == 4 then set_buttons({}) end
    end
  elseif c == 'shot' then
    local ss = PCSX.GPU.takeScreenShot()
    local f = Support.File.open(out .. '/' .. w[2] .. '.shot', 'TRUNCATE'); f:writeMoveSlice(ss.data); f:close()
    L(string.format('f=%d shot %s %d %d %s | %s', frame, w[2], ss.width, ss.height, tostring(ss.bpp), status()))
    next_step()
  elseif c == 'poke8' then
    -- poke8 <address> <value>: a byte of RAM written now, and the line kept in the schedule
    -- (a warp: viewer.save_point and save_warp_request, README.md "Warps")
    mem[bit.band(tonumber(w[2]), 0x1fffff)] = tonumber(w[3])
    sched:write(string.format('%d poke8 %s %s\n', frame, w[2], w[3]))
    L(string.format('f=%d poke8 %s %s', frame, w[2], w[3])); next_step()
  elseif c == 'dump' then
    local f = io.open(out .. '/' .. w[2] .. '.ram', 'wb'); f:write(ffi.string(mem, 0x200000)); f:close()
    L(string.format('f=%d dump %s | %s', frame, w[2], status())); next_step()
  elseif c == 'save' then
    local s = PCSX.createSaveState()
    local f = Support.File.open(out .. '/' .. w[2] .. '.sstate', 'TRUNCATE'); f:writeMoveSlice(s); f:close()
    L(string.format('f=%d save %s | %s', frame, w[2], status())); next_step()
  elseif c == 'bp' then
    -- bp <addr> <name>: log each call (debugging a plan; slows Redux down)
    local name, n = w[3] or w[2], 0
    bps = bps or {}
    bps[#bps + 1] = PCSX.addBreakpoint(tonumber(w[2]), 'Exec', 4, name, function()
      n = n + 1
      if n <= 200 or (trace_from and frame >= trace_from and frame <= trace_until) then
        local r = PCSX.getRegisters().GPR.n
        L(string.format('f=%d bp %s #%d a0 %08x a1 %08x a2 %08x ra %08x', frame, name, n, r.a0, r.a1, r.a2, r.ra))
      end
      return true
    end)
    next_step()
  elseif c == 'trace16' then
    -- trace16 <addr> <from> <to>: log a halfword at each vblank and each main-loop frame between
    -- the vblanks from and to (needs ST_DEBUG); arms and goes on
    trace_from, trace_until, trace_addr = tonumber(w[3]), tonumber(w[4]), tonumber(w[2])
    bps = bps or {}
    bps[#bps + 1] = PCSX.addBreakpoint(bit.band(trace_addr, 0x1fffff), 'Write', 1, 'trace_write', function()
      if frame >= trace_from and frame <= trace_until then
        local r = PCSX.getRegisters()
        L(string.format('f=%d trace write pc %08x ra %08x sr %08x', frame, r.pc, r.GPR.n.ra, r.CP0.n.Status))
      end
      return true
    end)
    bps[#bps + 1] = PCSX.addBreakpoint(0x800153b4, 'Exec', 4, 'trace_handler', function()
      if frame >= trace_from and frame <= trace_until then L(string.format('f=%d trace handler %04x', frame, r16(trace_addr))) end
      return true
    end)
    bps[#bps + 1] = PCSX.addBreakpoint(0x8005735c, 'Exec', 4, 'trace_frame', function()
      if frame >= trace_from and frame <= trace_until then L(string.format('f=%d trace frame %04x', frame, r16(trace_addr))) end
      return true
    end)
    next_step()
  elseif c == 'mark' then
    L(string.format('f=%d mark %s | %s', frame, table.concat(w, ' ', 2), status())); next_step()
  elseif c == 'quit' then
    set_buttons({})
    sched:write(string.format('%d quit\n', frame + (tonumber(w[2]) or 0)))
    L(string.format('f=%d quit | %s', frame, status()))
    sched:close(); log:close(); PCSX.quit(0)
  else
    L('unknown step ' .. c); next_step()
  end
end

Listener = PCSX.Events.createEventListener('GPU::Vsync', function()
  frame = frame + 1
  if trace_until and frame >= trace_from and frame <= trace_until then L(string.format('f=%d trace vblank %04x', frame, r16(trace_addr))) end
  if frame % every == 0 then L(string.format('f=%d %s', frame, status())) end
  local s0 = -1
  while s0 ~= step do s0 = step; do_step() end
  if step <= #plan then log:flush() end
end)
L('planner.lua loaded')
