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
    if (args[0] == "toc") return TaxiToc.Update(args[1],args[2],args[3]);
    if (args[0] == "compare") return Compare.Run(args[1], args[2]);
    using var p = MEPackageHandler.OpenMEPackage(args[1], forceLoadFromDisk:true);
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
    if (args[0] == "texture-export")
    {
        LegendaryExplorerCore.GameFilesystem.LE2Directory.DefaultGamePath = args[4];
        var tex = new LegendaryExplorerCore.Unreal.Classes.Texture2D(p.GetUExport(int.Parse(args[2])));
        return tex.ExportToPNG(args[3]) ? 0 : 1;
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
