// Differential harness: retail LIBGTE MIPS code (interpreted, COP2 = verditeST's Gte.cs)
// vs the C replacement (port/gte, built as the libgte_ref library with -DSTGTE_COMPAT_FINAL_SUM
// so its GTE uses Gte.cs's MAC overflow model). See ../README.md; run it through ../run.sh.
//
// usage: LibgteVsRetail <ST.EXE> <VS.EXE> [vectors per function = 100000] [vectors per RCpoly
//        ndiv 1-3 = 12000 (ndiv 4-5 get NR/50)] [only functions whose name starts with this]
// The EXEs are read from the given paths at run time; nothing from them is stored.
using System.Runtime.InteropServices;
using RecompOne.Runtime;

static unsafe class N
{
    const string D = "libgte_ref"; // libgte_ref.dll / liblibgte_ref.so / libgte_ref.so
    [DllImport(D)] public static extern void stgte_reset();
    [DllImport(D)] public static extern uint stgte_mfc2(uint r);
    [DllImport(D)] public static extern void stgte_mtc2(uint r, uint v);
    [DllImport(D)] public static extern uint stgte_cfc2(uint r);
    [DllImport(D)] public static extern void stgte_ctc2(uint r, uint v);
    [DllImport(D)] public static extern int rsin(int a);
    [DllImport(D)] public static extern int rcos(int a);
    [DllImport(D)] public static extern int stgte_catan(int a);
    [DllImport(D)] public static extern int ratan2(int y, int x);
    [DllImport(D)] public static extern int SquareRoot0(int a);
    [DllImport(D)] public static extern void InvSquareRoot(int a, byte* b, byte* c);
    [DllImport(D)] public static extern int VectorNormalS(byte* a, byte* b);
    [DllImport(D)] public static extern int VectorNormalSS(byte* a, byte* b);
    [DllImport(D)] public static extern void MatrixNormal(byte* a, byte* b);
    [DllImport(D)] public static extern void InitGeom();
    [DllImport(D)] public static extern void SetTransMatrix(byte* a);
    [DllImport(D)] public static extern void gteMIMefunc(byte* a, byte* b, int n, int p);
    [DllImport(D)] public static extern byte* MulMatrix(byte* a, byte* b);
    [DllImport(D)] public static extern byte* MulMatrix2(byte* a, byte* b);
    [DllImport(D)] public static extern byte* CompMatrix(byte* a, byte* b, byte* c);
    [DllImport(D)] public static extern byte* ApplyMatrix(byte* a, byte* b, byte* c);
    [DllImport(D)] public static extern byte* ApplyMatrixSV(byte* a, byte* b, byte* c);
    [DllImport(D)] public static extern byte* TransMatrix(byte* a, byte* b);
    [DllImport(D)] public static extern byte* ScaleMatrix(byte* a, byte* b);
    [DllImport(D)] public static extern byte* TransposeMatrix(byte* a, byte* b);
    [DllImport(D)] public static extern byte* RotMatrix(byte* a, byte* b);
    [DllImport(D)] public static extern byte* RotMatrixYXZ(byte* a, byte* b);
    [DllImport(D)] public static extern byte* RotMatrixZYX(byte* a, byte* b);
    [DllImport(D)] public static extern byte* RotMatrixX(int r, byte* b);
    [DllImport(D)] public static extern byte* RotMatrixY(int r, byte* b);
    [DllImport(D)] public static extern byte* RotMatrixZ(int r, byte* b);
    [DllImport(D)] public static extern byte* RotMatrixZYX_gte(byte* a, byte* b);
    [DllImport(D)] public static extern long shim_rcpoly(int kind, byte* img, uint emuDivp, byte* prim, uint primEmu, byte* ot);
    [DllImport(D)] public static extern int shim_sizes(int w);
    [DllImport(D)] public static extern short* stgte_tables_image(out nuint n);
}

unsafe static class Program
{
    static ulong _s = 0x9E3779B97F4A7C15UL;
    static uint Rnd() { _s ^= _s << 13; _s ^= _s >> 7; _s ^= _s << 17; return (uint)(_s >> 16); }
    static int RR(int lo, int hi) => lo + (int)(Rnd() % (uint)(hi - lo + 1));
    static uint S16(int v) => (uint)(ushort)(short)v;
    static uint Pack(int lo, int hi) => S16(lo) | (S16(hi) << 16);
    static readonly int[] E16 = { 0, 1, -1, 2, 0x7FFF, -0x8000, 4096, -4096, 1024, -1024, 2048, -2048, 3072, 4095, -4095, 0x1000, 0x7FFE, -0x7FFF };
    static readonly uint[] E32 = { 0, 1, 0xFFFFFFFF, 2, 0x7FFFFFFF, 0x80000000, 4096, 0xFFFFF000, 0x10000, 0xFFFF, 0x8000, 0xFFFF8000, 0x7FFF, 0x00200000, 0x001FFFFF, 0x7FE00000, 0x40000000, 0xC0000000, 3, 0x80000001 };
    static int Edge16() => (Rnd() % 4 == 0) ? (short)Rnd() : E16[Rnd() % (uint)E16.Length];
    static uint Edge32() => (Rnd() % 4 == 0) ? Rnd() : E32[Rnd() % (uint)E32.Length] + (Rnd() % 3 == 0 ? (uint)RR(-2, 2) : 0);

    // ---- GTE state ------------------------------------------------------------
    static void RandomState(uint[] data, uint[] ctrl, int mode)
    {
        for (int i = 0; i < 32; i++) { data[i] = Rnd(); ctrl[i] = Rnd(); }
        if (mode == 0) return;
        if (mode == 2)
        {
            for (int i = 0; i < 32; i++) { data[i] = (uint)Edge16() & 0xFFFF | ((uint)Edge16() << 16); ctrl[i] = Edge32(); }
            return;
        }
        for (int k = 0; k < 3; k++) { data[k * 2] = Pack(RR(-4096, 4096), RR(-4096, 4096)); data[k * 2 + 1] = S16(RR(-4096, 4096)); }
        data[8] = S16(RR(0, 4096));
        for (int i = 9; i < 12; i++) data[i] = S16(RR(-8192, 8192));
        for (int i = 12; i < 15; i++) data[i] = Pack(RR(-500, 500), RR(-500, 500));
        for (int i = 16; i < 20; i++) data[i] = (uint)RR(0, 0x8000);
        for (int i = 0; i < 5; i++) ctrl[i] = Pack(RR(-4096, 4096), RR(-4096, 4096));
        for (int i = 5; i < 8; i++) ctrl[i] = (uint)RR(-20000, 20000);
        ctrl[7] = (uint)RR(-500, 30000);
        for (int i = 8; i < 13; i++) ctrl[i] = Pack(RR(-4096, 4096), RR(-4096, 4096));
        for (int i = 13; i < 16; i++) ctrl[i] = (uint)RR(0, 0xFFF);
        for (int i = 16; i < 21; i++) ctrl[i] = Pack(RR(0, 4096), RR(0, 4096));
        for (int i = 21; i < 24; i++) ctrl[i] = (uint)RR(0, 0xFFF);
        ctrl[24] = (uint)(RR(0, 320) << 16); ctrl[25] = (uint)(RR(0, 240) << 16);
        ctrl[26] = (uint)RR(0, 1024); ctrl[27] = S16(RR(-500, 0)); ctrl[28] = (uint)RR(0, 0x1800000);
        ctrl[29] = (uint)RR(0, 0x200); ctrl[30] = (uint)RR(0, 0x200);
    }
    static readonly int[] DataWritable = Enumerable.Range(0, 32).Where(r => r != 15 && r != 28 && r != 29 && r != 31).ToArray();
    static void LoadGte(uint[] data, uint[] ctrl)
    {
        N.stgte_reset();
        foreach (var r in DataWritable) { Gte.Write(r, data[r]); N.stgte_mtc2((uint)r, data[r]); }
        for (int r = 0; r < 32; r++) { Gte.WriteControl(r, ctrl[r]); N.stgte_ctc2((uint)r, ctrl[r]); }
    }
    static string? CompareGte()
    {
        for (int r = 0; r < 32; r++) { uint a = Gte.Read(r), b = N.stgte_mfc2((uint)r); if (a != b) return $"GTE data r{r}: retail={a:X8} c={b:X8}"; }
        for (int r = 0; r < 32; r++) { uint a = Gte.ReadControl(r), b = N.stgte_cfc2((uint)r); if (a != b) return $"GTE ctrl c{r}: retail={a:X8} c={b:X8}"; }
        return null;
    }

    // ---- arena ------------------------------------------------------------------
    const uint EmuBase = 0x80100000;
    const int ArenaSize = 0x11000;
    static byte* H = (byte*)NativeMemory.AlignedAlloc(ArenaSize, 64);
    static Mips cpu = null!;
    static uint P(int off) => EmuBase + (uint)off;
    static byte* HP(int off) => H + off;
    static void W8(int off, uint v) { cpu.Ram[(EmuBase & 0x1FFFFF) + off] = (byte)v; H[off] = (byte)v; }
    static void W16(int off, uint v) { W8(off, v); W8(off + 1, v >> 8); }
    static void W32(int off, uint v) { W16(off, v); W16(off + 2, v >> 16); }
    static void FillRandom(int size)
    {
        int b = (int)(EmuBase & 0x1FFFFF);
        for (int i = 0; i < size; i += 4) { uint v = Rnd(); BitConverter.TryWriteBytes(cpu.Ram.AsSpan(b + i, 4), v); *(uint*)(H + i) = v; }
    }
    static string? CompareArena(int size, HashSet<int>? skip = null)
    {
        int b = (int)(EmuBase & 0x1FFFFF);
        for (int i = 0; i < size; i++)
        {
            if (skip != null && skip.Contains(i)) continue;
            if (cpu.Ram[b + i] != H[i]) return $"byte +0x{i:X}: retail={cpu.Ram[b + i]:X2} c={H[i]:X2}";
        }
        return null;
    }

    // inputs
    static void Matrix(int off, int mode)
    {
        if (mode == 0) return; // random bytes already
        for (int i = 0; i < 9; i++) W16(off + 2 * i, mode == 1 ? (Rnd() % 8 == 0 ? (uint)RR(-32768, 32767) : S16(RR(-4096, 4096))) : (uint)Edge16());
        for (int i = 0; i < 3; i++) W32(off + 20 + 4 * i, mode == 1 ? (uint)RR(-(1 << 20), 1 << 20) : Edge32());
    }
    static void SVec(int off, int mode, int range = 4096)
    {
        if (mode == 0) return;
        for (int i = 0; i < 3; i++) W16(off + 2 * i, mode == 1 ? S16(RR(-range, range)) : (uint)Edge16());
    }
    static void Vec(int off, int mode, int range = 4096)
    {
        if (mode == 0) return;
        for (int i = 0; i < 3; i++) W32(off + 4 * i, mode == 1 ? (uint)RR(-range, range) : Edge32());
    }
    static uint Angle32(int mode) => mode == 0 ? Rnd() : mode == 1 ? (uint)RR(-20000, 20000) : Edge32();
    static void Angles(int off, int mode)
    {
        if (mode == 0) return;
        for (int i = 0; i < 3; i++) W16(off + 2 * i, mode == 1 ? S16(RR(-8192, 8192)) : (uint)Edge16());
    }

    // ---- runner -----------------------------------------------------------------
    enum Ret { None, Value, Pointer }
    record struct Call(uint A0, uint A1, uint A2, uint A3, Func<long> Native);

    static int totalBad, totalRun;
    static readonly List<string> Summary = new();

    static void Run(string name, Mips m, uint fn, int n, Ret ret, Func<int, Call> setup, int region = 0x200, Func<HashSet<int>>? skip = null, int[]? modeWeights = null)
    {
        cpu = m;
        var data = new uint[32]; var ctrl = new uint[32];
        var bad = new int[3]; var cnt = new int[3]; int traps = 0;
        string? first = null;
        for (int t = 0; t < n; t++)
        {
            int mode = t % 3;
            RandomState(data, ctrl, mode);
            LoadGte(data, ctrl);
            FillRandom(region);
            var c = setup(mode);
            uint v0;
            try { v0 = m.Call(fn, c.A0, c.A1, c.A2, c.A3); }
            catch (BreakException) { traps++; continue; }
            long nv = c.Native();
            cnt[mode]++;
            string? d = null;
            if (ret == Ret.Value && (uint)nv != v0) d = $"return retail={v0:X8} c={(uint)nv:X8}";
            if (ret == Ret.Pointer && (uint)(EmuBase + (nv - (long)H)) != v0) d = $"return retail={v0:X8} c=+{nv - (long)H:X}";
            d ??= CompareArena(region, skip?.Invoke());
            d ??= CompareGte();
            if (d != null)
            {
                bad[mode]++;
                if (first == null) first = $"mode {mode} args {c.A0:X8} {c.A1:X8} {c.A2:X8} {c.A3:X8}: {d}";
            }
        }
        int run = cnt.Sum(), nb = bad.Sum();
        totalRun += run; totalBad += nb;
        string line = $"{name,-26} agree {run - nb}/{run} (random {cnt[0] - bad[0]}/{cnt[0]}, game {cnt[1] - bad[1]}/{cnt[1]}, edge {cnt[2] - bad[2]}/{cnt[2]})" + (traps > 0 ? $", {traps} retail traps excluded" : "");
        Console.WriteLine(line); Summary.Add(line);
        if (first != null) Console.WriteLine("    first: " + first);
    }

    static int Main(string[] args)
    {
        if (args.Length < 2 || !File.Exists(args[0]) || !File.Exists(args[1]))
        {
            Console.Error.WriteLine("usage: LibgteVsRetail <ST.EXE> <VS.EXE> [N per function] [N per RCpoly] [name prefix]");
            return 2;
        }
        string stExe = args[0], vsExe = args[1];
        int N1 = args.Length > 2 ? int.Parse(args[2]) : 100000;
        int NR = args.Length > 3 ? int.Parse(args[3]) : 12000;
        string only = args.Length > 4 ? args[4] : "";
        Gte.FastLighting = false; Gte.LightCache = false;
        var st = new Mips(stExe);
        var vs = new Mips(vsExe);
        Console.WriteLine($"ST load {st.LoadAddr:X8}, VS load {vs.LoadAddr:X8}; sizes FT3 {N.shim_sizes(0)} GT3 {N.shim_sizes(1)} FT4 {N.shim_sizes(2)} GT4 {N.shim_sizes(3)} MATRIX {N.shim_sizes(4)} RVECTOR {N.shim_sizes(5)}");
        bool Want(string s) => only == "" || s.StartsWith(only);

        // tables vs ST.EXE image
        {
            var img = N.stgte_tables_image(out nuint cnt);
            int b = (int)(0x80081710 & 0x1FFFFF), diffs = 0;
            for (int i = 0; i < (int)cnt; i++) if (BitConverter.ToInt16(st.Ram, b + 2 * i) != img[i]) diffs++;
            Console.WriteLine($"table block vs ST.EXE 0x80081710: {(int)cnt} halfwords, {diffs} differ");
        }

        if (Want("rsin")) Run("rsin", st, 0x800743f4, N1, Ret.Value, mode => { uint a = Angle32(mode); return new Call(a, 0, 0, 0, () => N.rsin((int)a)); });
        if (Want("rcos")) Run("rcos", st, 0x800744c4, N1, Ret.Value, mode => { uint a = Angle32(mode); return new Call(a, 0, 0, 0, () => N.rcos((int)a)); });
        if (Want("catan")) Run("catan", st, 0x80074564, N1, Ret.Value, mode => { uint a = mode == 0 ? Rnd() : mode == 1 ? (uint)RR(-(1 << 17), 1 << 17) : Edge32(); return new Call(a, 0, 0, 0, () => N.stgte_catan((int)a)); });
        if (Want("ratan2")) Run("ratan2", st, 0x80076ea4, N1, Ret.Value, mode =>
        {
            uint y, x;
            if (mode == 0) { y = Rnd(); x = Rnd(); if (Rnd() % 2 == 0) { y = (uint)((int)y >> RR(0, 31)); x = (uint)((int)x >> RR(0, 31)); } }
            else if (mode == 1) { y = (uint)RR(-40000, 40000); x = (uint)RR(-40000, 40000); }
            else { y = Edge32(); x = Edge32(); }
            return new Call(y, x, 0, 0, () => N.ratan2((int)y, (int)x));
        });
        if (Want("SquareRoot0")) Run("SquareRoot0", st, 0x800746c4, N1, Ret.Value, mode => { uint a = mode == 0 ? Rnd() : mode == 1 ? (uint)RR(0, 1 << 24) : Edge32(); if (mode == 0 && Rnd() % 2 == 0) a >>= RR(0, 31); return new Call(a, 0, 0, 0, () => N.SquareRoot0((int)a)); });
        if (Want("InvSquareRoot")) Run("InvSquareRoot", st, 0x80074754, N1, Ret.None, mode => { uint a = mode == 0 ? Rnd() : mode == 1 ? (uint)RR(0, 1 << 24) : Edge32(); if (mode == 0 && Rnd() % 2 == 0) a >>= RR(0, 31); return new Call(a, P(0), P(4), 0, () => { N.InvSquareRoot((int)a, HP(0), HP(4)); return 0; }); });
        if (Want("VectorNormalSS")) Run("VectorNormalSS", st, 0x80074824, N1, Ret.Value, mode => { SVec(0, mode, 8192); return new Call(P(0), P(0x20), 0, 0, () => N.VectorNormalSS(HP(0), HP(0x20))); });
        if (Want("VectorNormalS")) Run("VectorNormalS", st, 0x800747e0, N1, Ret.Value, mode => { Vec(0, mode, 8192); return new Call(P(0), P(0x20), 0, 0, () => N.VectorNormalS(HP(0), HP(0x20))); });
        if (Want("MatrixNormal")) Run("MatrixNormal", st, 0x80074914, N1, Ret.None, mode => { Matrix(0, mode); return new Call(P(0), P(0x40), 0, 0, () => { N.MatrixNormal(HP(0), HP(0x40)); return 0; }); });
        if (Want("MatrixNormal")) Run("MatrixNormal (n==m)", st, 0x80074914, N1 / 4, Ret.None, mode => { Matrix(0, mode); return new Call(P(0), P(0), 0, 0, () => { N.MatrixNormal(HP(0), HP(0)); return 0; }); });
        if (Want("InitGeom")) Run("InitGeom (after _patch_gte)", st, 0x80074658, N1 / 10, Ret.None, mode => new Call(0, 0, 0, 0, () => { N.InitGeom(); return 0; }));
        if (Want("gteMIMefunc")) Run("gteMIMefunc", st, 0x80074a04, N1, Ret.None, mode =>
        {
            int n = RR(1, 16); uint p = mode == 0 ? Rnd() : mode == 1 ? (uint)RR(0, 4096) : Edge32();
            for (int i = 0; i < n; i++) { SVec(i * 8, mode); SVec(0x100 + i * 8, mode); }
            return new Call(P(0), P(0x100), (uint)n, p, () => { N.gteMIMefunc(HP(0), HP(0x100), n, (int)p); return 0; });
        });
        if (Want("MulMatrix")) Run("MulMatrix", st, 0x80074a84, N1, Ret.Pointer, mode => { Matrix(0, mode); Matrix(0x40, mode); return new Call(P(0), P(0x40), 0, 0, () => (long)N.MulMatrix(HP(0), HP(0x40))); });
        if (Want("MulMatrix")) Run("MulMatrix (m0==m1)", st, 0x80074a84, N1 / 4, Ret.Pointer, mode => { Matrix(0, mode); return new Call(P(0), P(0), 0, 0, () => (long)N.MulMatrix(HP(0), HP(0))); });
        if (Want("MulMatrix2")) Run("MulMatrix2", st, 0x80074b94, N1, Ret.Pointer, mode => { Matrix(0, mode); Matrix(0x40, mode); return new Call(P(0), P(0x40), 0, 0, () => (long)N.MulMatrix2(HP(0), HP(0x40))); });
        if (Want("ApplyMatrix")) Run("ApplyMatrix", st, 0x80074ca4, N1, Ret.Pointer, mode => { Matrix(0, mode); SVec(0x40, mode); return new Call(P(0), P(0x40), P(0x60), 0, () => (long)N.ApplyMatrix(HP(0), HP(0x40), HP(0x60))); });
        if (Want("ApplyMatrixSV")) Run("ApplyMatrixSV", st, 0x80074cf4, N1, Ret.Pointer, mode => { Matrix(0, mode); SVec(0x40, mode); return new Call(P(0), P(0x40), P(0x60), 0, () => (long)N.ApplyMatrixSV(HP(0), HP(0x40), HP(0x60))); });
        if (Want("TransMatrix")) Run("TransMatrix", st, 0x80074d54, N1, Ret.Pointer, mode => { Matrix(0, mode); Vec(0x40, mode); return new Call(P(0), P(0x40), 0, 0, () => (long)N.TransMatrix(HP(0), HP(0x40))); });
        if (Want("ScaleMatrix")) Run("ScaleMatrix", st, 0x80074d84, N1, Ret.Pointer, mode => { Matrix(0, mode); Vec(0x40, mode, 16384); return new Call(P(0), P(0x40), 0, 0, () => (long)N.ScaleMatrix(HP(0), HP(0x40))); });
        if (Want("RotMatrix")) Run("RotMatrix", st, 0x80074ec4, N1, Ret.Pointer, mode => { Angles(0x40, mode); return new Call(P(0x40), P(0), 0, 0, () => (long)N.RotMatrix(HP(0x40), HP(0))); });
        if (Want("RotMatrixZYX")) Run("RotMatrixZYX", st, 0x80075154, N1, Ret.Pointer, mode => { Angles(0x40, mode); return new Call(P(0x40), P(0), 0, 0, () => (long)N.RotMatrixZYX(HP(0x40), HP(0))); });
        if (Want("RotMatrixX")) Run("RotMatrixX", st, 0x800753e4, N1, Ret.Pointer, mode => { Matrix(0, mode); uint a = Angle32(mode); return new Call(a, P(0), 0, 0, () => (long)N.RotMatrixX((int)a, HP(0))); });
        if (Want("RotMatrixY")) Run("RotMatrixY", st, 0x80075584, N1, Ret.Pointer, mode => { Matrix(0, mode); uint a = Angle32(mode); return new Call(a, P(0), 0, 0, () => (long)N.RotMatrixY((int)a, HP(0))); });
        if (Want("RotMatrixZ")) Run("RotMatrixZ", st, 0x80075724, N1, Ret.Pointer, mode => { Matrix(0, mode); uint a = Angle32(mode); return new Call(a, P(0), 0, 0, () => (long)N.RotMatrixZ((int)a, HP(0))); });
        if (Want("RotMatrixZYX_gte")) Run("RotMatrixZYX_gte", st, 0x800758c4, N1, Ret.Pointer, mode => { Angles(0x40, mode); return new Call(P(0x40), P(0), 0, 0, () => (long)N.RotMatrixZYX_gte(HP(0x40), HP(0))); });
        // VS.EXE-only routines
        if (Want("CompMatrix")) Run("CompMatrix (VS)", vs, 0x80042bf4, N1, Ret.Pointer, mode => { Matrix(0, mode); Matrix(0x40, mode); return new Call(P(0), P(0x40), P(0x80), 0, () => (long)N.CompMatrix(HP(0), HP(0x40), HP(0x80))); });
        if (Want("CompMatrix")) Run("CompMatrix (m2==m0)", vs, 0x80042bf4, N1 / 4, Ret.Pointer, mode => { Matrix(0, mode); Matrix(0x40, mode); return new Call(P(0), P(0x40), P(0), 0, () => (long)N.CompMatrix(HP(0), HP(0x40), HP(0))); });
        if (Want("CompMatrix")) Run("CompMatrix (m2==m1)", vs, 0x80042bf4, N1 / 4, Ret.Pointer, mode => { Matrix(0, mode); Matrix(0x40, mode); return new Call(P(0), P(0x40), P(0x40), 0, () => (long)N.CompMatrix(HP(0), HP(0x40), HP(0x40))); });
        if (Want("SetTransMatrix")) Run("SetTransMatrix (VS)", vs, 0x80043034, N1, Ret.None, mode => { Matrix(0, mode); return new Call(P(0), 0, 0, 0, () => { N.SetTransMatrix(HP(0)); return 0; }); });
        if (Want("TransposeMatrix")) Run("TransposeMatrix (VS)", vs, 0x80043054, N1, Ret.Pointer, mode => { Matrix(0, mode); return new Call(P(0), P(0x40), 0, 0, () => (long)N.TransposeMatrix(HP(0), HP(0x40))); });
        if (Want("TransposeMatrix")) Run("TransposeMatrix (in place)", vs, 0x80043054, N1 / 4, Ret.Pointer, mode => { Matrix(0, mode); return new Call(P(0), P(0), 0, 0, () => (long)N.TransposeMatrix(HP(0), HP(0))); });
        if (Want("RotMatrixYXZ")) Run("RotMatrixYXZ (VS)", vs, 0x80043324, N1, Ret.Pointer, mode => { Angles(0x40, mode); return new Call(P(0x40), P(0), 0, 0, () => (long)N.RotMatrixYXZ(HP(0x40), HP(0))); });

        // RCpoly
        string[] rcName = { "RCpolyFT3", "RCpolyGT3", "RCpolyFT4", "RCpolyGT4" };
        uint[] rcAddr = { 0x80075ac4, 0x80075ec4, 0x80076364, 0x80076884 };
        for (int kind = 0; kind < 4; kind++)
        {
            if (!Want(rcName[kind])) continue;
            int k = kind;
            Array.Clear(rcStat); rcPrims = 0;
            Run(rcName[k] + " ndiv1-3", st, rcAddr[k], NR, Ret.Pointer, mode => RcSetup(k, mode, RR(1, 3)), ArenaSize, () => RtnSkip(k));
            Console.WriteLine($"    outcomes (none/partial/all 4^ndiv prims) random {rcStat[0,0]}/{rcStat[0,1]}/{rcStat[0,2]}, game {rcStat[1,0]}/{rcStat[1,1]}/{rcStat[1,2]}, edge {rcStat[2,0]}/{rcStat[2,1]}/{rcStat[2,2]}; {rcPrims} prims compared");
            Run(rcName[k] + " ndiv4-5", st, rcAddr[k], Math.Max(30, NR / 50), Ret.Pointer, mode => RcSetup(k, mode, RR(4, 5)), ArenaSize, () => RtnSkip(k));
        }

        Console.WriteLine($"TOTAL agree {totalRun - totalBad}/{totalRun}; interpreted {st.Steps + vs.Steps} retail instructions");
        return totalBad == 0 ? 0 : 1;
    }

    static HashSet<int> RtnSkip(int kind)
    {
        var s = new HashSet<int>();
        for (int i = 0; i < 5; i++)
        {
            int off = kind < 2 ? 96 + 88 * i + 84 : 120 + 140 * i + 136;
            for (int j = 0; j < 4; j++) s.Add(off + j);
        }
        return s;
    }

    const int OtOff = 0x400, PrimOff = 0x1000;

    static void RVec(int off, int mode, int ofx, int ofy, int h)
    {
        if (mode == 0)
        {
            // fully random bytes, but keep sz sometimes small
            if (Rnd() % 2 == 0) W32(off + 20, (uint)RR(0, 2000));
            return;
        }
        for (int i = 0; i < 3; i++) W16(off + 2 * i, mode == 1 ? S16(RR(-3000, 3000)) : (uint)Edge16());
        if (mode == 1)
        {
            W16(off + 16, S16(ofx + RR(-400, 400)));
            W16(off + 18, S16(ofy + RR(-320, 320)));
            W32(off + 20, (uint)(Rnd() % 4 == 0 ? RR(0, h) : RR(0, 4 * h + 100)));
        }
        else
        {
            W16(off + 16, (uint)Edge16()); W16(off + 18, (uint)Edge16()); W32(off + 20, Edge32());
        }
    }

    static readonly long[,] rcStat = new long[3, 3]; static long rcPrims;
    static Call RcSetup(int kind, int mode, int ndiv)
    {
        bool quad = kind >= 2;
        int nv = quad ? 4 : 3;
        int ofx = (int)(Gte.ReadControl(24) >> 16) , ofy = (int)Gte.ReadControl(25) >> 16;
        int h = (int)(Gte.ReadControl(26) & 0xFFFF);
        if (mode == 1)
        {
            // a plausible projection setup
            uint hh = (uint)RR(150, 1000);
            ofx = RR(0, 320); ofy = RR(0, 240); h = (int)hh;
            Gte.WriteControl(26, hh); N.stgte_ctc2(26, hh);
            Gte.WriteControl(24, (uint)(ofx << 16)); N.stgte_ctc2(24, (uint)(ofx << 16));
            Gte.WriteControl(25, (uint)(ofy << 16)); N.stgte_ctc2(25, (uint)(ofy << 16));
        }
        W32(0, (uint)ndiv);
        if (mode == 1 || Rnd() % 2 == 0) { W32(4, 320); W32(8, 240); }
        else { W32(4, mode == 2 ? Edge32() : Rnd()); W32(8, mode == 2 ? Edge32() : Rnd()); }
        W32(20, P(OtOff));
        for (int i = 0; i < nv; i++) RVec(24 + 24 * i, mode, ofx, ofy, h);
        int crBase = quad ? 120 : 96, crSize = quad ? 140 : 88, pOff = quad ? 120 : 72;
        for (int i = 0; i < 5; i++)
            for (int j = 0; j < nv; j++) W32(crBase + crSize * i + pOff + 4 * j, i == 0 ? P(24 + 24 * j) : 0);
        int psize = new[] { 32, 40, 40, 52 }[kind];
        return new Call(P(PrimOff), P(0), 0, 0, () =>
        {
            long r = N.shim_rcpoly(kind, HP(0), P(0), HP(PrimOff), P(PrimOff), HP(OtOff));
            long np = r / psize, full = 1L << (2 * ndiv);
            rcStat[mode, np == 0 ? 0 : np == full ? 2 : 1]++; rcPrims += np;
            return r + (long)H + PrimOff;
        });
    }
}
