// SPDX-License-Identifier: MIT
// The conversations' people's skeletons (research/103 section 10, lane CENSUS2, 2026-11-30): which skeleton each placed person's
// body mesh has, so the continuity census (tools/pose-census.py) composes the pelvis the way the engine does for that rig, and
// knows where it can't. `conversation-scan <BioGame> <out.jsonl> --rig-census --game LE1|LE2|LE3 [--only <file text>] [--threads n]`
// writes:
//   rigpawn      each placed person (a level's pawn or stunt actor): its tag, class and package, and its body mesh: the instance's
//                Mesh component's SkeletalMesh, else that component's archetype's, else the class default object's (`via`)
//   rigmesh      each body mesh named: its bone count, its chain from the root bone to the bone named Pelvis (each link's name,
//                parent and reference-pose translation and rotation), whether it has God, Root and Pelvis (engine/ScenePose's
//                root lock and the measure find "pelvis" by name: a mesh without one gets neither)
//   rigdefaults  the class defaults of BioAnimSetData and AnimSet (bAnimRotationOnly: a set that doesn't serialize the flag has the
//                class default's; with it, each bone's translation is the mesh's reference pose but the root track's and the set's
//                UseTranslationBoneNames')
//   summary      counts
// Reads only; everything it writes is game data (names, numbers): keep it out of the repository (scratch/).
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.BinaryConverters;

namespace Mevr.ConversationScan;

internal static class RigCensus
{
    static readonly JsonSerializerOptions Json = new() { NumberHandling = System.Text.Json.Serialization.JsonNumberHandling.AllowNamedFloatingPointLiterals };

    static List<string> Folders(string root)
    {
        var folders = new List<string>();
        if (Directory.Exists(Path.Combine(root, "CookedPCConsole")))
        {
            folders.Add(Path.Combine(root, "CookedPCConsole"));
            string dlc = Path.Combine(root, "DLC");
            if (Directory.Exists(dlc))
                folders.AddRange(Directory.GetDirectories(dlc).Select(d => Path.Combine(d, "CookedPCConsole")).Where(Directory.Exists).OrderBy(d => d));
        }
        else
        {
            folders.Add(root);
        }
        return folders;
    }

    // The packages that place people: no localisation, sound or texture packages.
    static bool Placing(string file)
    {
        string upper = Path.GetFileNameWithoutExtension(file).ToUpperInvariant();
        return !(upper.Contains("_LOC_") || upper.EndsWith("_SND") || upper.StartsWith("TEXTURES") || upper.EndsWith("_T") || upper.StartsWith("STARTUP_"));
    }

    static PropertyCollection Props(ExportEntry e)
    {
        try { return e.GetProperties(); } catch { return null; }
    }

    static bool Person(ExportEntry e) => (e.ClassName.Contains("Pawn", StringComparison.OrdinalIgnoreCase)
        || e.ClassName.Contains("StuntActor", StringComparison.OrdinalIgnoreCase)) && !e.IsDefaultObject && e.Parent?.ClassName == "Level";

    static double R(double v, int digits = 2) => Math.Round(v, digits);

    // A component's SkeletalMesh, following its archetypes inside the package; the last entry seen when it leaves the package.
    static (string mesh, string via, IEntry left) MeshOfComponent(IMEPackage pcc, IEntry comp, string first)
    {
        string via = first;
        for (int depth = 0; comp != null && depth < 6; ++depth)
        {
            if (comp is not ExportEntry ce) return (null, via, comp);
            if (Props(ce)?.GetProp<ObjectProperty>("SkeletalMesh") is { } sm && sm.Value != 0)
                return (pcc.GetEntry(sm.Value)?.InstancedFullPath, via, null);
            comp = ce.Archetype;
            via = "archetype";
        }
        return (null, via, comp);
    }

    public static int Run(string root, string outPath, string only, int threads)
    {
        InspectionContext.Initialize();
        try { Process.GetCurrentProcess().PriorityClass = ProcessPriorityClass.BelowNormal; } catch { }
        var started = Stopwatch.StartNew();
        var every = Folders(root).SelectMany(f => Directory.GetFiles(f, "*.pcc").OrderBy(x => x)).ToList();
        var placing = every.Where(Placing).Where(f => only == null || Path.GetFileName(f).Contains(only, StringComparison.OrdinalIgnoreCase)).ToList();
        // Where each SkeletalMesh and each default object is exported (the tables only).
        var meshAt = new ConcurrentDictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        var defaultAt = new ConcurrentDictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        Parallel.ForEach(every, new ParallelOptions { MaxDegreeOfParallelism = Math.Max(1, threads) }, file =>
        {
            try
            {
                using IMEPackage p = MEPackageHandler.UnsafePartialLoad(file, e => false);
                foreach (ExportEntry e in p.Exports)
                {
                    if (e.ClassName == "SkeletalMesh") meshAt.TryAdd(e.InstancedFullPath, file);
                    else if (e.IsDefaultObject || e.ObjectName.Instanced.StartsWith("Default__", StringComparison.Ordinal)) defaultAt.TryAdd(e.InstancedFullPath, file);
                }
            }
            catch (Exception ex) { Console.Error.WriteLine($"{Path.GetFileName(file)}: index: {ex.Message}"); }
        });
        Console.Error.WriteLine($"index: {meshAt.Count} skeletal meshes, {defaultAt.Count} default objects in {every.Count} packages, {started.Elapsed.TotalSeconds:0.0} s");

        var output = new ConcurrentBag<string>();
        var pawns = new ConcurrentBag<Dictionary<string, object>>();
        int failed = 0;
        Parallel.ForEach(placing, new ParallelOptions { MaxDegreeOfParallelism = Math.Max(1, threads) }, file =>
        {
            try
            {
                using IMEPackage pcc = MEPackageHandler.UnsafePartialLoad(file, e => e.ClassName.Contains("Pawn", StringComparison.OrdinalIgnoreCase)
                    || e.ClassName.Contains("StuntActor", StringComparison.OrdinalIgnoreCase) || e.ClassName.Contains("MeshComponent", StringComparison.OrdinalIgnoreCase)
                    || e.IsDefaultObject);
                foreach (ExportEntry pawn in pcc.Exports.Where(Person))
                {
                    PropertyCollection props = Props(pawn);
                    if (props == null) continue;
                    var compRef = props.GetProp<ObjectProperty>("Mesh") ?? props.GetProp<ObjectProperty>("SkeletalMeshComponent") ?? props.GetProp<ObjectProperty>("SkeletalMesh");
                    IEntry comp = compRef != null && compRef.Value != 0 ? pcc.GetEntry(compRef.Value) : null;
                    var (mesh, via, left) = MeshOfComponent(pcc, comp, "instance");
                    if (mesh == null && left == null && pawn.Archetype is ExportEntry arch && Props(arch)?.GetProp<ObjectProperty>("Mesh") is { } am && am.Value != 0)
                        (mesh, via, left) = MeshOfComponent(pcc, pcc.GetEntry(am.Value), "pawn archetype");
                    var rec = new Dictionary<string, object>
                    {
                        ["kind"] = "rigpawn", ["package"] = Path.GetFileNameWithoutExtension(file), ["name"] = pawn.InstancedFullPath,
                        ["class"] = pawn.ClassName, ["tag"] = props.GetProp<NameProperty>("Tag")?.Value.Instanced,
                        ["mesh"] = mesh, ["via"] = mesh != null ? via : null,
                        ["left"] = mesh == null ? left?.InstancedFullPath : null,
                        ["defaultOf"] = mesh == null ? (pawn.Class as IEntry)?.InstancedFullPath : null,
                        ["game"] = Program.GameName,
                    };
                    pawns.Add(rec);
                }
            }
            catch (Exception ex)
            {
                Interlocked.Increment(ref failed);
                Console.Error.WriteLine($"{Path.GetFileName(file)}: {ex.GetType().Name}: {ex.Message}");
            }
        });
        // The pawns whose mesh is the class default's (an import of Default__<Class>.<component>, or none): read from the package that
        // exports the default object.
        var defaultMesh = new ConcurrentDictionary<string, (string mesh, string via)>(StringComparer.OrdinalIgnoreCase);
        var wantDefaults = pawns.Where(p => p["mesh"] == null).Select(p => (p["left"] as string) ?? (p["class"] as string)).Where(s => s != null).Distinct(StringComparer.OrdinalIgnoreCase).ToList();
        Parallel.ForEach(wantDefaults, new ParallelOptions { MaxDegreeOfParallelism = Math.Max(1, threads) }, want =>
        {
            // `want` is a component's path (Default__X.Comp) or a class name (its Default__<class> object's Mesh).
            string owner = want.Contains("Default__") ? want.Substring(0, want.IndexOf('.', want.IndexOf("Default__", StringComparison.Ordinal)) is int i && i > 0 ? i : want.Length)
                : null;
            string file = null;
            if (owner != null) defaultAt.TryGetValue(owner, out file);
            else file = defaultAt.Where(kv => kv.Key.EndsWith(".Default__" + want, StringComparison.OrdinalIgnoreCase) || kv.Key.Equals("Default__" + want, StringComparison.OrdinalIgnoreCase))
                .Select(kv => kv.Value).FirstOrDefault();
            if (file == null) return;
            try
            {
                using IMEPackage pcc = MEPackageHandler.UnsafePartialLoad(file, e => e.IsDefaultObject || e.ClassName.Contains("MeshComponent", StringComparison.OrdinalIgnoreCase)
                    || e.InstancedFullPath.Contains("Default__", StringComparison.Ordinal));
                IEntry start = owner != null ? pcc.Exports.FirstOrDefault(e => e.InstancedFullPath.Equals(want, StringComparison.OrdinalIgnoreCase)) : null;
                if (start == null)
                {
                    ExportEntry def = pcc.Exports.FirstOrDefault(e => e.IsDefaultObject && (e.ObjectName.Instanced.Equals("Default__" + (owner == null ? want : owner.Split('.').Last().Replace("Default__", "")), StringComparison.OrdinalIgnoreCase)));
                    if (def != null && Props(def)?.GetProp<ObjectProperty>("Mesh") is { } m && m.Value != 0) start = pcc.GetEntry(m.Value);
                }
                var (mesh, _, _) = MeshOfComponent(pcc, start, "class default");
                if (mesh != null) defaultMesh[want] = (mesh, "class default");
            }
            catch (Exception ex) { Console.Error.WriteLine($"{Path.GetFileName(file)}: default {want}: {ex.Message}"); }
        });
        foreach (var p in pawns)
        {
            if (p["mesh"] == null && defaultMesh.TryGetValue((p["left"] as string) ?? (p["class"] as string) ?? "", out var d))
            {
                p["mesh"] = d.mesh;
                p["via"] = d.via;
            }
            output.Add(JsonSerializer.Serialize(p, Json));
        }
        // Each mesh's skeleton.
        var meshes = pawns.Select(p => p["mesh"] as string).Where(m => m != null).Distinct(StringComparer.OrdinalIgnoreCase).ToList();
        int meshesRead = 0;
        var byFile = meshes.GroupBy(m => meshAt.TryGetValue(m, out string f) ? f : "").ToList();
        foreach (var m in byFile.Where(g => g.Key == "").SelectMany(g => g))
            output.Add(JsonSerializer.Serialize(new Dictionary<string, object> { ["kind"] = "rigmesh", ["mesh"] = m, ["found"] = false, ["game"] = Program.GameName }, Json));
        Parallel.ForEach(byFile.Where(g => g.Key != ""), new ParallelOptions { MaxDegreeOfParallelism = Math.Max(1, threads) }, group =>
        {
            try
            {
                var want = new HashSet<string>(group, StringComparer.OrdinalIgnoreCase);
                using IMEPackage pcc = MEPackageHandler.UnsafePartialLoad(group.Key, e => e.ClassName == "SkeletalMesh" && want.Contains(e.InstancedFullPath));
                foreach (ExportEntry e in pcc.Exports.Where(e => e.ClassName == "SkeletalMesh" && want.Contains(e.InstancedFullPath)))
                {
                    if (MeshRecord(e) is { } rec)
                    {
                        output.Add(JsonSerializer.Serialize(rec, Json));
                        Interlocked.Increment(ref meshesRead);
                    }
                }
            }
            catch (Exception ex) { Console.Error.WriteLine($"{Path.GetFileName(group.Key)}: meshes: {ex.GetType().Name}: {ex.Message}"); }
        });
        // The animation sets' class defaults.
        var defaults = new Dictionary<string, object> { ["kind"] = "rigdefaults", ["game"] = Program.GameName };
        foreach (string cls in new[] { "BioAnimSetData", "AnimSet" })
        {
            foreach (var kv in defaultAt.Where(kv => kv.Key.EndsWith("Default__" + cls, StringComparison.OrdinalIgnoreCase)).Take(1))
            {
                try
                {
                    using IMEPackage pcc = MEPackageHandler.UnsafePartialLoad(kv.Value, e => e.IsDefaultObject);
                    ExportEntry def = pcc.Exports.FirstOrDefault(e => e.InstancedFullPath.Equals(kv.Key, StringComparison.OrdinalIgnoreCase));
                    if (def != null && Props(def) is { } dp)
                        defaults[cls] = new Dictionary<string, object> { ["package"] = Path.GetFileNameWithoutExtension(kv.Value),
                            ["bAnimRotationOnly"] = dp.GetProp<BoolProperty>("bAnimRotationOnly")?.Value };
                }
                catch (Exception ex) { Console.Error.WriteLine($"default {cls}: {ex.Message}"); }
            }
        }
        output.Add(JsonSerializer.Serialize(defaults, Json));
        using (var writer = new StreamWriter(outPath))
        {
            foreach (string l in output) writer.WriteLine(l);
            writer.WriteLine(JsonSerializer.Serialize(new Dictionary<string, object>
            {
                ["kind"] = "summary", ["game"] = Program.GameName, ["packages"] = placing.Count, ["failed"] = failed, ["pawns"] = pawns.Count,
                ["pawnsWithMesh"] = pawns.Count(p => p["mesh"] != null), ["meshes"] = meshes.Count, ["meshesRead"] = meshesRead,
                ["via"] = pawns.GroupBy(p => (p["via"] as string) ?? "none").ToDictionary(g => g.Key, g => g.Count()),
                ["seconds"] = R(started.Elapsed.TotalSeconds, 1),
            }, Json));
        }
        Console.WriteLine($"{placing.Count} packages ({failed} failed): {pawns.Count} people, {pawns.Count(p => p["mesh"] != null)} with a body mesh; {meshes.Count} meshes, {meshesRead} read in {started.Elapsed.TotalSeconds:0} s -> {outPath}");
        return pawns.Count == 0 ? 1 : 0;
    }

    static Dictionary<string, object> MeshRecord(ExportEntry e)
    {
        SkeletalMesh bin;
        try { bin = ObjectBinary.From<SkeletalMesh>(e); }
        catch (Exception) { return null; }
        var bones = bin?.RefSkeleton;
        if (bones == null || bones.Length == 0) return null;
        string Name(int i) => bones[i].Name.Instanced;
        int Find(string n)
        {
            for (int i = 0; i < bones.Length; ++i) if (string.Equals(Name(i), n, StringComparison.OrdinalIgnoreCase)) return i;
            return -1;
        }
        int pelvis = Find("Pelvis");
        // The chain from the root bone to the pelvis (else to the root alone).
        var chain = new List<int>();
        for (int i = pelvis >= 0 ? pelvis : 0, guard = 0; i >= 0 && guard < 64; i = i == 0 ? -1 : bones[i].ParentIndex, ++guard)
        {
            chain.Insert(0, i);
            if (i == 0) break;
        }
        return new Dictionary<string, object>
        {
            ["kind"] = "rigmesh", ["mesh"] = e.InstancedFullPath, ["found"] = true, ["bones"] = bones.Length, ["root"] = Name(0),
            ["hasGod"] = Find("God") >= 0, ["hasRoot"] = Find("Root") >= 0, ["hasPelvis"] = pelvis >= 0, ["hasHead"] = Find("Head") >= 0,
            ["chain"] = chain.Select(i => (object)new Dictionary<string, object>
            {
                ["name"] = Name(i), ["parent"] = i == 0 ? null : Name(bones[i].ParentIndex),
                ["t"] = new[] { R(bones[i].Position.X), R(bones[i].Position.Y), R(bones[i].Position.Z) },
                ["q"] = new[] { R(bones[i].Orientation.X, 4), R(bones[i].Orientation.Y, 4), R(bones[i].Orientation.Z, 4), R(bones[i].Orientation.W, 4) },
            }).ToList(),
            ["game"] = Program.GameName,
        };
    }
}
