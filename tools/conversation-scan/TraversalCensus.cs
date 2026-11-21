// SPDX-License-Identifier: MIT
// The traversal census (research/81): what whole-body moves a game's packages carry and where. One JSONL record per
//   `ladder`  a ladder of any kind: ME3's SFXNav_LadderNode (its top flag, its destination node and the height between them,
//             its AnimSet, MaxJumpHeight, the disabled/blocked flags), the engine's Ladder nav point and LadderVolume;
//   `cover`   per package: CoverLinks, slots and how many slots have each true bool (bCanMantle, bCanClimbUp, bCanCoverSlip_*,
//             bCanSwatTurn_* ...): the vaults, climbs and slips a level offers;
//   `classes` per package: how many exports of each class whose name names a traversal (ladder, mantle, climb, jump, vault, slip,
//             swat turn, leap, evade, a reach spec);
//   `named`   per package: how many objects of each class are named for a ladder or a climb (a scripted ladder: a mesh, a
//             trigger or a matinee the level's script plays on a use, where the game has no ladder class);
//   `defs`    the class definitions with those words or "CustomAction" in their name (the game's own move inventory);
//   `summary` the last line: totals per class, packages read, seconds.
// `conversation-scan <BioGame> <out.jsonl> --traversal-census [--game LE1|LE2|LE3] [--only <file text>] [--threads n]`. Reads only;
// the output is game data (names, places): keep it in scratch, never in git.
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text.Json;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Unreal;

namespace Mevr.ConversationScan;

internal static class TraversalCensus
{
    static readonly Regex Words = new(@"Ladder|Mantle|Climb|Jump|Vault|CoverSlip|SwatTurn|Leap|Evade|Traversal|ReachSpec|ProceduralMove|FarFall|Mount",
        RegexOptions.IgnoreCase);
    static readonly Regex DefWords = new(@"Ladder|Mantle|Climb|Jump|Vault|CoverSlip|SwatTurn|Leap|Evade|Roll|Traversal|CustomAction|ProceduralMove|Fall|Mount|BioActive",
        RegexOptions.IgnoreCase);
    static readonly Regex NameWords = new(@"ladder|climb", RegexOptions.IgnoreCase);
    static readonly JsonSerializerOptions Json = new() { NumberHandling = System.Text.Json.Serialization.JsonNumberHandling.AllowNamedFloatingPointLiterals };

    static Property Prop(PropertyCollection props, string name) =>
        props?.FirstOrDefault(p => p.Name.Instanced.Equals(name, StringComparison.OrdinalIgnoreCase));

    static float[] Vector(Property p) => p is StructProperty v
        ? new[] { v.GetProp<FloatProperty>("X")?.Value ?? 0, v.GetProp<FloatProperty>("Y")?.Value ?? 0, v.GetProp<FloatProperty>("Z")?.Value ?? 0 }
        : null;

    static object Scalar(IMEPackage pcc, Property p) => p switch
    {
        null => null,
        BoolProperty b => b.Value,
        FloatProperty f => Math.Round(f.Value, 3),
        IntProperty i => i.Value,
        ByteProperty by => by.Value,
        EnumProperty e => e.Value.Instanced,
        NameProperty n => n.Value.Instanced,
        ObjectProperty o => pcc.GetEntry(o.Value)?.InstancedFullPath,
        _ => p.GetType().Name,
    };

    static Dictionary<string, object> Ladder(IMEPackage pcc, ExportEntry export)
    {
        PropertyCollection props = export.GetProperties();
        var r = new Dictionary<string, object>
        {
            ["kind"] = "ladder", ["class"] = export.ClassName, ["path"] = export.InstancedFullPath, ["location"] = Vector(Prop(props, "Location")),
            // A node in a level (TheWorld.PersistentLevel...) is placed; one elsewhere is a prefab's archetype, local coordinates.
            ["placed"] = export.InstancedFullPath.Contains(".PersistentLevel.", StringComparison.OrdinalIgnoreCase),
        };
        foreach (string name in new[] { "bTopNode", "bDisabled", "bBlocked", "MaxJumpHeight", "LadderDest", "bAutoClimb", "bNoPhysicalLadder",
                     "LadderList", "MyLadder", "ClimbDir", "WallDir", "bAllowLadderStrafing" })
        {
            object value = Scalar(pcc, Prop(props, name));
            if (value != null) r[name] = value;
        }
        if (Prop(props, "AnimInfo") is StructProperty anim)
            r["animSet"] = anim.Properties.OfType<ObjectProperty>().Select(o => pcc.GetEntry(o.Value)?.InstancedFullPath).FirstOrDefault(s => s != null);
        if (Prop(props, "LadderDest") is ObjectProperty dest && pcc.GetEntry(dest.Value) is ExportEntry destExport)
        {
            float[] here = r["location"] as float[];
            float[] there = Vector(Prop(destExport.GetProperties(), "Location"));
            if (here != null && there != null)
            {
                r["destLocation"] = there;
                r["heightUnits"] = Math.Round(there[2] - here[2], 1);
                r["flatUnits"] = Math.Round(Math.Sqrt((there[0] - here[0]) * (there[0] - here[0]) + (there[1] - here[1]) * (there[1] - here[1])), 1);
            }
        }
        return r;
    }

    public static int Run(string root, string outPath, string only, int threads)
    {
        InspectionContext.Initialize();
        try
        {
            Process.GetCurrentProcess().PriorityClass = ProcessPriorityClass.BelowNormal;  // a game may be running
        }
        catch
        {
        }
        var files = Files(root).Where(f => only == null || Path.GetFileName(f).Contains(only, StringComparison.OrdinalIgnoreCase)).ToArray();
        var totals = new ConcurrentDictionary<string, int>();
        var inPackages = new ConcurrentDictionary<string, int>();
        var slotFlags = new ConcurrentDictionary<string, int>();
        var namedTotals = new ConcurrentDictionary<string, int>();
        int packages = 0, failed = 0, ladders = 0, links = 0, slots = 0;
        var started = Stopwatch.StartNew();
        using var writer = new StreamWriter(outPath);
        object gate = new();
        Parallel.ForEach(files, new ParallelOptions { MaxDegreeOfParallelism = Math.Max(1, threads) }, file =>
        {
            var lines = new List<string>();
            string package = Path.GetFileNameWithoutExtension(file);
            try
            {
                using IMEPackage pcc = InspectionContext.Open(file);
                var counts = new SortedDictionary<string, int>();
                var defs = new List<string>();
                var flags = new SortedDictionary<string, int>();
                var named = new SortedDictionary<string, int>();
                int packageLinks = 0, packageSlots = 0;
                foreach (ExportEntry export in pcc.Exports)
                {
                    if (export.IsDefaultObject || export.InstancedFullPath.Contains("Default__")) continue;
                    string cls = export.ClassName;
                    if (cls == "Class")
                    {
                        if (DefWords.IsMatch(export.ObjectName.Instanced)) defs.Add(export.InstancedFullPath);
                        continue;
                    }
                    if (NameWords.IsMatch(export.ObjectName.Instanced))
                        named[cls] = named.TryGetValue(cls, out int m) ? m + 1 : 1;
                    if (Words.IsMatch(cls) || cls == "CoverLink" || cls.EndsWith("CoverLink", StringComparison.Ordinal))
                        counts[cls] = counts.TryGetValue(cls, out int n) ? n + 1 : 1;
                    try
                    {
                        if (cls.Contains("LadderNode", StringComparison.Ordinal) || cls == "Ladder" || cls == "AutoLadder" || cls == "LadderVolume")
                        {
                            lines.Add(Serialize(Ladder(pcc, export), package, file, root));
                            Interlocked.Increment(ref ladders);
                        }
                        else if (cls == "CoverLink" || cls.EndsWith("CoverLink", StringComparison.Ordinal))
                        {
                            packageLinks++;
                            if (Prop(export.GetProperties(), "Slots") is ArrayProperty<StructProperty> array)
                            {
                                foreach (StructProperty slot in array)
                                {
                                    packageSlots++;
                                    foreach (BoolProperty b in slot.Properties.OfType<BoolProperty>().Where(b => b.Value))
                                        flags[b.Name.Instanced] = flags.TryGetValue(b.Name.Instanced, out int f) ? f + 1 : 1;
                                }
                            }
                        }
                    }
                    catch (Exception e)
                    {
                        lines.Add(Serialize(new Dictionary<string, object> { ["kind"] = "error", ["path"] = export.InstancedFullPath, ["error"] = e.Message },
                            package, file, root));
                    }
                }
                if (counts.Count > 0)
                    lines.Add(Serialize(new Dictionary<string, object> { ["kind"] = "classes", ["counts"] = counts }, package, file, root));
                if (named.Count > 0)
                    lines.Add(Serialize(new Dictionary<string, object> { ["kind"] = "named", ["counts"] = named }, package, file, root));
                if (defs.Count > 0)
                    lines.Add(Serialize(new Dictionary<string, object> { ["kind"] = "defs", ["classes"] = defs }, package, file, root));
                if (packageLinks > 0)
                    lines.Add(Serialize(new Dictionary<string, object> { ["kind"] = "cover", ["links"] = packageLinks, ["slots"] = packageSlots, ["flags"] = flags },
                        package, file, root));
                foreach (var pair in counts)
                {
                    totals.AddOrUpdate(pair.Key, pair.Value, (_, v) => v + pair.Value);
                    inPackages.AddOrUpdate(pair.Key, 1, (_, v) => v + 1);
                }
                foreach (var pair in named) namedTotals.AddOrUpdate(pair.Key, pair.Value, (_, v) => v + pair.Value);
                foreach (var pair in flags) slotFlags.AddOrUpdate(pair.Key, pair.Value, (_, v) => v + pair.Value);
                Interlocked.Add(ref links, packageLinks);
                Interlocked.Add(ref slots, packageSlots);
                Interlocked.Increment(ref packages);
            }
            catch (Exception e)
            {
                Interlocked.Increment(ref failed);
                Console.Error.WriteLine($"{package}: {e.GetType().Name}: {e.Message}");
            }
            lock (gate)
            {
                foreach (string line in lines) writer.WriteLine(line);
                if (packages % 500 == 0) Console.Error.WriteLine($"{packages}/{files.Length} packages, {started.Elapsed.TotalSeconds:0} s");
            }
        });
        writer.WriteLine(JsonSerializer.Serialize(new Dictionary<string, object>
        {
            ["kind"] = "summary", ["game"] = Program.GameName, ["packages"] = packages, ["failed"] = failed, ["files"] = files.Length,
            ["seconds"] = Math.Round(started.Elapsed.TotalSeconds, 1), ["ladders"] = ladders, ["coverLinks"] = links, ["coverSlots"] = slots,
            ["totals"] = new SortedDictionary<string, int>(totals), ["packagesWith"] = new SortedDictionary<string, int>(inPackages),
            ["slotFlags"] = new SortedDictionary<string, int>(slotFlags), ["named"] = new SortedDictionary<string, int>(namedTotals),
        }, Json));
        Console.WriteLine($"{packages} packages read ({failed} failed), {ladders} ladders, {links} cover links ({slots} slots) in "
            + $"{started.Elapsed.TotalSeconds:0} s -> {outPath}");
        foreach (var pair in totals.OrderByDescending(p => p.Value))
            Console.WriteLine($"  {pair.Key}: {pair.Value} in {inPackages[pair.Key]} packages");
        foreach (var pair in slotFlags.OrderByDescending(p => p.Value))
            Console.WriteLine($"  slot {pair.Key}: {pair.Value}");
        foreach (var pair in namedTotals.OrderByDescending(p => p.Value))
            Console.WriteLine($"  named for a ladder or a climb: {pair.Key}: {pair.Value}");
        return failed > 0 && packages == 0 ? 1 : 0;
    }

    static string Serialize(Dictionary<string, object> record, string package, string file, string root)
    {
        record["game"] = Program.GameName;
        record["package"] = package;
        record["file"] = Path.GetRelativePath(Path.GetFullPath(root), Path.GetFullPath(file));
        return JsonSerializer.Serialize(record, Json);
    }

    // The base CookedPCConsole and every DLC's (or the one folder given). Every package but other languages' and the sound and
    // texture ones: ladders live in art packages (BioA_) too.
    static IEnumerable<string> Files(string root)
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
        foreach (string folder in folders)
        {
            foreach (string file in Directory.GetFiles(folder, "*.pcc").OrderBy(f => f))
            {
                string upper = Path.GetFileNameWithoutExtension(file).ToUpperInvariant();
                if (upper.Contains("_LOC_") || upper.EndsWith("_SND") || upper.StartsWith("TEXTURES")) continue;
                yield return file;
            }
        }
    }
}
