// SPDX-License-Identifier: GPL-3.0-only
// mevr-rig shell: the left forearm and hand of a character's mesh, from the player's own game files (research/106 section 9):
// the surface the biotic arm is drawn on, so it sits on that armour's own plates. One file per mesh, read by the mod's
// core/vr/ArmShell. The files are the player's game data: local, never committed or shipped. Uses Legendary Explorer's
// library (GPL-3.0).
//
// The file (little endian; core/vr/ArmShell.hpp has the reader): "MEVRSH01", u32 version 1, u32 the mesh's LOD 0 vertices,
// u16 its skeleton's bone count (both: the check that a live mesh is this one), u16 carrierCount + each carrier's bone name
// (u16 len + bytes), u32 pointCount, per point u8 influenceCount (1..4) then per influence u16 carrier, f32 weight, f32 p[3],
// f32 n[3] (the point and its outward normal in that bone's bind frame, game units; the weights sum to 1), u32 triangleCount,
// per triangle u32 x3 (indices into the points).
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Numerics;
using System.Text;
using System.Text.RegularExpressions;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Unreal.BinaryConverters;

namespace Mevr.Rig;

internal static class Shell
{
    // The bones the shell is cut from: the forearm (LeftElbow and its twists), the hand (LeftWrist) and its fingers.
    public static bool ArmBone(string name) =>
        name.Equals("LeftElbow", StringComparison.OrdinalIgnoreCase) ||
        name.StartsWith("LeftElbowTwist", StringComparison.OrdinalIgnoreCase) ||
        name.Equals("LeftWrist", StringComparison.OrdinalIgnoreCase) ||
        (name.StartsWith("Left", StringComparison.OrdinalIgnoreCase) && name.Contains("Finger", StringComparison.OrdinalIgnoreCase));

    const float kRegionWeight = 0.5f;  // a vertex is the arm's when at least this share of it rides on the arm's bones
    const int kMinPoints = 30;         // fewer: the mesh has no arm (a head, a torso piece)

    public static int Run(string[] args)
    {
        if (args.Length < 3)
        {
            Console.Error.WriteLine("mevr-rig shell <package> <mesh path, or its end> --out <folder>\n" +
                                    "mevr-rig shell-all <CookedPCConsole folder> --out <folder> [--packages <regex>] [--name <regex>]");
            return 2;
        }
        string outDir = Program.Arg(args, "--out") ?? ".";
        using var package = MEPackageHandler.OpenMEPackage(args[1], forceLoadFromDisk: true);
        var export = Lex.FindMesh(package, args[2]);
        var mesh = ObjectBinary.From<SkeletalMesh>(export);
        var built = Build(mesh);
        if (built == null)
        {
            Console.WriteLine($"{export.ObjectName.Instanced}: no left forearm or hand on this mesh");
            return 3;
        }
        Directory.CreateDirectory(outDir);
        string file = Path.Combine(outDir, export.ObjectName.Instanced + ".shell.bin");
        File.WriteAllBytes(file, built.Value.bytes);
        Console.WriteLine($"{export.ObjectName.Instanced}: {built.Value.summary} -> {file}");
        return 0;
    }

    // Every skeletal mesh of the matching packages (a mesh cooked into several packages is built once, by its name and vertices).
    public static int RunAll(string[] args)
    {
        if (args.Length < 2)
        {
            return Run(Array.Empty<string>());
        }
        string root = args[1];
        string outDir = Program.Arg(args, "--out") ?? ".";
        var packages = new Regex(Program.Arg(args, "--packages") ?? "^BIOG_HM[MF]_ARM_.*_R\\.pcc$", RegexOptions.IgnoreCase);
        var names = new Regex(Program.Arg(args, "--name") ?? ".", RegexOptions.IgnoreCase);
        Directory.CreateDirectory(outDir);
        var done = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        int built = 0, skipped = 0, failed = 0;
        foreach (string file in Directory.EnumerateFiles(root, "*.pcc", SearchOption.AllDirectories)
                     .Where(f => packages.IsMatch(Path.GetFileName(f))).OrderBy(f => f, StringComparer.OrdinalIgnoreCase))
        {
            using var package = MEPackageHandler.OpenMEPackage(file, forceLoadFromDisk: true);
            foreach (var e in package.Exports.Where(e => e.ClassName == "SkeletalMesh" && names.IsMatch(e.ObjectName.Instanced)))
            {
                try
                {
                    var mesh = ObjectBinary.From<SkeletalMesh>(e);
                    if (mesh.RefSkeleton.Length < 20 || !done.Add(e.ObjectName.Instanced + "/" + mesh.LODModels[0].NumVertices))
                    {
                        continue;
                    }
                    var shell = Build(mesh);
                    if (shell == null)
                    {
                        ++skipped;
                        continue;
                    }
                    File.WriteAllBytes(Path.Combine(outDir, e.ObjectName.Instanced + ".shell.bin"), shell.Value.bytes);
                    Console.WriteLine($"{Path.GetFileName(file)} {e.InstancedFullPath}: {shell.Value.summary}");
                    ++built;
                }
                catch (Exception ex)
                {
                    Console.Error.WriteLine($"{Path.GetFileName(file)} {e.InstancedFullPath}: {ex.GetType().Name}: {ex.Message}");
                    ++failed;
                }
            }
        }
        Console.WriteLine($"{built} shells, {skipped} meshes without an arm, {failed} failed -> {outDir}");
        return failed > 0 && built == 0 ? 1 : 0;
    }

    static Vector3 Unpack(PackedNormal n) => new((n.X - 127.5f) / 127.5f, (n.Y - 127.5f) / 127.5f, (n.Z - 127.5f) / 127.5f);

    public static (byte[] bytes, string summary)? Build(SkeletalMesh mesh)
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
        var index = new int[count];
        var points = new List<int>();
        for (int v = 0; v < count; ++v)
        {
            float share = 0f;
            for (int k = 0; k < 4; ++k)
            {
                int b = bones[v * 4 + k];
                if (b >= 0 && b < arm.Length && arm[b]) share += weights[v * 4 + k];
            }
            index[v] = share >= kRegionWeight ? points.Count : -1;
            if (index[v] >= 0) points.Add(v);
        }
        if (points.Count < kMinPoints)
        {
            return null;
        }
        var tris = new List<int>();
        var ib = lod.IndexBuffer;
        for (int i = 0; i + 2 < ib.Length; i += 3)
        {
            int a = index[ib[i]], b = index[ib[i + 1]], c = index[ib[i + 2]];
            if (a >= 0 && b >= 0 && c >= 0) tris.AddRange(new[] { a, b, c });
        }
        var rest = Skeleton.Rest(mesh);
        // The authored normals, checked to point out of the arm: against the heaviest bone's axis, the most of them must face away.
        // A bone's axis: toward its first child (a fingertip, which has none, its own X).
        var child = new int[mesh.RefSkeleton.Length];
        Array.Fill(child, -1);
        for (int b = mesh.RefSkeleton.Length - 1; b > 0; --b) child[mesh.RefSkeleton[b].ParentIndex] = b;
        int outward = 0;
        foreach (int v in points)
        {
            int heavy = bones[v * 4];
            float heavyWeight = weights[v * 4];
            for (int k = 1; k < 4; ++k)
            {
                if (weights[v * 4 + k] > heavyWeight) { heavyWeight = weights[v * 4 + k]; heavy = bones[v * 4 + k]; }
            }
            var p = data[v].Position;
            var toChild = child[heavy] >= 0 ? rest[child[heavy]].Position - rest[heavy].Position : Vector3.Zero;
            var axis = toChild.LengthSquared() > 1e-6f ? Vector3.Normalize(toChild) : Vector3.Transform(Vector3.UnitX, rest[heavy].Rotation);
            var radial = p - rest[heavy].Position;
            radial -= axis * Vector3.Dot(radial, axis);
            if (Vector3.Dot(Unpack(data[v].TangentZ), radial) > 0f) ++outward;
        }
        float sign = outward * 2 >= points.Count ? 1f : -1f;
        // The carriers: every bone a kept point rides on.
        var carrierOf = new Dictionary<int, int>();
        var carriers = new List<int>();
        foreach (int v in points)
        {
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
            w.Write(1u);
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
            foreach (int v in points)
            {
                var p = data[v].Position;
                var n = Vector3.Normalize(Unpack(data[v].TangentZ) * sign);
                var used = Enumerable.Range(0, 4).Where(k => weights[v * 4 + k] > 0f).ToList();
                float total = used.Sum(k => weights[v * 4 + k]);
                w.Write((byte)used.Count);
                foreach (int k in used)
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
            }
            w.Write((uint)(tris.Count / 3));
            foreach (int t in tris) w.Write((uint)t);
        }
        string summary = string.Format(CultureInfo.InvariantCulture, "{0} points, {1} triangles, {2} bones ({3}), normals {4:0}% out{5}",
            points.Count, tris.Count / 3, carriers.Count, string.Join(" ", carriers.Select(b => mesh.RefSkeleton[b].Name.Instanced)),
            100.0 * outward / points.Count, sign < 0 ? " (flipped)" : "");
        return (stream.ToArray(), summary);
    }
}
