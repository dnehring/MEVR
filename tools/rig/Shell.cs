// SPDX-License-Identifier: GPL-3.0-only
// mevr-rig shell: the left arm (shoulder to fingertips) of a character's mesh, from the player's own game files (research/106 sections 9 and
// 10): the surface the biotic arm is drawn on, so it sits on that armour's own plates, and the armour's own plate lines (its
// seams), which the energy runs along. One file per mesh, read by the mod's core/vr/ArmShell. The files are the player's game
// data: local, never committed or shipped. Uses Legendary Explorer's library (GPL-3.0).
//
// The file (little endian; core/vr/ArmShell.hpp has the reader): "MEVRSH01", u32 version 3, u32 the mesh's LOD 0 vertices,
// u16 its skeleton's bone count (both: the check that a live mesh is this one), u16 carrierCount + each carrier's bone name
// (u16 len + bytes), u32 pointCount, per point u8 influenceCount (1..4) then per influence u16 carrier, f32 weight, f32 p[3],
// f32 n[3] (the point and its outward normal in that bone's bind frame, game units; the weights sum to 1), then (version 2)
// f32 along (-1 at the shoulder, 0 at the elbow, 1 at the wrist, past 1 on the hand; each bone's part along its own line), f32 seam
// (0..1: how much the point lies on a plate line),
// (version 3) f32 lineDist (game units to the nearest plate line); u32 triangleCount, per triangle u32 x3 (indices into the
// points); (version 2) u32 chainCount, per chain u16 length then u32 point indices (a plate line in the mesh, from the elbow's end
// toward the hand); (version 3) u32 lineCount, per line u16 length then per sample u32 triangle, f32 b0, f32 b1 (a plate line in
// the normal map, each sample in a triangle: b0 for its first corner, b1 the second, the rest the third; TextureLines.cs);
// (version 4) u32 streamCount, per stream the same as a line (the channels: Streams.cs, from the shell's shoulder end toward the
// hand).
//
// A point is one place on the surface: the GPU's vertices that share a position (split for their UVs or their normals) are one
// point. A plate line is where the artist split the normals (a hard edge between two faces: a plate's edge, a groove) or where a
// separately modelled plate ends (an open border), on the forearm and the hand.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Numerics;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Unreal.BinaryConverters;

namespace Mevr.Rig;

internal static class Shell
{
    // The bones the shell is cut from: the upper arm (LeftShoulder and its twists; not LeftCollar, the collarbone's), the forearm
    // (LeftElbow and its twists), the hand (LeftWrist) and its fingers. The upper arm since 2026-12-01 (the owner: "this needs to go up
    // the arm to the shoulder ... the end at the elbow it's too stark").
    // `--side right` (2026-12-03): the right arm's instead, for the squad wheel's omni-tool watch on the right wrist; its files are
    // `<mesh>.right.shell.bin` beside the left's.
    // Per thread: shell-all builds packages on several threads, each for one arm at a time (`--side both`).
    [ThreadStatic] static string side;
    public static string Side { get => side ?? "Left"; set => side = value; }
    static string FileEnd => Side == "Left" ? ".shell.bin" : ".right.shell.bin";
    static void ReadSide(string[] args)
    {
        string side = Program.Arg(args, "--side") ?? "left";
        Side = side.Equals("right", StringComparison.OrdinalIgnoreCase) ? "Right" : "Left";
    }
    public static bool ArmBone(string name) =>
        name.Equals(Side + "Shoulder", StringComparison.OrdinalIgnoreCase) ||
        name.StartsWith(Side + "ShoulderTwist", StringComparison.OrdinalIgnoreCase) ||
        name.Equals(Side + "Elbow", StringComparison.OrdinalIgnoreCase) ||
        name.StartsWith(Side + "ElbowTwist", StringComparison.OrdinalIgnoreCase) ||
        name.Equals(Side + "Wrist", StringComparison.OrdinalIgnoreCase) ||
        (name.StartsWith(Side, StringComparison.OrdinalIgnoreCase) && name.Contains("Finger", StringComparison.OrdinalIgnoreCase));

    const float kRegionWeight = 0.5f;   // a vertex is the arm's when at least this share of it rides on the arm's bones
    const int kMinPoints = 30;          // fewer: the mesh has no arm (a head, a torso piece)
    const float kSamePosition = 0.01f;  // game units (0.1 mm): vertices this close are one point
    const float kHardDeg = 25f;         // two faces' normals at a shared vertex further apart than this: the artist's hard edge
    const float kMinChain = 2.0f;       // game units (2 cm): a plate line shorter than this is a bevel's facet, not a line

    public static int Run(string[] args)
    {
        if (args.Length < 3)
        {
            Console.Error.WriteLine("mevr-rig shell <package> <mesh path, or its end> --out <folder>\n" +
                                    "mevr-rig shell-all <CookedPCConsole folder> --out <folder> [--packages <regex>] [--name <regex>]");
            return 2;
        }
        ReadSide(args);
        string outDir = Program.Arg(args, "--out") ?? ".";
        using var package = MEPackageHandler.OpenMEPackage(args[1], forceLoadFromDisk: true);
        var export = Lex.FindMesh(package, args[2]);
        var mesh = ObjectBinary.From<SkeletalMesh>(export);
        var built = Build(mesh, export, new PackageCache());
        if (built == null)
        {
            Console.WriteLine($"{export.ObjectName.Instanced}: no {Side.ToLowerInvariant()} forearm or hand on this mesh");
            return 3;
        }
        Directory.CreateDirectory(outDir);
        string file = Path.Combine(outDir, export.ObjectName.Instanced + FileEnd);
        File.WriteAllBytes(file, built.Value.bytes);
        Console.WriteLine($"{export.ObjectName.Instanced}: {built.Value.summary} -> {file}");
        return 0;
    }

    // Every skeletal mesh of the matching packages (a mesh cooked into several packages is built once, by its name and vertices).
    // `--side left|right|both` (both: one run cuts both arms, MEVR Setup's), `--threads N` (default 1): the meshes are built on N
    // threads, each keeping the packages it opened; the files are written after, in the packages' and meshes' order, so a later mesh
    // of the same name wins as it always did and the output is the same for any N (2026-12-03, MEVR Setup on slower PCs).
    public static int RunAll(string[] args)
    {
        if (args.Length < 2)
        {
            return Run(Array.Empty<string>());
        }
        string sideArg = Program.Arg(args, "--side") ?? "left";
        var sides = sideArg.Equals("both", StringComparison.OrdinalIgnoreCase) ? new[] { "Left", "Right" }
            : new[] { sideArg.Equals("right", StringComparison.OrdinalIgnoreCase) ? "Right" : "Left" };
        int threads = Math.Clamp(int.TryParse(Program.Arg(args, "--threads"), out int t) ? t : 1, 1, 64);
        string root = args[1];
        string outDir = Program.Arg(args, "--out") ?? ".";
        var packages = new Regex(Program.Arg(args, "--packages") ?? "^BIOG_HM[MF]_ARM_.*_R\\.pcc$", RegexOptions.IgnoreCase);
        var names = new Regex(Program.Arg(args, "--name") ?? ".", RegexOptions.IgnoreCase);
        Directory.CreateDirectory(outDir);
        var files = Directory.EnumerateFiles(root, "*.pcc", SearchOption.AllDirectories)
            .Where(f => packages.IsMatch(Path.GetFileName(f))).OrderBy(f => f, StringComparer.OrdinalIgnoreCase).ToList();
        // Which meshes: the first of each name and vertex count, in the packages' order (reading a mesh is quick: one thread).
        var done = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var chosen = new List<(string file, int uIndex, string name, string path)>();
        int failed = 0;
        foreach (string file in files)
        {
            var openScope = Profile.Stage("open package");
            using var package = MEPackageHandler.OpenMEPackage(file, forceLoadFromDisk: true);
            openScope.Dispose();
            foreach (var e in package.Exports.Where(e => e.ClassName == "SkeletalMesh" && names.IsMatch(e.ObjectName.Instanced)))
            {
                try
                {
                    SkeletalMesh mesh;
                    using (Profile.Stage("read mesh")) mesh = ObjectBinary.From<SkeletalMesh>(e);
                    if (mesh.RefSkeleton.Length >= 20 && done.Add(e.ObjectName.Instanced + "/" + mesh.LODModels[0].NumVertices))
                    {
                        chosen.Add((file, e.UIndex, e.ObjectName.Instanced, e.InstancedFullPath));
                    }
                }
                catch (Exception ex)
                {
                    Console.Error.WriteLine($"{Path.GetFileName(file)} {e.InstancedFullPath}: {ex.GetType().Name}: {ex.Message}");
                    failed += sides.Length;
                }
            }
        }
        // Built: each mesh for each arm, on `threads` threads; each thread opens a package once.
        var results = new (byte[] bytes, string summary)?[chosen.Count, sides.Length];
        var errors = new string[chosen.Count, sides.Length];
        var opened = new ThreadLocal<Dictionary<string, (IMEPackage package, PackageCache cache)>>(() => new(), trackAllValues: true);
        int finished = 0;
        Parallel.For(0, chosen.Count, new ParallelOptions { MaxDegreeOfParallelism = threads }, k =>
        {
            var (file, uIndex, _, path) = chosen[k];
            var mine = opened.Value;
            if (!mine.TryGetValue(file, out var p))
            {
                using (Profile.Stage("open package")) p = (MEPackageHandler.OpenMEPackage(file, forceLoadFromDisk: true), new PackageCache());
                mine[file] = p;
            }
            var e = p.package.GetUExport(uIndex);
            for (int s = 0; s < sides.Length; ++s)
            {
                Side = sides[s];
                try
                {
                    SkeletalMesh mesh = ObjectBinary.From<SkeletalMesh>(e);
                    using (Profile.Stage("build shell")) results[k, s] = Build(mesh, e, p.cache);
                }
                catch (Exception ex)
                {
                    errors[k, s] = $"{Path.GetFileName(file)} {path}: {ex.GetType().Name}: {ex.Message}";
                }
            }
            // MEVR Setup's bar (src/install/Bodies.cpp BuildShells reads `progress <percent> <text>` as the bodies' build does).
            int n = Interlocked.Increment(ref finished);
            Console.WriteLine($"progress {n * 100 / Math.Max(1, chosen.Count)} {Path.GetFileNameWithoutExtension(file)}");
        });
        foreach (var mine in opened.Values)
        {
            foreach (var (package, _) in mine.Values) package.Dispose();
        }
        opened.Dispose();
        int built = 0, skipped = 0;
        for (int s = 0; s < sides.Length; ++s)
        {
            Side = sides[s];
            for (int k = 0; k < chosen.Count; ++k)
            {
                if (errors[k, s] != null)
                {
                    Console.Error.WriteLine(errors[k, s]);
                    ++failed;
                }
                else if (results[k, s] is { } shell)
                {
                    File.WriteAllBytes(Path.Combine(outDir, chosen[k].name + FileEnd), shell.bytes);
                    Console.WriteLine($"{Path.GetFileName(chosen[k].file)} {chosen[k].path} ({Side.ToLowerInvariant()}): {shell.summary}");
                    ++built;
                }
                else
                {
                    ++skipped;
                }
            }
        }
        Console.WriteLine($"{built} shells, {skipped} meshes without an arm, {failed} failed -> {outDir}");
        Profile.Print();
        return failed > 0 && built == 0 ? 1 : 0;
    }

    static Vector3 Unpack(PackedNormal n) => new((n.X - 127.5f) / 127.5f, (n.Y - 127.5f) / 127.5f, (n.Z - 127.5f) / 127.5f);

    static (long, long, long) Key(Vector3 p) =>
        ((long)MathF.Round(p.X / kSamePosition), (long)MathF.Round(p.Y / kSamePosition), (long)MathF.Round(p.Z / kSamePosition));

    public static (byte[] bytes, string summary)? Build(SkeletalMesh mesh, ExportEntry export, PackageCache cache)
    {
        var lod = mesh.LODModels[0];
        var data = lod.VertexBufferGPUSkin.VertexData;
        int count = data.Length;
        var bones = new int[count * 4];
        var weights = new float[count * 4];
        foreach (var chunk in lod.Chunks)
        {
            for (int i = 0; i < chunk.NumRigidVertices + chunk.NumSoftVertices; ++i)
            {
                int v = (int)chunk.BaseVertexIndex + i;
                if (v >= count) continue;
                for (int k = 0; k < 4; ++k)
                {
                    int local = data[v].InfluenceBones[k];
                    weights[v * 4 + k] = data[v].InfluenceWeights[k] / 255f;
                    bones[v * 4 + k] = local < chunk.BoneMap.Length ? chunk.BoneMap[local] : 0;
                }
            }
        }
        var arm = mesh.RefSkeleton.Select(b => ArmBone(b.Name.Instanced)).ToArray();
        // One place per position: every GPU vertex's place (its first vertex's weights stand for all of them).
        var placeOf = new int[count];
        var first = new List<int>();  // per place, its first GPU vertex
        var byKey = new Dictionary<(long, long, long), int>();
        for (int v = 0; v < count; ++v)
        {
            var key = Key(data[v].Position);
            if (!byKey.TryGetValue(key, out int place))
            {
                place = first.Count;
                byKey[key] = place;
                first.Add(v);
            }
            placeOf[v] = place;
        }
        int places = first.Count;
        // The arm's places, numbered as the file's points.
        var point = new int[places];
        var points = new List<int>();  // per point, its place
        for (int p = 0; p < places; ++p)
        {
            int v = first[p];
            float share = 0f;
            for (int k = 0; k < 4; ++k)
            {
                int b = bones[v * 4 + k];
                if (b >= 0 && b < arm.Length && arm[b]) share += weights[v * 4 + k];
            }
            point[p] = share >= kRegionWeight ? points.Count : -1;
            if (point[p] >= 0) points.Add(p);
        }
        if (points.Count < kMinPoints)
        {
            return null;
        }
        // Every face of the mesh by its places (each corner keeps its GPU vertex, for the artist's normals there).
        var ib = lod.IndexBuffer;
        var faces = new List<(int a, int b, int c)>();
        for (int i = 0; i + 2 < ib.Length; i += 3)
        {
            faces.Add(((int)ib[i], (int)ib[i + 1], (int)ib[i + 2]));
        }
        // Each edge (two places) and the faces on it, with the GPU vertices those faces use at its ends.
        var edges = new Dictionary<(int, int), List<(int face, int va, int vb)>>();
        for (int f = 0; f < faces.Count; ++f)
        {
            var (a, b, c) = faces[f];
            foreach (var (u, w) in new[] { (a, b), (b, c), (c, a) })
            {
                int pu = placeOf[u], pw = placeOf[w];
                if (pu == pw) continue;
                var key = pu < pw ? (pu, pw) : (pw, pu);
                int va = pu < pw ? u : w, vb = pu < pw ? w : u;
                if (!edges.TryGetValue(key, out var list)) edges[key] = list = new List<(int, int, int)>();
                list.Add((f, va, vb));
            }
        }
        // The plate lines: the artist's hard edges (the faces on either side don't share their normal at both ends) and open borders,
        // with both ends on the arm and every face on them on the arm (the cut at the elbow isn't a line).
        float hardCos = MathF.Cos(kHardDeg * MathF.PI / 180f);
        bool OnArm(int face) => point[placeOf[faces[face].a]] >= 0 && point[placeOf[faces[face].b]] >= 0 && point[placeOf[faces[face].c]] >= 0;
        var seamEdges = new List<(int, int)>();
        int borders = 0, hard = 0;
        foreach (var (key, list) in edges)
        {
            if (point[key.Item1] < 0 || point[key.Item2] < 0 || !list.All(e => OnArm(e.face))) continue;
            bool line = false;
            if (list.Count == 1)
            {
                line = true;
                ++borders;
            }
            else if (list.Count == 2)
            {
                var (_, a0, b0) = list[0];
                var (_, a1, b1) = list[1];
                bool splitA = Vector3.Dot(Vector3.Normalize(Unpack(data[a0].TangentZ)), Vector3.Normalize(Unpack(data[a1].TangentZ))) < hardCos;
                bool splitB = Vector3.Dot(Vector3.Normalize(Unpack(data[b0].TangentZ)), Vector3.Normalize(Unpack(data[b1].TangentZ))) < hardCos;
                if (splitA && splitB)
                {
                    line = true;
                    ++hard;
                }
            }
            if (line) seamEdges.Add((point[key.Item1], point[key.Item2]));
        }
        var rest = Skeleton.Rest(mesh);
        // Along the arm: -1 at the shoulder, 0 at the elbow, 1 at the wrist, each part on the line between its joints' rest places.
        int Bone(string name) => Array.FindIndex(mesh.RefSkeleton, b => b.Name.Instanced.Equals(name, StringComparison.OrdinalIgnoreCase));
        int shoulder = Bone(Side + "Shoulder"), elbow = Bone(Side + "Elbow"), wrist = Bone(Side + "Wrist");
        var arm3 = new ArmAxes(shoulder >= 0 ? rest[shoulder].Position : (elbow >= 0 ? rest[elbow].Position : Vector3.Zero) - Vector3.UnitX * 30f,
            elbow >= 0 ? rest[elbow].Position : Vector3.Zero, wrist >= 0 && elbow >= 0 ? rest[wrist].Position : Vector3.UnitX * 30f);
        float Along(int pt) => arm3.Along(data[first[points[pt]]].Position);
        // A piece with no forearm (ME2's composite: its shoulder pads `_Sld_` and slivers of its torso `_Tor_` carry the upper arm's
        // bones too) is not the arm's: the sleeve that runs on to the wrist is.
        if (Enumerable.Range(0, points.Count).Max(Along) < 0.3f) return null;
        // The lines chained: walk the line graph from its ends and junctions, each chain from its elbow end toward the hand.
        var adjacent = new List<int>[points.Count];
        for (int i = 0; i < points.Count; ++i) adjacent[i] = new List<int>();
        foreach (var (a, b) in seamEdges)
        {
            adjacent[a].Add(b);
            adjacent[b].Add(a);
        }
        var used = new HashSet<(int, int)>();
        var chains = new List<List<int>>();
        void Walk(int start, int next)
        {
            var chain = new List<int> { start };
            int prev = start, at = next;
            used.Add(start < next ? (start, next) : (next, start));
            while (true)
            {
                chain.Add(at);
                if (adjacent[at].Count != 2) break;
                int onward = adjacent[at][0] == prev ? adjacent[at][1] : adjacent[at][0];
                var e = at < onward ? (at, onward) : (onward, at);
                if (used.Contains(e)) break;
                used.Add(e);
                prev = at;
                at = onward;
            }
            chains.Add(chain);
        }
        for (int i = 0; i < points.Count; ++i)
        {
            if (adjacent[i].Count == 2) continue;  // ends and junctions first
            foreach (int n in adjacent[i])
            {
                if (!used.Contains(i < n ? (i, n) : (n, i))) Walk(i, n);
            }
        }
        for (int i = 0; i < points.Count; ++i)  // what is left is closed loops
        {
            foreach (int n in adjacent[i])
            {
                if (!used.Contains(i < n ? (i, n) : (n, i))) Walk(i, n);
            }
        }
        float Length(List<int> chain)
        {
            float l = 0f;
            for (int i = 1; i < chain.Count; ++i) l += Vector3.Distance(data[first[points[chain[i]]]].Position, data[first[points[chain[i - 1]]]].Position);
            return l;
        }
        chains = chains.Where(c => Length(c) >= kMinChain).Select(c => Along(c[0]) <= Along(c[^1]) ? c : Enumerable.Reverse(c).ToList()).ToList();
        var seam = new float[points.Count];
        foreach (var chain in chains) foreach (int p in chain) seam[p] = 1f;
        // The faces among the arm's points.
        var tris = new List<int>();
        var armFaces = new List<(int a, int b, int c, int id)>();  // the same faces by their GPU corners, each with its triangle's number
        foreach (var (a, b, c) in faces)
        {
            int pa = point[placeOf[a]], pb = point[placeOf[b]], pc = point[placeOf[c]];
            if (pa >= 0 && pb >= 0 && pc >= 0 && pa != pb && pb != pc && pa != pc)
            {
                armFaces.Add((a, b, c, tris.Count / 3));
                tris.AddRange(new[] { pa, pb, pc });
            }
        }
        // The plate lines in the textures (stage 1b), each sample a triangle and two weights.
        TextureLines.Result textureLines;
        using (Profile.Stage("texture lines")) textureLines = TextureLines.Find(export, mesh, armFaces, cache);
        Vector3 SampleAt(TextureLines.Sample s)
        {
            int t = s.Face * 3;
            return data[first[points[tris[t]]]].Position * s.B0 + data[first[points[tris[t + 1]]]].Position * s.B1 +
                   data[first[points[tris[t + 2]]]].Position * (1f - s.B0 - s.B1);
        }
        // Each point's distance to the nearest plate line (game units), for the light the lines throw on the plates.
        var linePoints = textureLines.Lines.SelectMany(l => l).Select(SampleAt).Concat(chains.SelectMany(c => c).Select(p => data[first[points[p]]].Position)).ToList();
        var lineDist = new float[points.Count];
        var lineDistScope = Profile.Stage("line distance");
        for (int pt = 0; pt < points.Count; ++pt)
        {
            var p = data[first[points[pt]]].Position;
            float best = 1e6f;
            foreach (var q in linePoints) best = MathF.Min(best, Vector3.DistanceSquared(p, q));
            lineDist[pt] = linePoints.Count > 0 ? MathF.Sqrt(best) : 1e3f;
        }
        float textureLength = textureLines.Lines.Sum(l =>
        {
            float sum = 0f;
            for (int i = 1; i < l.Count; ++i) sum += Vector3.Distance(SampleAt(l[i]), SampleAt(l[i - 1]));
            return sum;
        });
        // A point's normal: its GPU vertices' authored normals averaged (a hard edge's two sides meet in the middle); checked to point out
        // of the arm: against the heaviest bone's axis, the most of them must face away.
        var normals = new Vector3[points.Count];
        for (int v = 0; v < count; ++v)
        {
            int pt = point[placeOf[v]];
            if (pt >= 0) normals[pt] += Vector3.Normalize(Unpack(data[v].TangentZ));
        }
        var child = new int[mesh.RefSkeleton.Length];
        Array.Fill(child, -1);
        for (int b = mesh.RefSkeleton.Length - 1; b > 0; --b) child[mesh.RefSkeleton[b].ParentIndex] = b;
        int outward = 0;
        for (int pt = 0; pt < points.Count; ++pt)
        {
            int v = first[points[pt]];
            int heavy = bones[v * 4];
            float heavyWeight = weights[v * 4];
            for (int k = 1; k < 4; ++k)
            {
                if (weights[v * 4 + k] > heavyWeight) { heavyWeight = weights[v * 4 + k]; heavy = bones[v * 4 + k]; }
            }
            normals[pt] = normals[pt].LengthSquared() > 1e-12f ? Vector3.Normalize(normals[pt]) : Vector3.UnitZ;
            var toChild = child[heavy] >= 0 ? rest[child[heavy]].Position - rest[heavy].Position : Vector3.Zero;
            var boneAxis = toChild.LengthSquared() > 1e-6f ? Vector3.Normalize(toChild) : Vector3.Transform(Vector3.UnitX, rest[heavy].Rotation);
            var radial = data[v].Position - rest[heavy].Position;
            radial -= boneAxis * Vector3.Dot(radial, boneAxis);
            if (Vector3.Dot(normals[pt], radial) > 0f) ++outward;
        }
        float sign = outward * 2 >= points.Count ? 1f : -1f;
        // The channels (version 4, Streams.cs): streams along the forearm over this surface, steered by its plate lines.
        var bindPos = points.Select(p => data[first[p]].Position).ToList();
        var bindNormals = normals.Select(n => n * sign).ToList();
        var steering = textureLines.Lines.Select(l => (IReadOnlyList<Vector3>)l.Select(SampleAt).ToList())
            .Concat(chains.Select(c => (IReadOnlyList<Vector3>)c.Select(p => data[first[points[p]]].Position).ToList())).ToList();
        lineDistScope.Dispose();
        string streamNote;
        List<List<Streams.Sample>> streams;
        using (Profile.Stage("streams")) streams = Streams.Make(bindPos, bindNormals, tris, steering, arm3, out streamNote);
        // The carriers: every bone a kept point rides on.
        var carrierOf = new Dictionary<int, int>();
        var carriers = new List<int>();
        foreach (int p in points)
        {
            int v = first[p];
            for (int k = 0; k < 4; ++k)
            {
                if (weights[v * 4 + k] <= 0f) continue;
                int b = bones[v * 4 + k];
                if (!carrierOf.ContainsKey(b)) { carrierOf[b] = carriers.Count; carriers.Add(b); }
            }
        }
        using var stream = new MemoryStream();
        using (var w = new BinaryWriter(stream, Encoding.UTF8, leaveOpen: true))
        {
            w.Write(Encoding.ASCII.GetBytes("MEVRSH01"));
            w.Write(4u);
            w.Write((uint)lod.NumVertices);
            w.Write((ushort)mesh.RefSkeleton.Length);
            w.Write((ushort)carriers.Count);
            foreach (int b in carriers)
            {
                var name = Encoding.UTF8.GetBytes(mesh.RefSkeleton[b].Name.Instanced);
                w.Write((ushort)name.Length);
                w.Write(name);
            }
            w.Write((uint)points.Count);
            for (int pt = 0; pt < points.Count; ++pt)
            {
                int v = first[points[pt]];
                var p = data[v].Position;
                var n = normals[pt] * sign;
                var usedK = Enumerable.Range(0, 4).Where(k => weights[v * 4 + k] > 0f).ToList();
                float total = usedK.Sum(k => weights[v * 4 + k]);
                w.Write((byte)usedK.Count);
                foreach (int k in usedK)
                {
                    int b = bones[v * 4 + k];
                    var inv = Quaternion.Inverse(rest[b].Rotation);
                    var lp = Vector3.Transform(p - rest[b].Position, inv);
                    var ln = Vector3.Transform(n, inv);
                    w.Write((ushort)carrierOf[b]);
                    w.Write(weights[v * 4 + k] / total);
                    w.Write(lp.X); w.Write(lp.Y); w.Write(lp.Z);
                    w.Write(ln.X); w.Write(ln.Y); w.Write(ln.Z);
                }
                w.Write(Along(pt));
                w.Write(seam[pt]);
                w.Write(lineDist[pt]);
            }
            w.Write((uint)(tris.Count / 3));
            foreach (int t in tris) w.Write((uint)t);
            w.Write((uint)chains.Count);
            foreach (var chain in chains)
            {
                w.Write((ushort)Math.Min(chain.Count, 65535));
                foreach (int p in chain.Take(65535)) w.Write((uint)p);
            }
            w.Write((uint)textureLines.Lines.Count);
            foreach (var line in textureLines.Lines)
            {
                w.Write((ushort)Math.Min(line.Count, 65535));
                foreach (var s in line.Take(65535))
                {
                    w.Write((uint)s.Face);
                    w.Write(s.B0);
                    w.Write(s.B1);
                }
            }
            w.Write((uint)streams.Count);
            foreach (var channel in streams)
            {
                w.Write((ushort)Math.Min(channel.Count, 65535));
                foreach (var s in channel.Take(65535))
                {
                    w.Write((uint)s.Triangle);
                    w.Write(s.B0);
                    w.Write(s.B1);
                }
            }
        }
        float lineLength = chains.Sum(Length);
        string summary = string.Format(CultureInfo.InvariantCulture,
            "{0} points ({1} GPU vertices), {2} triangles, {3} bones; plate lines in the mesh: {4} hard edges, {5} open borders, {6} chains of " +
            "{7:0} cm; in the textures: {8} lines of {9:0} cm ({10}); channels: {11}; normals {12:0}% out{13}",
            points.Count, Enumerable.Range(0, count).Count(v => point[placeOf[v]] >= 0), tris.Count / 3, carriers.Count,
            hard, borders, chains.Count, lineLength, textureLines.Lines.Count, textureLength, string.Join("; ", textureLines.Notes),
            streamNote, 100.0 * outward / points.Count, sign < 0 ? " (flipped)" : "");
        return (stream.ToArray(), summary);
    }
}

// The arm's rest line: shoulder, elbow, wrist. `Along`: -1 at the shoulder, 0 at the elbow, 1 at the wrist, past 1 on the hand, each
// part measured on its own bone's line (behind the elbow on the upper arm's, from it on the forearm's); `Axis`: the way toward the
// hand there, blended over the elbow.
internal readonly record struct ArmAxes(Vector3 Shoulder, Vector3 Elbow, Vector3 Wrist)
{
    public float ForeLength => Math.Max((Wrist - Elbow).Length(), 1e-3f);
    public float UpperLength => Math.Max((Elbow - Shoulder).Length(), 1e-3f);
    public Vector3 Fore => (Wrist - Elbow) / ForeLength;
    public Vector3 Upper => (Elbow - Shoulder) / UpperLength;

    public float Along(Vector3 x)
    {
        float fore = Vector3.Dot(x - Elbow, Fore) / ForeLength;
        if (fore >= 0f) return fore;
        float upper = Vector3.Dot(x - Elbow, Upper) / UpperLength;  // negative behind the elbow
        return Math.Min(upper, 0f);
    }

    public Vector3 Axis(float along)
    {
        float t = Math.Clamp((along + 0.1f) / 0.2f, 0f, 1f);
        var a = Upper * (1f - t) + Fore * t;
        return a.LengthSquared() > 1e-8f ? Vector3.Normalize(a) : Fore;
    }
}
