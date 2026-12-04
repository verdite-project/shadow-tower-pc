// Minimal R3000 interpreter for calling retail LIBGTE routines.
// Integer ISA + COP2 routed to verditeST's Gte.cs. No load-delay emulation
// (the hand-written LIBGTE code never depends on it), no exceptions: a
// break/syscall/unknown opcode throws.
using RecompOne.Runtime;

sealed class Mips
{
    public readonly byte[] Ram = new byte[2 * 1024 * 1024];
    public readonly byte[] Scratch = new byte[1024];
    public readonly uint[] R = new uint[32];
    public uint Hi, Lo, Pc;
    public long Steps;
    public uint LoadAddr;

    public Mips(string exe)
    {
        var d = File.ReadAllBytes(exe);
        LoadAddr = BitConverter.ToUInt32(d, 0x18);
        uint size = BitConverter.ToUInt32(d, 0x1C);
        Buffer.BlockCopy(d, 0x800, Ram, (int)(LoadAddr & 0x1FFFFF), (int)Math.Min(size, (uint)(d.Length - 0x800)));
    }

    public Span<byte> Mem(uint addr, int len)
    {
        uint p = addr & 0x1FFFFFFF;
        if (p < 0x800000) return Ram.AsSpan((int)(p & 0x1FFFFF), len);
        if (p >= 0x1F800000 && p < 0x1F800400) return Scratch.AsSpan((int)(p - 0x1F800000), len);
        throw new Exception($"bad address {addr:X8} at pc {Pc:X8}");
    }
    public uint Lw(uint a) { if ((a & 3) != 0) throw new Exception($"unaligned lw {a:X8} pc {Pc:X8}"); return BitConverter.ToUInt32(Mem(a, 4)); }
    public ushort Lhu(uint a) { if ((a & 1) != 0) throw new Exception($"unaligned lh {a:X8} pc {Pc:X8}"); return BitConverter.ToUInt16(Mem(a, 2)); }
    public byte Lbu(uint a) => Mem(a, 1)[0];
    public void Sw(uint a, uint v) { if ((a & 3) != 0) throw new Exception($"unaligned sw {a:X8} pc {Pc:X8}"); BitConverter.TryWriteBytes(Mem(a, 4), v); }
    public void Sh(uint a, uint v) { if ((a & 1) != 0) throw new Exception($"unaligned sh {a:X8} pc {Pc:X8}"); BitConverter.TryWriteBytes(Mem(a, 2), (ushort)v); }
    public void Sb(uint a, uint v) { Mem(a, 1)[0] = (byte)v; }

    public const uint Sentinel = 0x80000F00;

    // Call fn(a0..a3) with sp near the top of RAM; returns v0.
    public uint Call(uint fn, uint a0 = 0, uint a1 = 0, uint a2 = 0, uint a3 = 0, long maxSteps = 50_000_000)
    {
        R[4] = a0; R[5] = a1; R[6] = a2; R[7] = a3;
        R[29] = 0x801FFF00; R[31] = Sentinel; R[0] = 0;
        Pc = fn;
        uint next = Pc + 4;
        long steps = 0;
        while (Pc != Sentinel)
        {
            if (++steps > maxSteps) throw new Exception("step limit");
            uint ins = Lw(Pc);
            uint target = Exec(ins, out bool branch);
            R[0] = 0;
            if (branch)
            {
                // execute delay slot
                uint slotPc = Pc + 4;
                Pc = slotPc;
                uint slot = Lw(slotPc);
                Exec(slot, out bool b2);
                if (b2) throw new Exception($"branch in delay slot at {slotPc:X8}");
                R[0] = 0;
                Pc = target;
            }
            else Pc += 4;
        }
        Steps += steps;
        return R[2];
    }

    static int Se16(uint v) => (short)(v & 0xFFFF);

    // Executes one instruction. Returns branch target when branch==true.
    uint Exec(uint ins, out bool branch)
    {
        branch = false;
        uint op = ins >> 26, rs = (ins >> 21) & 31, rt = (ins >> 16) & 31, rd = (ins >> 11) & 31, sa = (ins >> 6) & 31, fn = ins & 63;
        uint imm = ins & 0xFFFF; int simm = Se16(ins);
        uint s = R[rs], t = R[rt];
        switch (op)
        {
            case 0:
                switch (fn)
                {
                    case 0x00: R[rd] = t << (int)sa; return 0;
                    case 0x02: R[rd] = t >> (int)sa; return 0;
                    case 0x03: R[rd] = (uint)((int)t >> (int)sa); return 0;
                    case 0x04: R[rd] = t << (int)(s & 31); return 0;
                    case 0x06: R[rd] = t >> (int)(s & 31); return 0;
                    case 0x07: R[rd] = (uint)((int)t >> (int)(s & 31)); return 0;
                    case 0x08: branch = true; return s;
                    case 0x09: { uint ret = Pc + 8; branch = true; R[rd] = ret; return s; }
                    case 0x0C: throw new Exception($"syscall at {Pc:X8}");
                    case 0x0D: throw new BreakException($"break {(ins >> 6) & 0xFFFFF} at {Pc:X8}");
                    case 0x10: R[rd] = Hi; return 0;
                    case 0x11: Hi = s; return 0;
                    case 0x12: R[rd] = Lo; return 0;
                    case 0x13: Lo = s; return 0;
                    case 0x18: { long p = (long)(int)s * (int)t; Lo = (uint)p; Hi = (uint)(p >> 32); return 0; }
                    case 0x19: { ulong p = (ulong)s * t; Lo = (uint)p; Hi = (uint)(p >> 32); return 0; }
                    case 0x1A:
                        {
                            int n = (int)s, dv = (int)t;
                            if (dv == 0) { Lo = n >= 0 ? 0xFFFFFFFF : 1; Hi = (uint)n; }
                            else if (n == int.MinValue && dv == -1) { Lo = 0x80000000; Hi = 0; }
                            else { Lo = (uint)(n / dv); Hi = (uint)(n % dv); }
                            return 0;
                        }
                    case 0x1B:
                        if (t == 0) { Lo = 0xFFFFFFFF; Hi = s; } else { Lo = s / t; Hi = s % t; }
                        return 0;
                    case 0x20: case 0x21: R[rd] = s + t; return 0; // add overflow trap ignored
                    case 0x22: case 0x23: R[rd] = s - t; return 0;
                    case 0x24: R[rd] = s & t; return 0;
                    case 0x25: R[rd] = s | t; return 0;
                    case 0x26: R[rd] = s ^ t; return 0;
                    case 0x27: R[rd] = ~(s | t); return 0;
                    case 0x2A: R[rd] = (int)s < (int)t ? 1u : 0u; return 0;
                    case 0x2B: R[rd] = s < t ? 1u : 0u; return 0;
                }
                break;
            case 1:
                {
                    bool cond = rt switch { 0 or 0x10 => (int)s < 0, 1 or 0x11 => (int)s >= 0, _ => throw new Exception($"regimm {rt} at {Pc:X8}") };
                    if (rt >= 0x10) R[31] = Pc + 8;
                    branch = true;
                    return cond ? Pc + 4 + (uint)(simm << 2) : Pc + 8;
                }
            case 2: branch = true; return ((Pc + 4) & 0xF0000000) | ((ins & 0x3FFFFFF) << 2);
            case 3: branch = true; R[31] = Pc + 8; return ((Pc + 4) & 0xF0000000) | ((ins & 0x3FFFFFF) << 2);
            case 4: branch = true; return s == t ? Pc + 4 + (uint)(simm << 2) : Pc + 8;
            case 5: branch = true; return s != t ? Pc + 4 + (uint)(simm << 2) : Pc + 8;
            case 6: branch = true; return (int)s <= 0 ? Pc + 4 + (uint)(simm << 2) : Pc + 8;
            case 7: branch = true; return (int)s > 0 ? Pc + 4 + (uint)(simm << 2) : Pc + 8;
            case 8: case 9: R[rt] = s + (uint)simm; return 0;
            case 10: R[rt] = (int)s < simm ? 1u : 0u; return 0;
            case 11: R[rt] = s < (uint)simm ? 1u : 0u; return 0;
            case 12: R[rt] = s & imm; return 0;
            case 13: R[rt] = s | imm; return 0;
            case 14: R[rt] = s ^ imm; return 0;
            case 15: R[rt] = imm << 16; return 0;
            case 0x10:
                if (rs == 0) { R[rt] = 0; return 0; } // mfc0 (SR): reads 0
                if (rs == 4) return 0;               // mtc0 ignored
                break;
            case 0x12:
                if ((ins & (1u << 25)) != 0) { Gte.Execute(ins & 0x1FFFFFF); return 0; }
                switch (rs)
                {
                    case 0: R[rt] = Gte.Read((int)rd); return 0;
                    case 2: R[rt] = Gte.ReadControl((int)rd); return 0;
                    case 4: Gte.Write((int)rd, t); return 0;
                    case 6: Gte.WriteControl((int)rd, t); return 0;
                }
                break;
            case 0x20: R[rt] = (uint)(sbyte)Lbu(s + (uint)simm); return 0;
            case 0x21: R[rt] = (uint)(short)Lhu(s + (uint)simm); return 0;
            case 0x23: R[rt] = Lw(s + (uint)simm); return 0;
            case 0x24: R[rt] = Lbu(s + (uint)simm); return 0;
            case 0x25: R[rt] = Lhu(s + (uint)simm); return 0;
            case 0x28: Sb(s + (uint)simm, t); return 0;
            case 0x29: Sh(s + (uint)simm, t); return 0;
            case 0x2B: Sw(s + (uint)simm, t); return 0;
            case 0x32: Gte.LoadWord((int)rt, Lw(s + (uint)simm)); return 0;
            case 0x3A: Sw(s + (uint)simm, Gte.StoreWord((int)rt)); return 0;
        }
        throw new Exception($"unhandled instruction {ins:X8} at {Pc:X8}");
    }
}

sealed class BreakException : Exception { public BreakException(string m) : base(m) { } }
