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
--   until_map <n> [limit]    wait until area n is loaded and the loader idle
--   until_ingame [limit]     wait until ST.EXE has placed the player (max HP, a position)
--   until_prog <n> [limit]   wait until PSX.EXE's program byte is n (1 TITLE, 2 OPTXT, 3 ST)
--   tap_until <BUTTON> <n> <period> [limit]   tap the button every period vblanks until program n
--   shot <name>, dump <name>, save <name>, mark <text>, quit
-- Environment: ST_OUT, ST_PLAN, ST_SPEED (default 16), ST_EVERY (log the player every n vblanks, 6)
local out = os.getenv('ST_OUT')
PCSX.settings.spu.Speed = tonumber(os.getenv('ST_SPEED') or '16')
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
  elseif c == 'face' then
    local d = steer(tonumber(w[2]), false)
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
  elseif c == 'dump' then
    local f = io.open(out .. '/' .. w[2] .. '.ram', 'wb'); f:write(ffi.string(mem, 0x200000)); f:close()
    L(string.format('f=%d dump %s | %s', frame, w[2], status())); next_step()
  elseif c == 'save' then
    local s = PCSX.createSaveState()
    local f = Support.File.open(out .. '/' .. w[2] .. '.sstate', 'TRUNCATE'); f:writeMoveSlice(s); f:close()
    L(string.format('f=%d save %s | %s', frame, w[2], status())); next_step()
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
  if frame % every == 0 then L(string.format('f=%d %s', frame, status())) end
  local s0 = -1
  while s0 ~= step do s0 = step; do_step() end
  log:flush()
end)
L('planner.lua loaded')
