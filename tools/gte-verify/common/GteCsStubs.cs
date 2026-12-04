// Empty stand-ins for the RecompOne runtime types verditeST's Gte.cs calls (depth/PGXP hooks), so
// Gte.cs compiles on its own, with every hook off. Written for this harness (verditeST 1d2185c).
namespace RecompOne.Runtime
{
    static class GteDepth
    {
        public static bool Active => false;
        public static bool SurfacesWanted => false;
        public static bool PositionFallback => false;
        public static void NoteDepthCue(int a, int b) { }
        public static void NoteProjected(float fx, float fy, bool c, bool v) { }
        public static void NoteProjection(int h, float x, float y) { }
        public static void Record(int nx, int ny, int sz, float x, float y, bool c) { }
    }
    static class GteVertexMap
    {
        public static bool Active => false;
        public static void Publish(uint v, float z, float fx, float fy, bool c) { }
    }
}
namespace RecompOne.Runtime.Pgxp
{
    static class Pgxp
    {
        public static bool Enabled => false;
        public static bool CullingCorrection => false;
    }
    static class PgxpGte
    {
        public static uint PackXy(int x, int y) => 0;
        public static void PushVertex(float x, float y, float w, uint xy, int serial) { }
        public static bool TryNclip(int a, int b, int c, int d, int e, int f, out long p) { p = 0; return false; }
    }
}
