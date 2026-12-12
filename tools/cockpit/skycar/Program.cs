// SPDX-License-Identifier: GPL-3.0-only
// tools/cockpit/skycar/README.md: ME2's first-person skycab chase package, built from the player's own game files with Legendary
// Explorer's library (GPL-3.0). Each verb is one pass of the skycar lab (2026-11-17 to 11-27, local-tools\lair-skycar-source);
// the README lists the passes in the order that built the installed package. Everything it reads or writes is the player's game
// data: it stays local, never committed or shipped.
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Runtime.Loader;
using LegendaryExplorerCore;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.BinaryConverters;

if (args.Length < 2)
{
    Console.Error.WriteLine("mevr-skycar <verb> <package.pcc> ...   (tools/cockpit/skycar/README.md lists the verbs)");
    Console.Error.WriteLine("  Legendary Explorer: --lex-dir is not taken; MEVR_LEX_DIR, else the build's path. Oodle: MEVR_GAME_ROOT.");
    return 2;
}
// A development build finds Legendary Explorer in its own folder (SkycarPackage.csproj's LexDir), or MEVR_LEX_DIR.
string? lex = Environment.GetEnvironmentVariable("MEVR_LEX_DIR")
    ?? (File.Exists(Path.Combine(AppContext.BaseDirectory, "LegendaryExplorerCore.dll")) ? AppContext.BaseDirectory : null)
    ?? typeof(SkycarMarker).Assembly.GetCustomAttributes<AssemblyMetadataAttribute>().FirstOrDefault(a => a.Key == "LexDir")?.Value;
if (lex == null || !File.Exists(Path.Combine(lex, "LegendaryExplorerCore.dll")))
{
    Console.Error.WriteLine($"No LegendaryExplorerCore.dll in '{lex}': set MEVR_LEX_DIR.");
    return 2;
}
lex = Path.GetFullPath(lex);
AssemblyLoadContext.Default.Resolving += (context, name) =>
{
    string file = Path.Combine(lex, name.Name + ".dll");
    return File.Exists(file) ? context.LoadFromAssemblyPath(file) : null;
};
AssemblyLoadContext.Default.ResolvingUnmanagedDll += (_, name) => {
    foreach (string dir in new[] { lex, Path.Combine(lex,"runtimes","win-x64","native") })
        foreach (string filename in new[] { name, name + ".dll" })
            if (File.Exists(Path.Combine(dir, filename))) return NativeLibrary.Load(Path.Combine(dir, filename));
    return IntPtr.Zero;
};
return Run(args);
[MethodImpl(MethodImplOptions.NoInlining)]
static int Run(string[] args)
{
    // Oodle (the games' package compression, RAD's: never shipped) from the player's own ME2 folder, as tools/rig's Lex.Init.
    string? gameRoot = Environment.GetEnvironmentVariable("MEVR_GAME_ROOT");
    if (gameRoot != null)
    {
        string oodle = Path.Combine(gameRoot, "Game", "ME2", "Binaries", "Win64", "oo2core_8_win64.dll");
        if (File.Exists(oodle)) LegendaryExplorerCore.Compression.OodleHelper.LoadOodleDll(oodle);
    }
    LegendaryExplorerCoreLib.InitLib(TaskScheduler.Default, null, null, [MEGame.LE2]);
    if (args[0] == "api")
    {
        var requested = args.Skip(1).ToHashSet();
        foreach (var t in typeof(SkeletalMesh).Assembly.GetTypes().Where(t => requested.Contains(t.Name)))
        {
            Console.WriteLine(t.FullName);
            foreach (var m in t.GetMembers(System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.Static | System.Reflection.BindingFlags.DeclaredOnly))
                Console.WriteLine("  "+m);
        }
        return 0;
    }
    if (args[0] is "passenger-encode" or "passenger-decode")
        return PassengerRecipe.Run(gameRoot ?? throw new InvalidOperationException("Set MEVR_GAME_ROOT."), args[1], args[2], args[0] == "passenger-encode");
    if (args[0] == "toc") return TaxiToc.Update(args[1],args[2],args[3]);
    if (args[0] == "compare") return Compare.Run(args[1], args[2]);
    if (args[0] == "texture-mips") { using var textured = MEPackageHandler.OpenMEPackage(args[1], forceLoadFromDisk: true); return InteriorMaterials.Mips(textured, args[2]); }
    if (args[0] == "material-graph") { using var graphed = MEPackageHandler.OpenMEPackage(args[1], forceLoadFromDisk: true); return InteriorMaterials.Graph(graphed, args[2]); }
    if (args[0] == "interior-probe") { using var probed = MEPackageHandler.OpenMEPackage(args[1], forceLoadFromDisk: true); return InteriorMaterials.Probe(probed); }
    if (args[0] == "hide-list") return HideList.Run(args[1], args[2], args.ElementAtOrDefault(3), args.ElementAtOrDefault(4), args.ElementAtOrDefault(5), args.ElementAtOrDefault(6), args.ElementAtOrDefault(7));
    if (args[0] == "leak-check") return LeakCheck.Run(args[1], args[2], args[3], args.ElementAtOrDefault(4));
    if (args[0] == "parts-build") return PartsPackage.Build(args[1], args[2], args[3], args[4],
        args.Length > 6 && args[5] == "--restyle" ? args[6] : null);
    if (args[0] == "restyle-list") return Restyle.List(args[1], args[2], args[3], args[4], args.ElementAtOrDefault(5));
    using var p = MEPackageHandler.OpenMEPackage(args[1], forceLoadFromDisk:true);
    if (args[0] == "seat-bones")
    {
        var mesh = ObjectBinary.From<SkeletalMesh>(p.GetUExport(int.Parse(args[2])));
        foreach (var bone in mesh.RefSkeleton.Take(12))
            Console.WriteLine($"{bone.Name} {bone.Position}");
        return 0;
    }
    if (args[0] == "party-slots")
    {
        var members = p.FindExport("Default__BioSFHandler_PartySelection")?.GetProperty<ArrayProperty<StructProperty>>("lstMemberInfo");
        if (members == null) return 1;
        for (int i=0; i<members.Count; ++i)
            Console.WriteLine($"{i} {members[i].GetProp<NameProperty>("Tag")?.Value.Name}");
        return 0;
    }
    if (args[0] == "interior-build") return InteriorMaterials.Build(p, args[1], args[2], args[3], args.Skip(4));
    if (args[0] == "passenger-build") return PassengerPatch.Build(p,args[1],args[2],args[3],args[4],args.ElementAtOrDefault(5));
    if (args[0] == "passenger-body-build") return PassengerPatch.Build(p,args[1],args[2],args[3],args[4],args.ElementAtOrDefault(5),includeMenu:false);
    if (args[0] == "passenger-chassis-build") return PassengerPatch.Build(p,args[1],args[2],args[3],args[4],
        args.ElementAtOrDefault(5),includeMenu:false,alignToChassis:true);
    if (args[0] == "passenger-export") return PassengerExport.Run(p,args[2],args[3]);
    if (args[0] == "rear-seat-clip") return PassengerExport.Run(p, args[2], args[3], 133);
    if (args[0] == "carcontrol-build") return CinematicCarControl.Build(p, args[1], args[2], args[3], args[4]);
    if (args[0] == "carcontrol-inspect-colour") return CarControlColour.Inspect(p, args[2]);
    if (args[0] == "carcontrol-amber-build") return CarControlColour.Build(p, args[1], args[2], args[3]);
    if (args[0] == "hub-probe") return SteeringHubPatch.Probe(p, args[2]);
    if (args[0] == "hub-build") return SteeringHubPatch.Build(p, args[1], args[2], args[3]);
    if (args[0] == "rear-seat-build") return RearSquadmate.Build(p, args[1], args[2], args[3], args[4]);
    if (args[0] == "liara-cue-build") return LiaraCuePriority.Build(p, args[1], args[2], args[3], args[4]);
    if (args[0] == "liara-face-build") return LiaraCuePriority.Build(p, args[1], args[2], args[3], args[4], lipSync: true);
    if (args[0] == "liara-face-native-build") return LiaraCuePriority.Build(p, args[1], args[2], args[3], args[4], lipSync: true, nativeFaceFx: true);
    if (args[0] == "liara-face-bake") return LiaraFacialAnimation.Build(p, args[1], args[2], args[3]);
    if (args[0] == "liara-crash-clips")
    {
        var skin = ObjectBinary.From<SkeletalMesh>(p.GetUExport(22147));
        foreach (var id in args.Skip(3).Select(int.Parse))
        {
            var clip = p.GetUExport(id);
            if (clip.ClassName != "AnimSequence" || !clip.ObjectName.Instanced.StartsWith("Liara_EXP_Part01_CarCrashPt1_"))
                throw new InvalidDataException($"Expected a Liara crash animation at {id}.");
            var anim = ObjectBinary.From<AnimSequence>(clip);
            GLTF.ExportAnimSequenceToGltf(anim, skin.RefSkeleton, Path.Combine(args[2], $"{clip.ObjectName.Instanced}.glb"));
        }
        return 0;
    }
    if (args[0] == "build") return TaxiPatch.Build(p,args[1],args[2],args[3]);
    if (args[0] == "attach-build") return TaxiPatch.Build(p,args[1],args[2],args[3],attachCabin:true);
    if (args[0] == "stock-material-build") return TaxiPatch.Build(p,args[1],args[2],args[3],stockFinishes:true);
    if (args[0] == "clear-glazing") return TaxiPatch.ClearGlazing(p,args[2]);
    if (args[0] == "floor-build") return FloorPatch.Build(p, args[1], args[2], args[3], args[4]);
    if (args[0] == "texture-export" && !int.TryParse(args[2], out _))
    {
        // By object name: texture-export <pcc> <name> <out.png> <ME2 folder>
        LegendaryExplorerCore.GameFilesystem.LE2Directory.DefaultGamePath = args[4];
        var named = p.Exports.First(e => e.ClassName == "Texture2D" && e.ObjectName.Instanced == args[2]);
        return new LegendaryExplorerCore.Unreal.Classes.Texture2D(named).ExportToPNG(args[3]) ? 0 : 1;
    }
    if (args[0] == "texture-export")
    {
        LegendaryExplorerCore.GameFilesystem.LE2Directory.DefaultGamePath = args[4];
        var tex = new LegendaryExplorerCore.Unreal.Classes.Texture2D(p.GetUExport(int.Parse(args[2])));
        return tex.ExportToPNG(args[3]) ? 0 : 1;
    }
    // exports <pcc> <class> [name filter]: a package's exports of one class (e.g. Class), by full path.
    if (args[0] == "exports")
    {
        using var package = MEPackageHandler.OpenMEPackage(args[1], forceLoadFromDisk: true);
        foreach (var e in package.Exports.Where(e => e.ClassName == args[2] && (args.Length < 4 || e.InstancedFullPath.Contains(args[3], StringComparison.OrdinalIgnoreCase))))
            Console.WriteLine($"#{e.UIndex} {e.InstancedFullPath}{(e.ClassName == "Class" ? $" : {e.SuperClassName}" : "")}");
        return 0;
    }
    // props <pcc> <uindex>: an export's properties (a material's TwoSided, a mesh's materials).
    if (args[0] == "props")
    {
        using var package = MEPackageHandler.OpenMEPackage(args[1], forceLoadFromDisk: true);
        foreach (var prop in package.GetUExport(int.Parse(args[2])).GetProperties()) Console.WriteLine($"{prop.Name.Name}: {prop}");
        return 0;
    }
    // mesh-sections <pcc> <export path>: a skeletal mesh's LOD 0 sections (material, triangles) and its vertex count.
    if (args[0] == "mesh-sections")
    {
        using var package = MEPackageHandler.OpenMEPackage(args[1], forceLoadFromDisk: true);
        var export = package.FindExport(args[2]) ?? throw new InvalidDataException($"no {args[2]}");
        var mesh = ObjectBinary.From<SkeletalMesh>(export);
        var lod = mesh.LODModels[0];
        Console.WriteLine($"{export.InstancedFullPath} #{export.UIndex}: {lod.NumVertices} vertices, {lod.IndexBuffer.Length / 3} triangles, {lod.Sections.Length} sections, {mesh.RefSkeleton.Length} bones");
        Console.WriteLine($"  origin {mesh.Origin}, rot origin {mesh.RotOrigin.Pitch},{mesh.RotOrigin.Yaw},{mesh.RotOrigin.Roll}, bounds {mesh.Bounds.Origin} extent {mesh.Bounds.BoxExtent}");
        foreach (var prop in export.GetProperties().Where(q => q.Name.Name is "Origin" or "RotOrigin" or "Materials" or "bHasVertexColors"))
            Console.WriteLine($"  property {prop.Name.Name}: {(prop is LegendaryExplorerCore.Unreal.StructProperty sp ? string.Join(", ", sp.Properties.Select(x => $"{x.Name.Name}={(x is LegendaryExplorerCore.Unreal.FloatProperty f ? f.Value.ToString() : x is LegendaryExplorerCore.Unreal.IntProperty i ? i.Value.ToString() : x.ToString())}")) : prop.ToString())}");
        foreach (var s in lod.Sections)
        {
            int m = mesh.Materials[s.MaterialIndex];
            Console.WriteLine($"  section material {s.MaterialIndex} {(m == 0 ? "none" : package.GetEntry(m).InstancedFullPath)}: {s.NumTriangles} triangles from {s.BaseIndex}");
        }
        return 0;
    }
    // mesh-fit <built pcc> <built export> <stock pcc> <stock export> [section]: where the stock mesh's vertices sit in the built
    // mesh (scale per axis, then offset, from the bounding boxes of the built mesh's section (default 0) and the stock mesh,
    // refined by nearest vertices), and both skeletons' bones with their component-space reference positions.
    if (args[0] == "mesh-fit")
    {
        using var builtPackage = MEPackageHandler.OpenMEPackage(args[1], forceLoadFromDisk: true);
        using var stockPackage = MEPackageHandler.OpenMEPackage(args[3], forceLoadFromDisk: true);
        var built = ObjectBinary.From<SkeletalMesh>(builtPackage.FindExport(args[2]) ?? throw new InvalidDataException(args[2]));
        var stock = ObjectBinary.From<SkeletalMesh>(stockPackage.FindExport(args[4]) ?? throw new InvalidDataException(args[4]));
        int sectionIndex = args.Length > 5 ? int.Parse(args[5]) : 0;
        static System.Numerics.Vector3[] Positions(SkeletalMesh m) => m.LODModels[0].VertexBufferGPUSkin.VertexData.Select(v => v.Position).ToArray();
        static IEnumerable<int> SectionVertices(SkeletalMesh m, int section)
        {
            var lod = m.LODModels[0];
            var s = lod.Sections[section];
            for (int i = 0; i < s.NumTriangles * 3; ++i) yield return lod.IndexBuffer[s.BaseIndex + i];
        }
        static (System.Numerics.Vector3 Min, System.Numerics.Vector3 Max) Box(IEnumerable<System.Numerics.Vector3> points)
        {
            var min = new System.Numerics.Vector3(float.MaxValue); var max = new System.Numerics.Vector3(float.MinValue);
            foreach (var p in points) { min = System.Numerics.Vector3.Min(min, p); max = System.Numerics.Vector3.Max(max, p); }
            return (min, max);
        }
        var bp = Positions(built); var sp = Positions(stock);
        // A turn about Z by half a circle (the lab's cabin faces the other way): stock (x, y) taken as (-x, -y).
        if (args.Length > 6 && args[6] == "yaw180") sp = sp.Select(v => new System.Numerics.Vector3(-v.X, -v.Y, v.Z)).ToArray();
        var sectionPoints = SectionVertices(built, sectionIndex).Distinct().Select(i => bp[i]).ToArray();
        var bBox = Box(sectionPoints); var sBox = Box(sp);
        var scale = (bBox.Max - bBox.Min) / (sBox.Max - sBox.Min);
        var offset = (bBox.Max + bBox.Min) / 2 - scale * (sBox.Max + sBox.Min) / 2;
        Console.WriteLine($"box: built section {sectionIndex} {bBox.Min} .. {bBox.Max}; stock {sBox.Min} .. {sBox.Max}");
        Console.WriteLine($"box fit: scale {scale}, offset {offset}");
        if (args.Length > 7)
        {
            // A given offset at scale 1: "x,y,z" in units.
            var given = args[7].Split(',').Select(v => float.Parse(v, System.Globalization.CultureInfo.InvariantCulture)).ToArray();
            scale = System.Numerics.Vector3.One; offset = new System.Numerics.Vector3(given[0], given[1], given[2]);
            Console.WriteLine($"given: scale 1, offset {offset}");
        }
        // Refine: the mean of (nearest built vertex - mapped stock vertex) over stock vertices that land within 2 units.
        for (int pass = 0; pass < 3; ++pass)
        {
            var sum = System.Numerics.Vector3.Zero; int n = 0; double err = 0; int exact = 0;
            for (int i = 0; i < sp.Length; i += 3)
            {
                var q = scale * sp[i] + offset;
                float best = float.MaxValue; var at = q;
                foreach (var b in bp) { float d = System.Numerics.Vector3.DistanceSquared(b, q); if (d < best) { best = d; at = b; } }
                if (best < 4f) { sum += at - q; n++; err += Math.Sqrt(best); if (best < 1e-2f) exact++; }
            }
            if (n == 0) { Console.WriteLine("refine: no stock vertex within 2 units"); break; }
            offset += sum / n;
            Console.WriteLine($"refine {pass}: {n} of {(sp.Length + 2) / 3} matched, mean distance {err / n:F4}, exact {exact}; offset {offset}");
        }
        foreach (var (name, m) in new[] { ("built", built), ("stock", stock) })
        {
            Console.WriteLine($"{name} bones:");
            var world = new System.Numerics.Matrix4x4[m.RefSkeleton.Length];
            for (int i = 0; i < m.RefSkeleton.Length; ++i)
            {
                var bone = m.RefSkeleton[i];
                var local = System.Numerics.Matrix4x4.CreateFromQuaternion(bone.Orientation) * System.Numerics.Matrix4x4.CreateTranslation(bone.Position);
                world[i] = i == 0 ? local : local * world[bone.ParentIndex];
                if (i < 16 || bone.Name.Name.Contains("Chassis", StringComparison.OrdinalIgnoreCase))
                    Console.WriteLine($"  {i} {bone.Name.Instanced} parent {bone.ParentIndex}: local {bone.Position} q {bone.Orientation}; component {world[i].Translation}");
            }
        }
        return 0;
    }
    if (args[0] == "mesh-export")
    {
        var export = p.GetUExport(int.Parse(args[2]));
        var skin = ObjectBinary.From<SkeletalMesh>(export);
        Console.WriteLine($"Bounds: {skin.Bounds.Origin} {skin.Bounds.BoxExtent}");
        Console.WriteLine("Materials: "+string.Join("; ",skin.Materials.Select(index => $"{index} {p.GetEntry(index)?.InstancedFullPath}")));
        GLTF.ExportMeshToGltf(export,args[3],GLTF.MaterialExportLevel.NameOnly);
        return 0;
    }
    if (args[0] == "glass-info")
    {
        foreach (var e in p.Exports.Where(e => e.ObjectName.Instanced == "CIN_VEH_FlyingCar_World" && e.ClassName == "SkeletalMesh"))
            foreach (var id in ObjectBinary.From<SkeletalMesh>(e).Materials)
                Console.WriteLine($"slot {id} {p.GetEntry(id).InstancedFullPath}");
        foreach(var id in args.Skip(2).Select(int.Parse))
        {
            var m=p.GetUExport(id);
            Console.WriteLine($"{id} parent {p.GetEntry(m.GetProperty<ObjectProperty>("Parent").Value).InstancedFullPath}");
            foreach(var v in m.GetProperty<ArrayProperty<StructProperty>>("ScalarParameterValues") ?? new ArrayProperty<StructProperty>("empty"))
                Console.WriteLine($"{v.GetProp<NameProperty>("ParameterName").Value} = {v.GetProp<FloatProperty>("ParameterValue").Value}");
        }
        return 0;
    }
    if (args[0] == "anim-motion")
    {
        foreach (int index in args.Skip(2).Select(int.Parse))
        {
            var anim = ObjectBinary.From<AnimSequence>(p.GetUExport(index));
            anim.DecompressAnimationData();
            Console.WriteLine($"{index} {anim.Name} {anim.NumFrames} frames {anim.SequenceLength:F3} seconds");
            for (int i = 0; i < anim.Bones.Count; i++)
            {
                var bone = anim.Bones[i];
                if (!System.Text.RegularExpressions.Regex.IsMatch(bone,"root|pelvis|spine|forearm|upperarm|hand|wrist|head",System.Text.RegularExpressions.RegexOptions.IgnoreCase) ||
                    System.Text.RegularExpressions.Regex.IsMatch(bone,"finger|thumb|index|attach|ik|helper|socket|target|twist",System.Text.RegularExpressions.RegexOptions.IgnoreCase)) continue;
                var track = anim.RawAnimationData[i];
                float Delta(System.Numerics.Quaternion q) =>
                    2f * MathF.Acos(Math.Clamp(MathF.Abs(System.Numerics.Quaternion.Dot(System.Numerics.Quaternion.Normalize(track.Rotations[0]),System.Numerics.Quaternion.Normalize(q))),0f,1f)) * 180f/MathF.PI;
                float maxRotation = track.Rotations.Count > 0 ? track.Rotations.Max(Delta) : 0;
                float seamRotation = track.Rotations.Count > 0 ? Delta(track.Rotations[^1]) : 0;
                float maxPosition = track.Positions.Count > 0 ? track.Positions.Max(q => System.Numerics.Vector3.Distance(track.Positions[0],q)) : 0;
                float seamPosition = track.Positions.Count > 0 ? System.Numerics.Vector3.Distance(track.Positions[0],track.Positions[^1]) : 0;
                Console.WriteLine($"  {bone,-20} pos max {maxPosition,6:F2} cm seam {seamPosition,6:F2}; rot max {maxRotation,6:F2} deg seam {seamRotation,6:F2}");
            }
        }
        return 0;
    }
    var filters = args.Skip(2).ToArray();
    foreach (IEntry entry in p.Imports.Cast<IEntry>().Concat(p.Exports).Where(e =>
        filters.Any(f => f.StartsWith('#') ? f[1..] == e.UIndex.ToString() : e.InstancedFullPath.Contains(f, StringComparison.OrdinalIgnoreCase) || e.ClassName.Equals(f,StringComparison.OrdinalIgnoreCase))))
    {
        Console.WriteLine($"{entry.UIndex} {entry.ClassName} {entry.InstancedFullPath}");
        if (args[0] != "props" || entry is not ExportEntry e) continue;
        Console.WriteLine($"  Archetype {e.Archetype?.InstancedFullPath} Class {e.Class?.InstancedFullPath}");
        Console.WriteLine($"  Object flags {e.ObjectFlags}; export flags {e.ExportFlags}");
        Print(e.GetProperties(), 2);
        if (e.ClassName == "SkeletalMesh")
        {
            var mesh = ObjectBinary.From<SkeletalMesh>(e);
            Console.WriteLine($"  Origin {mesh.Origin} Rotation {mesh.RotOrigin}");
            foreach (var bone in mesh.RefSkeleton)
                Console.WriteLine($"  Bone {bone.Name} Parent {bone.ParentIndex} Position {bone.Position} Orientation {bone.Orientation}");
        }
    }
    return 0;

    void Print(PropertyCollection items, int indent)
    {
        foreach (var property in items)
        {
            string format = property switch
            {
                ObjectProperty q => $"{q.Value} {p.GetEntry(q.Value)?.InstancedFullPath}",
                NameProperty q => q.Value.Instanced,
                StrProperty q => q.Value,
                FloatProperty q => q.Value.ToString("R"),
                IntProperty q => q.Value.ToString(),
                BoolProperty q => q.Value.ToString(),
                EnumProperty q => q.Value.Instanced,
                ArrayProperty<ObjectProperty> q => string.Join(", ", q.Select(v => $"{v.Value} {p.GetEntry(v.Value)?.InstancedFullPath}")),
                _ => property.PropType.ToString(),
            };
            Console.WriteLine(new string(' ',indent)+$"{property.Name.Instanced} = {format}");
            if (property is StructProperty s) Print(s.Properties,indent+2);
            if (property is ArrayProperty<StructProperty> structs)
                foreach (var item in structs) Print(item.Properties,indent+2);
        }
    }
}








internal sealed class SkycarMarker { }
