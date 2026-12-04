// Differential harness: the C GTE (port/gte/gte.c, built as the stgte_ref library) vs verditeST's
// Gte.cs, command by command from random register states. See ../README.md; run it through ../run.sh.
//
// usage: GteVsGteCs [vectors per command and distribution = 100000] [compat]
//   compat: the library was built with -DSTGTE_COMPAT_FINAL_SUM (Gte.cs's MAC overflow model), so
//           every vector but MVMVA mx=3's must agree. Without it only the game-like ones must.
using System.Runtime.InteropServices;
using RecompOne.Runtime;

static unsafe class Native
{
    const string Dll = "stgte_ref"; // stgte_ref.dll / libstgte_ref.so
    [DllImport(Dll)] public static extern void stgte_reset();
    [DllImport(Dll)] public static extern uint stgte_mfc2(uint r);
    [DllImport(Dll)] public static extern void stgte_mtc2(uint r, uint v);
    [DllImport(Dll)] public static extern uint stgte_cfc2(uint r);
    [DllImport(Dll)] public static extern void stgte_ctc2(uint r, uint v);
    [DllImport(Dll)] public static extern void stgte_command(uint c);
}

static class Program
{
    static ulong _s = 0x9E3779B97F4A7C15UL;
    static uint Rnd()
    {
        _s ^= _s << 13; _s ^= _s >> 7; _s ^= _s << 17;
        return (uint)(_s >> 16);
    }
    static int RndRange(int lo, int hi) => lo + (int)(Rnd() % (uint)(hi - lo + 1));
    static uint S16(int v) => (uint)(ushort)(short)v;
    static uint Pack(int lo, int hi) => S16(lo) | (S16(hi) << 16);

    // Three distributions: fully random words, "game-like" values, and
    // edge-heavy values (min/max/zero mixes) to drive saturation.
    static uint Edge16()
    {
        switch (Rnd() % 8)
        {
            case 0: return 0x7FFF;
            case 1: return 0x8000;
            case 2: return 0;
            case 3: return 0xFFFF;
            case 4: return 1;
            default: return Rnd() & 0xFFFF;
        }
    }
    static uint Edge32()
    {
        switch (Rnd() % 8)
        {
            case 0: return 0x7FFFFFFF;
            case 1: return 0x80000000;
            case 2: return 0;
            case 3: return 0xFFFFFFFF;
            case 4: return Rnd() & 0xFFFF;
            case 5: return (uint)(int)(short)Rnd();
            default: return Rnd();
        }
    }

    static void RandomState(uint[] data, uint[] ctrl, int mode)
    {
        for (int i = 0; i < 32; i++) { data[i] = Rnd(); ctrl[i] = Rnd(); }
        if (mode == 0) return;
        if (mode == 2)
        {
            for (int i = 0; i < 32; i++) { data[i] = Edge16() | (Edge16() << 16); ctrl[i] = Edge32(); }
            for (int i = 0; i < 5; i++) ctrl[i] = Edge16() | (Edge16() << 16);
            for (int i = 8; i < 13; i++) ctrl[i] = Edge16() | (Edge16() << 16);
            for (int i = 16; i < 21; i++) ctrl[i] = Edge16() | (Edge16() << 16);
            return;
        }
        // game-like
        for (int k = 0; k < 3; k++)
        {
            data[k * 2] = Pack(RndRange(-4096, 4096), RndRange(-4096, 4096));
            data[k * 2 + 1] = S16(RndRange(-4096, 4096));
        }
        data[6] = Rnd();
        data[8] = S16(RndRange(0, 4096));
        for (int i = 9; i < 12; i++) data[i] = S16(RndRange(-8192, 8192));
        for (int i = 12; i < 15; i++) data[i] = Pack(RndRange(-500, 500), RndRange(-500, 500));
        for (int i = 16; i < 20; i++) data[i] = (uint)RndRange(0, 0x8000);
        for (int i = 0; i < 5; i++) ctrl[i] = Pack(RndRange(-4096, 4096), RndRange(-4096, 4096));
        for (int i = 5; i < 8; i++) ctrl[i] = (uint)RndRange(-20000, 20000);
        ctrl[7] = (uint)RndRange(-500, 30000);
        for (int i = 8; i < 13; i++) ctrl[i] = Pack(RndRange(-4096, 4096), RndRange(-4096, 4096));
        for (int i = 13; i < 16; i++) ctrl[i] = (uint)RndRange(0, 0xFFF);
        for (int i = 16; i < 21; i++) ctrl[i] = Pack(RndRange(0, 4096), RndRange(0, 4096));
        for (int i = 21; i < 24; i++) ctrl[i] = (uint)RndRange(0, 0xFFF);
        ctrl[24] = (uint)(RndRange(0, 320) << 16);
        ctrl[25] = (uint)(RndRange(0, 240) << 16);
        ctrl[26] = (uint)RndRange(0, 1024);
        ctrl[27] = S16(RndRange(-500, 0));
        ctrl[28] = (uint)RndRange(0, 0x1800000);
        ctrl[29] = (uint)RndRange(0, 0x200);
        ctrl[30] = (uint)RndRange(0, 0x200);
    }

    static readonly int[] DataWritable = Enumerable.Range(0, 32).Where(r => r != 15 && r != 28 && r != 29 && r != 31).ToArray();

    static void Load(uint[] data, uint[] ctrl)
    {
        Native.stgte_reset();
        foreach (var r in DataWritable) { Gte.Write(r, data[r]); Native.stgte_mtc2((uint)r, data[r]); }
        for (int r = 0; r < 32; r++) { Gte.WriteControl(r, ctrl[r]); Native.stgte_ctc2((uint)r, ctrl[r]); }
    }

    static string? Compare()
    {
        for (int r = 0; r < 32; r++)
        {
            uint a = Gte.Read(r), b = Native.stgte_mfc2((uint)r);
            if (a != b) return $"data r{r}: ref={a:X8} c={b:X8}";
        }
        for (int r = 0; r < 32; r++)
        {
            uint a = Gte.ReadControl(r), b = Native.stgte_cfc2((uint)r);
            if (a != b) return $"ctrl c{r}: ref={a:X8} c={b:X8}";
        }
        return null;
    }

    static readonly (string name, uint cmd)[] Commands = BuildCommands();

    static (string, uint)[] BuildCommands()
    {
        var l = new List<(string, uint)>();
        void Add(string n, uint baseCmd, bool sfvar = true, bool lmvar = true)
        {
            for (int sf = 0; sf < 2; sf++)
                for (int lm = 0; lm < 2; lm++)
                {
                    if (!sfvar && sf == 0) continue;
                    if (!lmvar && lm == 1) continue;
                    l.Add(($"{n} sf={sf} lm={lm}", (baseCmd & ~((1u << 19) | (1u << 10))) | ((uint)sf << 19) | ((uint)lm << 10)));
                }
        }
        Add("RTPS", 0x4a180001); Add("RTPT", 0x4a280030);
        Add("NCLIP", 0x4b400006, false, false);
        Add("OP", 0x4b70000c); Add("DPCS", 0x4a780010); Add("INTPL", 0x4a980011);
        Add("NCDS", 0x4ae80413); Add("CDP", 0x4b280414); Add("NCDT", 0x4af80416);
        Add("NCCS", 0x4b08041b); Add("CC", 0x4b38041c); Add("NCS", 0x4ac8041e); Add("NCT", 0x4ad80420);
        Add("SQR", 0x4aa00428); Add("DCPL", 0x4a680029); Add("DPCT", 0x4af8002a);
        Add("AVSZ3", 0x4b58002d, false, false); Add("AVSZ4", 0x4b68002e, false, false);
        Add("GPF", 0x4b90003d); Add("GPL", 0x4ba0003e); Add("NCCT", 0x4b18043f);
        for (int mx = 0; mx < 4; mx++)
            for (int v = 0; v < 4; v++)
                for (int cv = 0; cv < 4; cv++)
                    Add($"MVMVA mx={mx} v={v} cv={cv}", 0x4a400012u | ((uint)mx << 17) | ((uint)v << 15) | ((uint)cv << 13));
        return l.ToArray();
    }

    // Register-move semantics: write one register with random data, then read everything back.
    static int RegisterMoves(int n)
    {
        int bad = 0;
        var data = new uint[32]; var ctrl = new uint[32];
        for (int t = 0; t < n; t++)
        {
            RandomState(data, ctrl, t % 3);
            Load(data, ctrl);
            uint v = Rnd();
            int r = (int)(Rnd() % 64);
            if (r < 32) { Gte.Write(r, v); Native.stgte_mtc2((uint)r, v); }
            else { Gte.WriteControl(r - 32, v); Native.stgte_ctc2((uint)(r - 32), v); }
            var d = Compare();
            if (d != null) { if (bad++ < 5) Console.WriteLine($"  regmove {(r < 32 ? "mtc2" : "ctc2")} {r & 31} <- {v:X8}: {d}"); }
        }
        return bad;
    }

    static int Main(string[] args)
    {
        int n = args.Length > 0 ? int.Parse(args[0]) : 100000;
        bool compat = args.Contains("compat");
        Gte.FastLighting = args.Contains("fast");
        Gte.LightCache = false;
        Console.WriteLine($"GTE differential: C (stgte) vs verditeST Gte.cs, {n} vectors per command x 3 distributions, fast={Gte.FastLighting}, compat={compat}");
        var data = new uint[32]; var ctrl = new uint[32];
        int total = 0, totalBad = 0;
        // per distribution (random, game-like, edge): agreeing vectors, all vectors; MVMVA mx=3 apart
        var agree = new long[3]; var count = new long[3]; var agreeMx3 = new long[3]; var countMx3 = new long[3];
        int variants = 0, variantsMx3 = 0;
        int rm = RegisterMoves(n);
        Console.WriteLine($"register moves: {n - rm}/{n} agree");
        total += n; totalBad += rm;
        foreach (var (name, cmd) in Commands)
        {
            var badByMode = new int[3];
            string? first = null;
            for (int mode = 0; mode < 3; mode++)
            {
                for (int t = 0; t < n; t++)
                {
                    RandomState(data, ctrl, mode);
                    Load(data, ctrl);
                    Gte.Execute(cmd);
                    Native.stgte_command(cmd);
                    var d = Compare();
                    if (d != null)
                    {
                        badByMode[mode]++;
                        if (first == null)
                        {
                            first = $"mode {mode}: {d}\n      data=[{string.Join(",", data.Select(x => x.ToString("X8")))}]\n      ctrl=[{string.Join(",", ctrl.Select(x => x.ToString("X8")))}]";
                        }
                    }
                }
            }
            int bad = badByMode.Sum();
            total += 3 * n; totalBad += bad;
            bool mx3 = name.Contains("mx=3");
            if (mx3) variantsMx3++; else variants++;
            for (int mode = 0; mode < 3; mode++)
            {
                (mx3 ? agreeMx3 : agree)[mode] += n - badByMode[mode];
                (mx3 ? countMx3 : count)[mode] += n;
            }
            Console.WriteLine($"{name,-24} {cmd:X8}  agree {3 * n - bad}/{3 * n}  (random {n - badByMode[0]}, game-like {n - badByMode[1]}, edge {n - badByMode[2]})");
            if (first != null) Console.WriteLine("    first: " + first);
        }
        Console.WriteLine($"TOTAL agree {total - totalBad}/{total}");
        Console.WriteLine($"SUMMARY {variants} command variants (all but MVMVA mx=3): random {agree[0]}/{count[0]}, game-like {agree[1]}/{count[1]}, edge {agree[2]}/{count[2]}");
        Console.WriteLine($"SUMMARY MVMVA mx=3 ({variantsMx3} variants; Gte.cs uses RT there, port/gte the hardware's garbage matrix): random {agreeMx3[0]}/{countMx3[0]}, game-like {agreeMx3[1]}/{countMx3[1]}, edge {agreeMx3[2]}/{countMx3[2]}");
        Console.WriteLine($"SUMMARY register moves {n - rm}/{n}");
        bool ok = rm == 0 && agree[1] == count[1] && (!compat || (agree[0] == count[0] && agree[2] == count[2]));
        Console.WriteLine(ok ? "RESULT pass" : "RESULT FAIL");
        return ok ? 0 : 1;
    }
}
