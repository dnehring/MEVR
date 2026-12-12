// SPDX-License-Identifier: GPL-3.0-only
// The skycab's leak check (research/130 5f): can a head in any seat see out of the cabin anywhere but through its glass?
//
//   mevr-skycar leak-check <stock chase .pcc> <our parts .pcc> <hide table .inc> [image folder]
//
// The cabin as the game draws it: the player's own CIN_VEH_FlyingCar_World (LOD 0) in the taxi frame (as HideList places it)
// less the table's hidden triangles, plus our MEVR_Skycab_Parts as our package holds them. From a grid of head positions in
// each of the four seats, rays in every direction (a Fibonacci sphere). A ray's first face is the one it meets that the game
// would draw facing it: UE3 culls back faces and winds front faces clockwise, so a face whose back the ray meets is skipped,
// as on screen. The glass section counts from either side. A ray that meets an opaque face is closed, one that meets the glass
// looks out of a window, and one that meets nothing is a hole: the street seen through the cabin.
//
// The same rays are cast at the game's car alone (nothing hidden, no parts of ours): the holes it has of its own are the
// game's, listed and kept apart. Exit 1 when the table and our parts open a hole the game's car does not have (a ray that
// leaks with ours and not without): the change that opened it does not ship. Each hole is listed by seat and direction; the
// image folder gets one equirectangular map per seat (local, game-derived: never committed): black closed, blue glass, red ours,
// yellow the game's own.

using System.Numerics;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Unreal.BinaryConverters;

internal static class LeakCheck
{
    private const string Stock = "biog_apl_veh_ambient01_l.AsariCinematic.CIN_VEH_FlyingCar_World";
    private static readonly Vector3 Offset = new(-6.448f, -26.049f, 62.744f);   // research/130 section 5a

    // The head in each seat, taxi frame (units): the v022 blend's `Driver seat` camera (157.8, -55.0, 190.0), and the same place
    // in the other three seats (the cutscene car's four seats are one seat moved: research/130 5d, item 1). Around each, a box
    // the head moves in while seated.
    private static readonly (string Name, Vector3 Eye)[] Seats =
    [
        ("driver", new(157.8f, -55.0f, 190.0f)),
        ("front passenger", new(157.8f, 40.5f, 190.0f)),
        ("rear left", new(46.8f, -55.0f, 190.0f)),
        ("rear right", new(46.8f, 40.5f, 190.0f)),
    ];
    private static readonly Vector3 HeadBox = new(12, 12, 12);   // +- units: forward, sideways, up and down
    private const int Steps = 3;                                 // per axis: 27 heads a seat
    private const int Directions = 8192;

    public static int Run(string stockPath, string partsPath, string tablePath, string? images)
    {
        using var stockPackage = MEPackageHandler.OpenMEPackage(stockPath, forceLoadFromDisk: true);
        var (sp, indices, glass) = LoadStock(stockPackage);

        // The table: it must be for this mesh (the index buffer's hash), then its ranges.
        var text = File.ReadAllText(tablePath);
        ulong tableHash = Convert.ToUInt64(System.Text.RegularExpressions.Regex.Match(text, @"kIndexHash = 0x([0-9A-F]+)ull").Groups[1].Value, 16);
        if (HideList.IndexHash(indices, out _) != tableHash)
            throw new InvalidDataException($"{Path.GetFileName(tablePath)} is not for this mesh (its index hash differs)");
        var hidden = new HashSet<int>();
        foreach (System.Text.RegularExpressions.Match m in System.Text.RegularExpressions.Regex.Matches(
            text[text.IndexOf("kHideRanges", StringComparison.Ordinal)..], @"\{(\d+), (\d+)\}"))
            for (int t = int.Parse(m.Groups[1].Value), n = int.Parse(m.Groups[2].Value); n > 0; --n, ++t) hidden.Add(t);

        // The console's faces in our material (research/130 5g): their table beside the hide table; the game's copies hidden and
        // ours filled from them, as in the game once the host has filled our section.
        string restyleTable = Path.Combine(Path.GetDirectoryName(Path.GetFullPath(tablePath))!, "SkycarRestyleTable.inc");
        int[]? restyled = File.Exists(restyleTable) ? Restyle.TrianglesOf(restyleTable) : null;
        if (restyled != null)
        {
            foreach (int t in restyled) hidden.Add(t);
            Console.WriteLine($"restyle: {restyled.Length} of the game's triangles drawn by our section");
        }
        int opened = Cast(sp, indices, glass, hidden, LoadParts(partsPath, sp, indices, restyled), images, print: true, out _);
        Console.WriteLine(opened == 0 ? "PASS: no hole the game's car does not have" : $"FAIL: {opened} rays see out where the game's car is closed");
        return opened == 0 ? 0 : 1;
    }

    // The player's cutscene car in the taxi frame (as HideList places it), its indices, and which triangles are its glass: the
    // section whose material is the third (MAT_3a, research/130 sections 1 and 2).
    internal static (Vector3[] Positions, uint[] Indices, bool[] Glass) LoadStock(IMEPackage stockPackage)
    {
        var mesh = ObjectBinary.From<SkeletalMesh>(stockPackage.FindExport(Stock) ?? throw new InvalidDataException(Stock));
        var lod = mesh.LODModels[0];
        var sp = lod.VertexBufferGPUSkin.VertexData.Select(v => new Vector3(-v.Position.X, -v.Position.Y, v.Position.Z) + Offset).ToArray();
        uint[] indices = lod.IndexBuffer.Select(i => Convert.ToUInt32(i)).ToArray();
        var glass = new bool[indices.Length / 3];
        foreach (var section in lod.Sections)
        {
            int material = mesh.Materials[section.MaterialIndex];
            string name = material == 0 ? "" : stockPackage.GetEntry(material).ObjectName.Instanced;
            if (name.Contains("_MAT_3", StringComparison.Ordinal))
                for (int t = 0; t < section.NumTriangles; ++t) glass[(int)section.BaseIndex / 3 + t] = true;
        }
        return (sp, indices, glass);
    }

    private static Vector3[] Corners(Vector3[] sp, uint[] indices, int t) =>
        [sp[indices[t * 3]], sp[indices[t * 3 + 1]], sp[indices[t * 3 + 2]]];

    // Whether a triangle has both points as corners (by position: the car's vertices are split at UV seams).
    private static bool Shares(Vector3[] corners, Vector3 p, Vector3 q) =>
        corners.Any(c => Vector3.DistanceSquared(c, p) < 1e-4f) && corners.Any(c => Vector3.DistanceSquared(c, q) < 1e-4f);

    // Our MEVR_Skycab_Parts' triangles as our package holds them: taxi component space, units (research/130 5b).
    // Our parts' triangles (taxi frame). The restyle section's placeholders (Restyle.cs) are filled with the listed stock
    // triangles when `restyled` is given, as the host fills them in the game, and left out otherwise.
    internal static List<(Vector3 A, Vector3 B, Vector3 C)> LoadParts(string partsPath, Vector3[]? stock = null, uint[]? indices = null,
        int[]? restyled = null)
    {
        using var parts = MEPackageHandler.OpenMEPackage(partsPath, forceLoadFromDisk: true);
        var partsExport = parts.Exports.FirstOrDefault(e => e.ClassName == "StaticMesh" && e.ObjectName.Name == "MEVR_Skycab_Parts")
            ?? throw new InvalidDataException("No MEVR_Skycab_Parts in " + partsPath);
        var plod = ObjectBinary.From<StaticMesh>(partsExport).LODModels[0];
        var v = plod.PositionVertexBuffer.VertexData;
        int placeholders = Restyle.SectionTriangles(plod);
        var list = Enumerable.Range(0, plod.IndexBuffer.Length / 3)
            .Select(t => (v[plod.IndexBuffer[t * 3]], v[plod.IndexBuffer[t * 3 + 1]], v[plod.IndexBuffer[t * 3 + 2]])).ToList();
        if (placeholders > 0 && restyled != null && restyled.Length == placeholders && stock != null && indices != null)
            Restyle.Fill(list, restyled, stock, indices);
        else if (placeholders > 0)
        {
            if (restyled != null) throw new InvalidDataException($"The parts hold {placeholders} restyle placeholders, the table lists {restyled.Length}.");
            list.RemoveRange(list.Count - placeholders, placeholders);
        }
        return list;
    }

    // Casts every seat's rays; returns how many see out where the game's car alone is closed (holes of ours), and in `through`
    // the hidden triangles those rays would have met in the game's car (hiding them is what opened the hole).
    internal static int Cast(Vector3[] sp, uint[] indices, bool[] glass, HashSet<int> hidden, List<(Vector3 A, Vector3 B, Vector3 C)> parts,
        string? images, bool print, out HashSet<int> through)
    {
        int count = indices.Length / 3;
        var game = new List<Tri>(count);
        var ours = new List<Tri>(count + parts.Count);
        for (int t = 0; t < count; ++t)
        {
            var tri = new Tri(sp[indices[t * 3]], sp[indices[t * 3 + 1]], sp[indices[t * 3 + 2]], glass[t] ? Kind.Glass : Kind.Game, t);
            game.Add(tri);
            if (!hidden.Contains(t)) ours.Add(tri);
        }
        foreach (var (a, b, c) in parts) ours.Add(new Tri(a, b, c, Kind.Ours, -1));
        if (print)
            Console.WriteLine($"cabin: the game's car {count} triangles ({glass.Count(g => g)} glass), {hidden.Count} hidden by the table; " +
                $"our parts {parts.Count}");
        var gameTree = new Bvh(game);
        var oursTree = new Bvh(ours);

        var dirs = new Vector3[Directions];
        double golden = Math.PI * (3 - Math.Sqrt(5));
        for (int i = 0; i < Directions; ++i)
        {
            float z = 1 - 2 * (i + 0.5f) / Directions, r = MathF.Sqrt(1 - z * z);
            dirs[i] = new Vector3(r * MathF.Cos((float)(golden * i)), r * MathF.Sin((float)(golden * i)), z);
        }

        int newLeaks = 0;
        through = new HashSet<int>();
        foreach (var (seat, eye) in Seats)
        {
            var heads = new List<Vector3>();
            for (int i = 0; i < Steps; ++i)
                for (int j = 0; j < Steps; ++j)
                    for (int k = 0; k < Steps; ++k)
                        heads.Add(eye + HeadBox * new Vector3(i, j, k) * (2f / (Steps - 1)) - HeadBox);
            // A head that sees out of the game's car alone in more than one ray of twenty is not in the cabin (the canopy curves
            // in over the seat's outer side): it is left out, and named.
            var outside = heads.Where(head => Enumerable.Range(0, Directions).AsParallel()
                .Count(d => gameTree.First(head, dirs[d], out bool _) == null) > Directions / 20).ToArray();
            heads = heads.Except(outside).ToList();
            // Per direction: the heads that see out with ours, and the heads that see out of the game's car alone.
            var oursOut = new int[Directions];
            var gameOut = new int[Directions];
            var oursWindow = new int[Directions];
            int rays = 0, closed = 0, window = 0, own = 0, opened = 0, hitOurs = 0, backOurs = 0;
            var holes = new List<(Vector3 Head, int Dir)>();
            foreach (var head in heads)
                Parallel.For(0, Directions, () => (0, 0, 0, 0, 0, 0, new List<(Vector3, int)>()), (d, state, acc) =>
                {
                    var o = oursTree.First(head, dirs[d], out bool backOfOurs);
                    var g = gameTree.First(head, dirs[d], out bool _);
                    var (c, w, ow, op, ho, bo, list) = acc;
                    if (backOfOurs) bo++;
                    if (o == Kind.Ours) ho++;
                    if (o == null)
                    {
                        Interlocked.Increment(ref oursOut[d]);
                        if (g == null) { ow++; Interlocked.Increment(ref gameOut[d]); }
                        else { op++; list.Add((head, d)); }
                    }
                    else if (o == Kind.Glass) { w++; Interlocked.Increment(ref oursWindow[d]); }
                    else c++;
                    if (o != null && g == null) Interlocked.Increment(ref gameOut[d]);
                    return (c, w, ow, op, ho, bo, list);
                }, acc =>
                {
                    lock (holes)
                    {
                        closed += acc.Item1; window += acc.Item2; own += acc.Item3; opened += acc.Item4; hitOurs += acc.Item5;
                        backOurs += acc.Item6; holes.AddRange(acc.Item7);
                    }
                });
            rays = heads.Count * Directions;
            newLeaks += opened;
            foreach (var (head, d) in holes)
                if (gameTree.Number(head, dirs[d]) is int n && hidden.Contains(n)) through.Add(n);
            if (!print) continue;
            Console.WriteLine($"{seat}: {heads.Count} heads x {Directions} rays: {closed} closed, {window} through glass, " +
                $"{opened} holes ours, {own} holes the game's own; {hitOurs} first met our parts ({backOurs} passed the back of one first)");
            Report("  ours", holes.Select(h => h.Dir), dirs);
            // Where each hole leads in the game's car: the triangle the same ray meets there, and whether the table hides it.
            foreach (var group in holes.GroupBy(h => gameTree.Number(h.Head, dirs[h.Dir])).OrderByDescending(g => g.Count()).Take(12))
            {
                var (head, d) = group.First();
                gameTree.First(head, dirs[d], out _, out int number, out float distance);
                var at = head + dirs[d] * distance;
                oursTree.First(head, dirs[d], out bool viaBack, out _, out _, out float back);
                var behind = head + dirs[d] * back;
                Console.WriteLine($"    {group.Count()} rays meet the game's triangle {number} ({(hidden.Contains(number) ? "hidden by the table" : "kept")}) " +
                    $"at ({at.X:F0}, {at.Y:F0}, {at.Z:F0})" +
                    (viaBack ? $"; with ours they pass the back of one of our faces at ({behind.X:F0}, {behind.Y:F0}, {behind.Z:F0})" : "") +
                    $"; e.g. from ({head.X:F1}, {head.Y:F1}, {head.Z:F1}) along ({dirs[d].X:F4}, {dirs[d].Y:F4}, {dirs[d].Z:F4})");
                if (number < 0 || !hidden.Contains(number)) continue;
                // The hidden triangle's edges and what the game's car joins to each across it (kept or hidden): an edge with a
                // kept neighbour is where our parts must reach.
                var corners = Corners(sp, indices, number);
                for (int e = 0; e < 3; ++e)
                {
                    var (p, q) = (corners[e], corners[(e + 1) % 3]);
                    var across = Enumerable.Range(0, count).Where(t => t != number && Shares(Corners(sp, indices, t), p, q))
                        .Select(t => $"{t} {(hidden.Contains(t) ? "hidden" : "kept")}");
                    Console.WriteLine($"      edge ({p.X:F1}, {p.Y:F1}, {p.Z:F1})-({q.X:F1}, {q.Y:F1}, {q.Z:F1}): " +
                        (across.Any() ? string.Join(", ", across) : "open"));
                }
            }
            if (outside.Length > 0)
                Console.WriteLine("  left out, outside the cabin (units from the seat's eye): " +
                    string.Join(", ", outside.Select(h => $"({h.X - eye.X:F0}, {h.Y - eye.Y:F0}, {h.Z - eye.Z:F0})")));
            var gameOnly = Enumerable.Range(0, Directions).Where(d => gameOut[d] > 0 && oursOut[d] > 0);
            Report("  the game's own", gameOnly.SelectMany(d => Enumerable.Repeat(d, oursOut[d])), dirs);
            if (images != null)
                WriteMap(Path.Combine(images, $"leak-{seat.Replace(' ', '-')}.png"), dirs, heads.Count, oursOut, gameOut, oursWindow);
        }
        return newLeaks;
    }

    // Holes grouped by direction: yaw (0 ahead, + to the right: the taxi frame's +y) and pitch, in 10-degree cells.
    private static void Report(string label, IEnumerable<int> dirsHit, Vector3[] dirs)
    {
        var cells = dirsHit.GroupBy(d =>
        {
            var v = dirs[d];
            int yaw = (int)MathF.Round(MathF.Atan2(v.Y, v.X) * 180 / MathF.PI / 10) * 10;
            int pitch = (int)MathF.Round(MathF.Asin(v.Z) * 180 / MathF.PI / 10) * 10;
            return (yaw, pitch);
        }).OrderByDescending(g => g.Count()).ToArray();
        if (cells.Length == 0) return;
        Console.WriteLine($"{label}: {cells.Sum(c => c.Count())} rays in {cells.Length} directions: " +
            string.Join(", ", cells.Take(12).Select(c => $"yaw {c.Key.yaw} pitch {c.Key.pitch} ({c.Count()})")));
    }

    private static void WriteMap(string path, Vector3[] dirs, int heads, int[] oursOut, int[] gameOut, int[] window)
    {
        const int W = 720, H = 360;
        using var bmp = new System.Drawing.Bitmap(W, H);
        for (int d = 0; d < dirs.Length; ++d)
        {
            var v = dirs[d];
            int x = (int)((MathF.Atan2(v.Y, v.X) / MathF.PI + 1) / 2 * (W - 1));
            int y = (int)((0.5f - MathF.Asin(v.Z) / MathF.PI) * (H - 1));
            var colour = oursOut[d] > gameOut[d] ? System.Drawing.Color.Red
                : oursOut[d] > 0 ? System.Drawing.Color.Yellow
                : window[d] > 0 ? System.Drawing.Color.FromArgb(40, 80, 200) : System.Drawing.Color.FromArgb(30, 30, 30);
            for (int dx = -3; dx <= 3; ++dx)
                for (int dy = -3; dy <= 3; ++dy)
                    if (x + dx >= 0 && x + dx < W && y + dy >= 0 && y + dy < H) bmp.SetPixel(x + dx, y + dy, colour);
        }
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        bmp.Save(path, System.Drawing.Imaging.ImageFormat.Png);
        Console.WriteLine($"  wrote {path} (local: game-derived)");
    }

    private enum Kind { Game, Glass, Ours }

    private readonly record struct Tri(Vector3 A, Vector3 B, Vector3 C, Kind Kind, int Number)
    {
        // UE3 winds front faces clockwise: in the taxi frame's numbers the front's normal is (C - A) x (B - A) (research/130 5c,
        // the Blender check that found the floor's opening only with the faces reversed).
        public Vector3 Front => Vector3.Cross(C - A, B - A);
        public Vector3 Min => Vector3.Min(A, Vector3.Min(B, C));
        public Vector3 Max => Vector3.Max(A, Vector3.Max(B, C));
    }

    // A bounding volume hierarchy for the first face a ray meets that the game would draw.
    private sealed class Bvh
    {
        private readonly Tri[] tris;
        private readonly List<(Vector3 Min, Vector3 Max, int Left, int Right, int First, int Count)> nodes = new();

        public Bvh(List<Tri> list)
        {
            tris = list.ToArray();
            Build(0, tris.Length);
        }

        private int Build(int first, int count)
        {
            var min = new Vector3(float.MaxValue); var max = new Vector3(float.MinValue);
            for (int i = first; i < first + count; ++i) { min = Vector3.Min(min, tris[i].Min); max = Vector3.Max(max, tris[i].Max); }
            int at = nodes.Count;
            nodes.Add((min, max, -1, -1, first, count));
            if (count <= 4) return at;
            var size = max - min;
            int axis = size.X >= size.Y && size.X >= size.Z ? 0 : size.Y >= size.Z ? 1 : 2;
            static float Centre(Tri t, int axis) { var c = t.A + t.B + t.C; return axis == 0 ? c.X : axis == 1 ? c.Y : c.Z; }
            Array.Sort(tris, first, count, Comparer<Tri>.Create((a, b) => Centre(a, axis).CompareTo(Centre(b, axis))));
            int half = count / 2;
            int left = Build(first, half);
            int right = Build(first + half, count - half);
            nodes[at] = (min, max, left, right, first, 0);
            return at;
        }

        // The kind of the nearest face the ray meets from its front (the glass from either side), or null when it meets none.
        // backOfOurs: the ray met the back of one of our parts before that.
        public Kind? First(Vector3 origin, Vector3 dir, out bool backOfOurs) => First(origin, dir, out backOfOurs, out _, out _, out _);

        public Kind? First(Vector3 origin, Vector3 dir, out bool backOfOurs, out int number, out float distance) =>
            First(origin, dir, out backOfOurs, out number, out distance, out _);

        // backDistance: how far along the ray the nearest back of one of our parts is, before the first face drawn.
        public Kind? First(Vector3 origin, Vector3 dir, out bool backOfOurs, out int number, out float distance, out float backDistance)
        {
            number = -1;
            float best = float.MaxValue, bestBackOurs = float.MaxValue;
            Kind? kind = null;
            var inv = new Vector3(1 / dir.X, 1 / dir.Y, 1 / dir.Z);
            Span<int> stack = stackalloc int[64];
            int top = 0;
            stack[top++] = 0;
            while (top > 0)
            {
                var n = nodes[stack[--top]];
                if (!HitsBox(origin, inv, n.Min, n.Max, best)) continue;
                if (n.Count == 0) { stack[top++] = n.Left; stack[top++] = n.Right; continue; }
                for (int i = n.First; i < n.First + n.Count; ++i)
                {
                    ref readonly var t = ref tris[i];
                    if (!Intersect(origin, dir, t, out float d) || d >= best) continue;
                    bool front = Vector3.Dot(dir, t.Front) < 0;
                    if (front || t.Kind == Kind.Glass) { best = d; kind = t.Kind; number = t.Number; }
                    else if (t.Kind == Kind.Ours) bestBackOurs = Math.Min(bestBackOurs, d);
                }
            }
            backOfOurs = bestBackOurs < best;
            backDistance = bestBackOurs;
            distance = best;
            return kind;
        }

        public int Number(Vector3 origin, Vector3 dir) { First(origin, dir, out _, out int n, out _); return n; }

        private static bool HitsBox(Vector3 o, Vector3 inv, Vector3 min, Vector3 max, float limit)
        {
            var t0 = (min - o) * inv; var t1 = (max - o) * inv;
            var lo = Vector3.Min(t0, t1); var hi = Vector3.Max(t0, t1);
            float enter = MathF.Max(MathF.Max(lo.X, lo.Y), MathF.Max(lo.Z, 0));
            float exit = MathF.Min(MathF.Min(hi.X, hi.Y), MathF.Min(hi.Z, limit));
            return enter <= exit;
        }

        // Moller-Trumbore, both sides.
        private static bool Intersect(Vector3 o, Vector3 dir, in Tri t, out float dist)
        {
            dist = 0;
            var e1 = t.B - t.A; var e2 = t.C - t.A;
            var p = Vector3.Cross(dir, e2);
            float det = Vector3.Dot(e1, p);
            if (MathF.Abs(det) < 1e-9f) return false;
            float invDet = 1 / det;
            var s = o - t.A;
            float u = Vector3.Dot(s, p) * invDet;
            if (u < 0 || u > 1) return false;
            var q = Vector3.Cross(s, e1);
            float v = Vector3.Dot(dir, q) * invDet;
            if (v < 0 || u + v > 1) return false;
            dist = Vector3.Dot(e2, q) * invDet;
            return dist > 1e-3f;
        }
    }
}
