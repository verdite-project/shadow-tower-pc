-- The retail side of the SPU event trace (docs/AUDIO.md, "Verification"): loaded by state.lua when
-- ST_SPU_TRACE is set; writes $ST_OUT/spu.trace in the format of the port's --spu-trace
-- (port/sdk/snd.c). Each line: the vblank (since power-on here, since the port's start there;
-- spu_compare.py aligns both on the main-loop frames), the main-loop frames entered so far, then
--   FR                                    a main-loop frame was entered in this vblank
--   U vab prog tone note fine voll volr = voice   SsUtKeyOn and what it returned
--   f voice vab prog tone note            SsUtKeyOff
--   F voice                               SsUtKeyOffV
--   O mask                                libsnd's flush wrote KOFF (pending key-off voices)
--   K voice pitch volL volR start adsr1 adsr2   libsnd's flush keyed the voice on, with its registers
-- Addresses: retail ST.EXE's Psy-Q 4.2 LIBSND (decomp config/retail/functions_vendored.tsv) and its
-- globals (_svm_okon 0x801e8ef0, _svm_okof 0x801e95f8, the voice register shadow 0x801e9430).
local mem = PCSX.getMemPtr()
local m16 = ffi.cast('uint16_t *', mem)
local m32 = ffi.cast('int32_t *', mem)
local band, rshift = bit.band, bit.rshift
local out = io.open(os.getenv('ST_OUT') .. '/spu.trace', 'w')
local vb, frames = 0, 0
out:write('# PCSX-Redux SPU interpolation setting: ' .. tostring(PCSX.settings.spu.Interpolation) .. string.char(10))

local function st_running() return mem[0x103F0] == 3 end
local function regs() return PCSX.getRegisters().GPR.n end
local function u32(x) return band(tonumber(x), 0xffffffff) % 4294967296 end
local function s16(x) x = band(tonumber(x), 0xffff); if x >= 0x8000 then x = x - 0x10000 end; return x end
local function rd16(a) return m16[rshift(band(a, 0x1fffff), 1)] end
local function rd32(a) return m32[rshift(band(a, 0x1fffff), 2)] end
local function W(fmt, ...) out:write(string.format('%d %d ' .. fmt .. '\n', vb, frames, ...)); out:flush() end

SPU_VSYNC = PCSX.Events.createEventListener('GPU::Vsync', function() vb = vb + 1 end)

SPU_BP_FRAME = PCSX.addBreakpoint(0x8005735c, 'Exec', 4, 'spu_frame', function()
  if st_running() then frames = frames + 1; W('FR') end
  return true
end)

-- SsUtKeyOn: the arguments at entry, the voice at the return address
local pending = nil
local ret_bps = {}
SPU_BP_KEYON = PCSX.addBreakpoint(0x8006ecf4, 'Exec', 4, 'spu_keyon', function()
  if not st_running() then return true end
  local r = regs()
  local sp = u32(r.sp)
  pending = { s16(r.a0), s16(r.a1), s16(r.a2), s16(r.a3), s16(rd32(sp + 16)), s16(rd32(sp + 20)), s16(rd32(sp + 24)) }
  local ra = u32(r.ra)
  if not ret_bps[ra] then
    ret_bps[ra] = PCSX.addBreakpoint(ra, 'Exec', 4, 'spu_keyon_ret', function()
      if pending then
        local p = pending; pending = nil
        W('U %d %d %d %d %d %d %d = %d', p[1], p[2], p[3], p[4], p[5], p[6], p[7], s16(regs().v0))
      end
      return true
    end)
  end
  return true
end)

SPU_BP_KEYOFF = PCSX.addBreakpoint(0x8006f054, 'Exec', 4, 'spu_keyoff', function()
  if st_running() then
    local r = regs()
    W('f %d %d %d %d %d', s16(r.a0), s16(r.a1), s16(r.a2), s16(r.a3), s16(rd32(u32(r.sp) + 16)))
  end
  return true
end)

SPU_BP_KEYOFFV = PCSX.addBreakpoint(0x8006f504, 'Exec', 4, 'spu_keyoffv', function()
  if st_running() then W('F %d', s16(regs().a0)) end
  return true
end)

-- _SsVmFlush's entry: what it is about to write (it first clears okon's bits that okof has)
SPU_BP_FLUSH = PCSX.addBreakpoint(0x80070894, 'Exec', 4, 'spu_flush', function()
  if not st_running() then return true end
  local okon = rd16(0x801e8ef0) + band(rd16(0x801e8ef2), 0xff) * 65536
  local okof = rd16(0x801e95f8) + band(rd16(0x801e95fa), 0xff) * 65536
  okon = band(okon, bit.bnot(okof))
  if okof ~= 0 then W('O %06x', okof) end
  for v = 0, 23 do
    if band(okon, bit.lshift(1, v)) ~= 0 then
      local s = 0x801e9430 + v * 16
      W('K %d %04x %04x %04x %04x %04x %04x', v, rd16(s + 4), band(rd16(s), 0x7fff), band(rd16(s + 2), 0x7fff),
        rd16(s + 6), rd16(s + 8), rd16(s + 10))
    end
  end
  return true
end)
