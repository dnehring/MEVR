// SPDX-License-Identifier: GPL-3.0-only
// mevr-rig contact: the hands' collision shapes from the player's own game files (research/104). Step 0 (the probe and the
// physics assets' census, which the bench `mevr-contact-bench` reads): `contact physics <package> [--dump]` lists a package's
// physics assets (the game's own hit volumes per rig); `contact probe <package> <mesh> --out <folder>` writes a mesh's LOD 0
// surface and skeleton for the bench. The files are the player's game data: local, never committed or shipped.
// Uses Legendary Explorer's library (GPL-3.0).
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Numerics;
using System.Text;
using System.Text.RegularExpressions;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.BinaryConverters;

namespace Mevr.Rig;

internal static class Contact
{
    public static int Run(string[] args)
    {
        if (args.Length < 3)
        {
            Console.Error.WriteLine("mevr-rig contact physics <package> [--dump]\n" +
                                    "mevr-rig contact probe <package> <mesh path, or its end> --out <folder> [--physics <asset path end>]");
            return 2;
        }
        return args[1] switch
        {
            "physics" => Physics(args),
            "probe" => Probe(args),
            "census" => CensusRun(args),
            "actors" => ActorsRun(args),
            "fit" => ContactFit.Run(args),
            "fit-all" => ContactFit.RunAll(args),
            _ => 2,
        };
    }

    static string F(double v) => v.ToString("0.####", CultureInfo.InvariantCulture);

    // The property tree of a struct or an object, one line per property (the first run learns the layout from it).
    static void Tree(PropertyCollection props, string indent, TextWriter w, int depth = 0)
    {
        foreach (var p in props)
        {
            string line = $"{indent}{p.Name.Instanced} <{p.PropType}>";
            switch (p)
            {
                case FloatProperty f: line += " " + F(f.Value); break;
                case IntProperty i: line += " " + i.Value; break;
                case NameProperty n: line += " " + n.Value.Instanced; break;
                case BoolProperty b: line += " " + b.Value; break;
                case ObjectProperty o: line += " " + o.Value; break;
                case ByteProperty by: line += " " + by.Value; break;
                case EnumProperty en: line += " " + en.Value.Instanced; break;
            }
            w.WriteLine(line);
            if (depth > 6) continue;
            if (p is StructProperty s) Tree(s.Properties, indent + "  ", w, depth + 1);
            else if (p is ArrayPropertyBase a)
            {
                int n = 0;
                foreach (var item in a.Properties)
                {
                    if (n++ >= 2) { w.WriteLine(indent + "  ..."); break; }
                    if (item is StructProperty si) { w.WriteLine(indent + "  [item]"); Tree(si.Properties, indent + "    ", w, depth + 1); }
                    else w.WriteLine(indent + "  [item] " + item.PropType);
                }
            }
        }
    }

    static int Physics(string[] args)
    {
        using var package = MEPackageHandler.OpenMEPackage(args[2], forceLoadFromDisk: true);
        bool dump = args.Contains("--dump");
        foreach (var e in package.Exports.Where(e => e.ClassName == "PhysicsAsset"))
        {
            var bodies = e.GetProperty<ArrayProperty<ObjectProperty>>("BodySetup");
            Console.WriteLine($"{e.InstancedFullPath}: {bodies?.Count ?? 0} bodies");
            if (bodies == null) continue;
            var names = new List<string>();
            foreach (var b in bodies)
            {
                var be = package.GetUExport(b.Value);
                names.Add(be?.GetProperty<NameProperty>("BoneName")?.Value.Instanced ?? "?");
            }
            Console.WriteLine("  bones: " + string.Join(" ", names));
            if (dump && bodies.Count > 0)
            {
                var be = package.GetUExport(bodies[Math.Min(3, bodies.Count - 1)].Value);
                Console.WriteLine($"  --- body {be.InstancedFullPath} ({be.ClassName})");
                Tree(be.GetProperties(), "    ", Console.Out);
                dump = false;
            }
        }
        return 0;
    }

    // `contact actors <BioGame folder> <out.csv> [--threads n]` (research/104 steps 0.3 and 0.4): per level package, the actors a
    // hand could meet that the pawn list never has (SkeletalMeshActors wearing a character's mesh) and how many drawn static
    // meshes the line trace cannot stop on (a StaticMeshComponent with collision switched off). Placed actors only: what the game
    // spawns at run time (squad, most NPCs) is not in a level file, so these are the upper bound of the scene's extras.
    static int ActorsRun(string[] args)
    {
        string root = args[2];
        string outPath = args[3];
        int threads = int.Parse(Program.Arg(args, "--threads") ?? "4", CultureInfo.InvariantCulture);
        var files = Directory.EnumerateFiles(root, "*.pcc", SearchOption.AllDirectories)
            .Where(f => Path.GetFileName(f).StartsWith("BioD_", StringComparison.OrdinalIgnoreCase) || Path.GetFileName(f).StartsWith("BioA_", StringComparison.OrdinalIgnoreCase)).ToList();
        var rows = new System.Collections.Concurrent.ConcurrentBag<string>();
        var names = new System.Collections.Concurrent.ConcurrentDictionary<string, (int total, int off)>();
        int done = 0;
        System.Threading.Tasks.Parallel.ForEach(files, new System.Threading.Tasks.ParallelOptions { MaxDegreeOfParallelism = threads }, file =>
        {
            try
            {
                using var package = MEPackageHandler.OpenMEPackage(file, forceLoadFromDisk: true);
                int pawns = 0, skelActors = 0, skelPeople = 0, staticMeshComponents = 0, noCollide = 0, noLine = 0, interp = 0;
                foreach (var e in package.Exports)
                {
                    string c = e.ClassName;
                    if (c.EndsWith("Pawn", StringComparison.Ordinal) && !e.IsArchetype && !e.IsDefaultObject)
                    {
                        ++pawns;
                    }
                    else if (c == "StaticMeshComponent")
                    {
                        ++staticMeshComponents;
                        bool off = false;
                        if (e.GetProperty<BoolProperty>("CollideActors")?.Value == false) { ++noCollide; off = true; }
                        else if (e.GetProperty<BoolProperty>("BlockZeroExtent")?.Value == false) ++noLine;
                        // Step 0.4b: which meshes (by name) the off ones are: decoration (cables, glow, rocks) or things a hand meets.
                        var sm = e.GetProperty<ObjectProperty>("StaticMesh");
                        string meshName = sm == null ? "" : (package.GetEntry(sm.Value)?.ObjectName.Instanced ?? "");
                        if (meshName.Length > 0)
                        {
                            names.AddOrUpdate(meshName, _ => (1, off ? 1 : 0), (_, v) => (v.total + 1, v.off + (off ? 1 : 0)));
                        }
                    }
                    else if (c == "SkeletalMeshComponent" && e.Parent is ExportEntry parent && parent.ClassName.Contains("SkeletalMeshActor"))
                    {
                        ++skelActors;
                        var mesh = e.GetProperty<ObjectProperty>("SkeletalMesh");
                        string name = mesh == null ? "" : (package.GetEntry(mesh.Value)?.ObjectName.Instanced ?? "");
                        if (Regex.IsMatch(name, "_ARM_|_MDL", RegexOptions.IgnoreCase) && !Regex.IsMatch(name, "HED|FAC|HAIR", RegexOptions.IgnoreCase)) ++skelPeople;
                    }
                    else if (c == "InterpActor")
                    {
                        ++interp;
                    }
                }
                if (pawns + skelActors + staticMeshComponents + interp > 0)
                {
                    rows.Add(string.Join(",", Path.GetRelativePath(root, file), pawns, skelActors, skelPeople, staticMeshComponents, noCollide, noLine, interp));
                }
            }
            catch (Exception ex)
            {
                Console.Error.WriteLine($"{Path.GetFileName(file)}: {ex.Message}");
            }
            int n = System.Threading.Interlocked.Increment(ref done);
            if (n % 250 == 0) Console.Error.WriteLine($"  {n} of {files.Count} packages");
        });
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(outPath)));
        File.WriteAllLines(outPath, new[] { "file,placedPawns,skeletalMeshActors,characterMeshActors,staticMeshComponents,collideActorsOff,blockZeroExtentOff,interpActors" }
            .Concat(rows.OrderBy(r => r, StringComparer.Ordinal)));
        // propnames.csv next to it: every static mesh's name, how many components use it and how many of those have collision off.
        string namesPath = Path.Combine(Path.GetDirectoryName(Path.GetFullPath(outPath)), "propnames.csv");
        File.WriteAllLines(namesPath, new[] { "mesh,components,collideActorsOff" }
            .Concat(names.OrderByDescending(kv => kv.Value.off).ThenBy(kv => kv.Key, StringComparer.Ordinal)
                .Select(kv => $"{kv.Key},{kv.Value.total},{kv.Value.off}")));
        Console.WriteLine($"{rows.Count} level packages -> {outPath}; {names.Count} mesh names -> {namesPath}");
        return 0;
    }

    // `contact census <BioGame folder> <out folder> [--threads n]`: every skeletal mesh (its file, path, LOD 0's vertices, bone
    // names) into meshes.csv and every physics asset (its bodies' bones) into physics.csv, for the bench's table and for the rigs'
    // bone names against core/ik/HandContact's Classify (research/104 step 0.2).
    static int CensusRun(string[] args)
    {
        string root = args[2];
        string outDir = args[3];
        int threads = int.Parse(Program.Arg(args, "--threads") ?? "4", CultureInfo.InvariantCulture);
        var files = Directory.EnumerateFiles(root, "*.pcc", SearchOption.AllDirectories).ToList();
        var meshRows = new System.Collections.Concurrent.ConcurrentBag<string>();
        var physRows = new System.Collections.Concurrent.ConcurrentBag<string>();
        int done = 0;
        System.Threading.Tasks.Parallel.ForEach(files, new System.Threading.Tasks.ParallelOptions { MaxDegreeOfParallelism = threads }, file =>
        {
            try
            {
                using var package = MEPackageHandler.OpenMEPackage(file, forceLoadFromDisk: true);
                string rel = Path.GetRelativePath(root, file);
                foreach (var e in package.Exports.Where(e => e.ClassName == "SkeletalMesh"))
                {
                    try
                    {
                        var mesh = ObjectBinary.From<SkeletalMesh>(e);
                        var lod = mesh.LODModels[0];
                        meshRows.Add(string.Join(",", rel, e.InstancedFullPath, lod.NumVertices, mesh.RefSkeleton.Length,
                            string.Join(" ", mesh.RefSkeleton.Select((b, i) => i == 0 ? -1 : b.ParentIndex)),
                            string.Join(" ", mesh.RefSkeleton.Select(b => b.Name.Instanced))));
                    }
                    catch (Exception ex)
                    {
                        meshRows.Add($"{rel},{e.InstancedFullPath},error,{ex.GetType().Name}");
                    }
                }
                foreach (var e in package.Exports.Where(e => e.ClassName == "PhysicsAsset"))
                {
                    var bodies = e.GetProperty<ArrayProperty<ObjectProperty>>("BodySetup");
                    var names = new List<string>();
                    if (bodies != null)
                    {
                        foreach (var b in bodies)
                        {
                            var be = package.GetUExport(b.Value);
                            names.Add(be?.GetProperty<NameProperty>("BoneName")?.Value.Instanced ?? "?");
                        }
                    }
                    physRows.Add(string.Join(",", rel, e.InstancedFullPath, names.Count, string.Join(" ", names)));
                }
            }
            catch (Exception ex)
            {
                Console.Error.WriteLine($"{Path.GetFileName(file)}: {ex.Message}");
            }
            int n = System.Threading.Interlocked.Increment(ref done);
            if (n % 250 == 0) Console.Error.WriteLine($"  {n} of {files.Count} packages");
        });
        Directory.CreateDirectory(outDir);
        File.WriteAllLines(Path.Combine(outDir, "meshes.csv"), new[] { "file,path,vertices,bones,parents,boneNames" }.Concat(meshRows.OrderBy(r => r, StringComparer.Ordinal)));
        File.WriteAllLines(Path.Combine(outDir, "physics.csv"), new[] { "file,path,bodies,boneNames" }.Concat(physRows.OrderBy(r => r, StringComparer.Ordinal)));
        Console.WriteLine($"{meshRows.Count} meshes, {physRows.Count} physics assets in {files.Count} packages -> {outDir}");
        return 0;
    }

    // `contact probe <package> <mesh> --out <folder> [--physics <asset path end>]`: one mesh's LOD 0 for the bench (research/104
    // section 6): <name>.probe.json (the skeleton's local bind pose, each bone's name and parent, the physics asset's bodies if
    // one is named) and <name>.probe.bin (little endian: u32 vertices, u32 triangles, f32 x3 positions, u8 x4 weights, u16 x4
    // bone indices into the skeleton, u32 x3 per triangle). Game units (1 unit = 1 cm), the mesh's own space.
    static int Probe(string[] args)
    {
        string outDir = Program.Arg(args, "--out") ?? ".";
        using var package = MEPackageHandler.OpenMEPackage(args[2], forceLoadFromDisk: true);
        var export = Lex.FindMesh(package, args[3]);
        var mesh = ObjectBinary.From<SkeletalMesh>(export);
        var lod = mesh.LODModels[0];
        var data = lod.VertexBufferGPUSkin.VertexData;
        int count = data.Length;
        var bones = new ushort[count * 4];
        var weights = new byte[count * 4];
        foreach (var chunk in lod.Chunks)
        {
            for (int i = 0; i < chunk.NumRigidVertices + chunk.NumSoftVertices; ++i)
            {
                int v = (int)chunk.BaseVertexIndex + i;
                if (v >= count) continue;
                for (int k = 0; k < 4; ++k)
                {
                    int local = data[v].InfluenceBones[k];
                    weights[v * 4 + k] = data[v].InfluenceWeights[k];
                    bones[v * 4 + k] = (ushort)(local < chunk.BoneMap.Length ? chunk.BoneMap[local] : 0);
                }
            }
        }
        string name = export.ObjectName.Instanced;
        Directory.CreateDirectory(outDir);
        using (var w = new BinaryWriter(File.Create(Path.Combine(outDir, name + ".probe.bin"))))
        {
            int tris = lod.IndexBuffer.Length / 3;
            w.Write((uint)count);
            w.Write((uint)tris);
            for (int v = 0; v < count; ++v) { w.Write(data[v].Position.X); w.Write(data[v].Position.Y); w.Write(data[v].Position.Z); }
            w.Write(weights);
            foreach (var b in bones) w.Write(b);
            for (int i = 0; i < tris * 3; ++i) w.Write((uint)lod.IndexBuffer[i]);
        }
        var sb = new StringBuilder();
        sb.Append("{\"version\":1,\"game\":\"").Append(Lex.Game).Append("\",\"mesh\":\"").Append(export.InstancedFullPath).Append("\",\"bones\":[");
        for (int i = 0; i < mesh.RefSkeleton.Length; ++i)
        {
            var b = mesh.RefSkeleton[i];
            if (i > 0) sb.Append(',');
            sb.Append("{\"name\":\"").Append(b.Name.Instanced).Append("\",\"parent\":").Append(i == 0 ? -1 : b.ParentIndex)
              .Append(",\"p\":[").Append(F(b.Position.X)).Append(',').Append(F(b.Position.Y)).Append(',').Append(F(b.Position.Z))
              .Append("],\"q\":[").Append(F(b.Orientation.X)).Append(',').Append(F(b.Orientation.Y)).Append(',').Append(F(b.Orientation.Z)).Append(',').Append(F(b.Orientation.W)).Append("]}");
        }
        sb.Append("],\"bodies\":");
        string phys = Program.Arg(args, "--physics");
        string physPackage = Program.Arg(args, "--physics-package");
        if (phys == null)
        {
            sb.Append("[]");
        }
        else if (physPackage != null)
        {
            using var other = MEPackageHandler.OpenMEPackage(physPackage, forceLoadFromDisk: true);
            sb.Append(PhysicsJson(other, phys));
        }
        else
        {
            sb.Append(PhysicsJson(package, phys));
        }
        sb.Append('}');
        File.WriteAllText(Path.Combine(outDir, name + ".probe.json"), sb.ToString());
        Console.WriteLine($"{name}: {count} vertices, {lod.IndexBuffer.Length / 3} triangles, {mesh.RefSkeleton.Length} bones -> {outDir}");
        return 0;
    }

    static float Fl(PropertyCollection props, string name) => props.GetProp<FloatProperty>(name)?.Value ?? 0f;

    static (Vector3 axisX, Vector3 axisY, Vector3 axisZ, Vector3 origin) Tm(StructProperty tm)
    {
        Vector3 Row(string plane)
        {
            var p = tm.Properties.GetProp<StructProperty>(plane);
            return p == null ? Vector3.Zero : new Vector3(Fl(p.Properties, "X"), Fl(p.Properties, "Y"), Fl(p.Properties, "Z"));
        }
        return (Row("XPlane"), Row("YPlane"), Row("ZPlane"), Row("WPlane"));
    }

    static string V3(Vector3 v) => $"[{F(v.X)},{F(v.Y)},{F(v.Z)}]";

    // A physics asset's bodies as the bench reads them (tools/contact-bench): per body its bone and shapes in the BONE's frame.
    // A KBoxElem's X, Y, Z are full lengths (halved here), a KSphylElem lies along its matrix's Z with `Length` between the
    // hemispheres' centres.
    static string PhysicsJson(IMEPackage package, string pathEnd)
    {
        var asset = package.Exports.FirstOrDefault(e => e.ClassName == "PhysicsAsset" &&
            e.InstancedFullPath.EndsWith(pathEnd, StringComparison.OrdinalIgnoreCase));
        if (asset == null) throw new InvalidOperationException($"no PhysicsAsset ending '{pathEnd}' in {package.FilePath}");
        var sb = new StringBuilder("[");
        bool firstBody = true;
        foreach (var b in asset.GetProperty<ArrayProperty<ObjectProperty>>("BodySetup") ?? new ArrayProperty<ObjectProperty>("BodySetup"))
        {
            var body = package.GetUExport(b.Value);
            var agg = body?.GetProperty<StructProperty>("AggGeom");
            if (agg == null) continue;
            var shapes = new List<string>();
            foreach (var s in agg.Properties.GetProp<ArrayProperty<StructProperty>>("SphereElems") ?? new ArrayProperty<StructProperty>("SphereElems"))
            {
                var (x, y, z, o) = Tm(s.Properties.GetProp<StructProperty>("TM"));
                shapes.Add($"{{\"type\":\"sphere\",\"c\":{V3(o)},\"r\":{F(Fl(s.Properties, "Radius"))}}}");
            }
            foreach (var s in agg.Properties.GetProp<ArrayProperty<StructProperty>>("SphylElems") ?? new ArrayProperty<StructProperty>("SphylElems"))
            {
                var (x, y, z, o) = Tm(s.Properties.GetProp<StructProperty>("TM"));
                float half = Fl(s.Properties, "Length") * 0.5f;
                shapes.Add($"{{\"type\":\"sphyl\",\"a\":{V3(o - z * half)},\"b\":{V3(o + z * half)},\"r\":{F(Fl(s.Properties, "Radius"))}}}");
            }
            foreach (var s in agg.Properties.GetProp<ArrayProperty<StructProperty>>("BoxElems") ?? new ArrayProperty<StructProperty>("BoxElems"))
            {
                var (x, y, z, o) = Tm(s.Properties.GetProp<StructProperty>("TM"));
                var h = new Vector3(Fl(s.Properties, "X"), Fl(s.Properties, "Y"), Fl(s.Properties, "Z")) * 0.5f;
                shapes.Add($"{{\"type\":\"box\",\"c\":{V3(o)},\"x\":{V3(x)},\"y\":{V3(y)},\"z\":{V3(z)},\"h\":{V3(h)}}}");
            }
            if (!firstBody) sb.Append(',');
            firstBody = false;
            sb.Append("{\"bone\":\"").Append(body.GetProperty<NameProperty>("BoneName")?.Value.Instanced).Append("\",\"shapes\":[")
              .Append(string.Join(",", shapes)).Append("]}");
        }
        return sb.Append(']').ToString();
    }
}
