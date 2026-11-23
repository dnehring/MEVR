// SPDX-License-Identifier: GPL-3.0-only
// The powers' census (research/86): every class with its parent, the default objects of the power-like classes, the
// talent and power 2DA tables and the power sections of the game's config, for one game. `tools/power-census.py` reads it
// and sorts the player's and the squad's biotic and tech powers by how they attack.
//
//   conversation-scan <Game>\ME3\BioGame scratch\power-census\le3.jsonl --power-census --game LE3 [--threads 4]
//
// Reads only. Its output is game data (names, numbers, asset paths): keep it in scratch\, out of the repository.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text.Json;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using LegendaryExplorerCore.Coalesced;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.Classes;

namespace Mevr.ConversationScan;

internal static class PowerCensus
{
    // Classes whose default objects are written: the power families' names (a power's class name says what it is in all
    // three games), their projectiles, effects and appearances. Everything else is only named with its parent.
    static readonly Regex Interesting = new(
        @"Power|Projectile|Grenade|Ammo|Talent|Biotic|Drone|Turret|Decoy|Mine|Crust|VFX|Appearance|Shockwave|Singularity|Stasis|" +
        @"Barrier|Fortif|Armor|Overload|Incinerat|Cryo|Warp|Throw|Lift|Pull|Reave|Slam|Dominate|Drain|Hack|Sabotage|NeuralShock|" +
        @"Damping|Inferno|Flare|Nova|Charge|Dominat|Energy|Shield|Concuss|Flashbang|Tactical|Cloak|Shredder|Disruptor|Snap|Defense|" +
        @"Dark|Lash|Smash|Cluster|Arc|Sentry|Combat|Adrenal|Unity|Immunity|Marksman|Overkill|Carnage|Assassin|Bomb|Blast|Field",
        RegexOptions.IgnoreCase | RegexOptions.Compiled);
    static readonly Regex InterestingTable = new(@"Talent|Power|Ability|Ranks", RegexOptions.IgnoreCase | RegexOptions.Compiled);
    static readonly Regex InterestingSection = new(@"Power|Talent|Projectile|Grenade|Ammo|Drone|Turret|Biotic|Tech|Shockwave|" +
        @"Singularity|Warp|Throw|Pull|Lift|Stasis|Barrier|Armor|Overload|Incinerate|Cryo|Reave|Slam|Dominate|Drain|Hack|Sabotage|" +
        @"Damping|Charge|Nova|Flare|Decoy|Mine|Combo|Detonat", RegexOptions.IgnoreCase | RegexOptions.Compiled);

    static readonly JsonSerializerOptions Json = new() { NumberHandling = System.Text.Json.Serialization.JsonNumberHandling.AllowNamedFloatingPointLiterals };

    static string Text(IMEPackage pcc, Property p, int depth = 0)
    {
        if (depth > 6) return "...";
        switch (p)
        {
            case ObjectProperty o: return pcc.GetEntry(o.Value)?.InstancedFullPath ?? "none";
            case NameProperty n: return n.Value.Instanced;
            case StrProperty s: return "\"" + s.Value + "\"";
            case IntProperty i: return i.Value.ToString(CultureInfo.InvariantCulture);
            case StringRefProperty sr: return "$" + sr.Value.ToString(CultureInfo.InvariantCulture);
            case FloatProperty f: return f.Value.ToString("R", CultureInfo.InvariantCulture);
            case BoolProperty b: return b.Value ? "true" : "false";
            case ByteProperty by: return by.Value.ToString(CultureInfo.InvariantCulture);
            case EnumProperty e: return e.Value.Instanced;
            case StructProperty st:
                return "{" + string.Join(", ", st.Properties.Where(x => x is not NoneProperty).Select(x => x.Name.Instanced + "=" + Text(pcc, x, depth + 1))) + "}";
            case ArrayPropertyBase a: return "[" + string.Join("; ", a.Properties.Select(x => Text(pcc, x, depth + 1))) + "]";
            default: return p.GetType().Name;
        }
    }

    static readonly Regex StringRef = new(@"\$(\d+)", RegexOptions.Compiled);
    static readonly HashSet<int> StringIds = new();

    static Dictionary<string, string> Props(IMEPackage pcc, ExportEntry export)
    {
        var d = new Dictionary<string, string>();
        foreach (Property p in export.GetProperties().Where(x => x is not NoneProperty))
        {
            string key = p.Name.Instanced;
            if (p.StaticArrayIndex > 0) key += "[" + p.StaticArrayIndex + "]";
            d[key] = Text(pcc, p);
            foreach (Match m in StringRef.Matches(d[key]))
            {
                if (int.TryParse(m.Groups[1].Value, out int id) && id > 0)
                {
                    lock (StringIds) StringIds.Add(id);
                }
            }
        }
        return d;
    }

    // The names behind the string references the powers use (English): LE2/LE3's .tlk files, LE1's talk tables in packages.
    static readonly List<(string file, int uindex)> Le1Tlks = new();

    // A text that is itself `$<id>` is the table's redirect: its target is looked up too (three rounds).
    static int Strings(string root, StreamWriter writer)
    {
        int[] ids;
        lock (StringIds) ids = StringIds.OrderBy(i => i).ToArray();
        var found = new Dictionary<int, string>();
        for (int round = 0; round < 3 && ids.Length > 0; round++)
        {
            Lookup(root, ids, found);
            ids = found.Values.Select(v => StringRef.Match(v.Trim())).Where(m => m.Success && m.Value == m.Groups[0].Value && m.Index == 0)
                .Select(m => int.Parse(m.Groups[1].Value)).Where(id => !found.ContainsKey(id)).Distinct().ToArray();
        }
        foreach (var (id, text) in found.OrderBy(p => p.Key))
        {
            writer.WriteLine(JsonSerializer.Serialize(new Dictionary<string, object> { ["kind"] = "string", ["id"] = id, ["text"] = text }, Json));
        }
        return found.Count;
    }

    static void Lookup(string root, int[] ids, Dictionary<int, string> found)
    {
        if (InspectionContext.IsLe2 || InspectionContext.IsLe3)
        {
            var tlks = new List<string>();
            foreach (string dir in new[] { root }.Concat(Directory.Exists(Path.Combine(root, "DLC")) ? Directory.GetDirectories(Path.Combine(root, "DLC")) : Array.Empty<string>()))
            {
                string cooked = Path.Combine(dir, "CookedPCConsole");
                if (Directory.Exists(cooked)) tlks.AddRange(Directory.GetFiles(cooked, "*_INT.tlk"));
            }
            foreach (string tlk in tlks.OrderBy(t => t))
            {
                try
                {
                    var talk = new LegendaryExplorerCore.TLK.ME2ME3.ME2ME3TalkFile(tlk);
                    foreach (int id in ids)
                    {
                        if (found.ContainsKey(id)) continue;
                        string s = talk.FindDataById(id, false, true, true, true);  // male: the LE2/LE3 table's only set for these
                        if (!string.IsNullOrEmpty(s)) found[id] = s;
                    }
                }
                catch (Exception e)
                {
                    Console.Error.WriteLine($"{Path.GetFileName(tlk)}: {e.Message}");
                }
            }
        }
        else
        {
            foreach (var (file, uindex) in Le1Tlks)
            {
                try
                {
                    using IMEPackage pcc = InspectionContext.Open(file);
                    var talk = new LegendaryExplorerCore.TLK.ME1.ME1TalkFile(pcc.GetUExport(uindex));
                    foreach (int id in ids)
                    {
                        if (found.ContainsKey(id)) continue;
                        string s = talk.FindDataById(id, false, true, true, false);
                        if (!string.IsNullOrEmpty(s)) found[id] = s;
                    }
                }
                catch (Exception e)
                {
                    Console.Error.WriteLine($"{Path.GetFileName(file)} tlk {uindex}: {e.Message}");
                }
            }
        }
    }

    public static int Run(string root, string outPath, int threads)
    {
        InspectionContext.Initialize();
        try
        {
            Process.GetCurrentProcess().PriorityClass = ProcessPriorityClass.BelowNormal;  // a game may be running
        }
        catch
        {
        }
        string[] files = Files(root).ToArray();
        int packages = 0, failed = 0, classes = 0, defaults = 0, tables = 0;
        var started = Stopwatch.StartNew();
        using var writer = new StreamWriter(outPath);
        object gate = new();
        var classSeen = new HashSet<string>();
        var defaultSeen = new HashSet<string>();
        var tableSeen = new HashSet<string>();
        Parallel.ForEach(files, new ParallelOptions { MaxDegreeOfParallelism = Math.Max(1, threads) }, file =>
        {
            var lines = new List<string>();
            string package = Path.GetFileNameWithoutExtension(file);
            string relative = Path.GetRelativePath(Path.GetFullPath(root), Path.GetFullPath(file));
            try
            {
                using IMEPackage pcc = InspectionContext.Open(file);
                foreach (ExportEntry export in pcc.Exports)
                {
                    try
                    {
                        string cls = export.ClassName;
                        if (cls == "Class")
                        {
                            string name = export.ObjectName.Instanced;
                            string super = export.SuperClass?.ObjectName.Instanced ?? "";
                            string outer = export.Parent?.ObjectName.Instanced ?? package;
                            lock (gate)
                            {
                                if (!classSeen.Add(outer + "." + name)) continue;
                            }
                            lines.Add(JsonSerializer.Serialize(new Dictionary<string, object>
                            {
                                ["kind"] = "class", ["name"] = name, ["super"] = super, ["module"] = outer, ["package"] = package, ["file"] = relative,
                            }, Json));
                            Interlocked.Increment(ref classes);
                        }
                        else if (export.IsDefaultObject)
                        {
                            string name = cls;
                            if (!Interesting.IsMatch(name)) continue;
                            // Every package's copy (they differ: a level's copy can be cut down); the reader keeps the fullest.
                            string key = package + ":" + (export.Parent?.ObjectName.Instanced ?? package) + "." + name;
                            lock (gate)
                            {
                                if (!defaultSeen.Add(key)) continue;
                            }
                            lines.Add(JsonSerializer.Serialize(new Dictionary<string, object>
                            {
                                ["kind"] = "default", ["class"] = name, ["module"] = export.Parent?.ObjectName.Instanced ?? package,
                                ["package"] = package, ["file"] = relative, ["props"] = Props(pcc, export),
                            }, Json));
                            Interlocked.Increment(ref defaults);
                        }
                        else if ((cls == "Bio2DA" || cls == "Bio2DANumberedRows") && InterestingTable.IsMatch(export.ObjectName.Instanced))
                        {
                            string key = export.InstancedFullPath;
                            lock (gate)
                            {
                                if (!tableSeen.Add(package + ":" + key)) continue;
                            }
                            var t = new Bio2DA(export);
                            var rows = new List<Dictionary<string, object>>();
                            for (int r = 0; r < t.RowCount; r++)
                            {
                                var cells = new Dictionary<string, string>();
                                for (int c = 0; c < t.ColumnCount; c++)
                                {
                                    Bio2DACell cell = t[r, c];
                                    if (cell == null) continue;
                                    cells[t.ColumnNames[c]] = cell.DisplayableValue;
                                    string column = t.ColumnNames[c];
                                    if (cell.Type.ToString() == "TYPE_INT" && cell.IntValue > 0 && Regex.IsMatch(column, "name|desc|label|string|title", RegexOptions.IgnoreCase))
                                    {
                                        lock (StringIds) StringIds.Add(cell.IntValue);
                                    }
                                }
                                rows.Add(new Dictionary<string, object> { ["row"] = t.RowNames[r], ["cells"] = cells });
                            }
                            lines.Add(JsonSerializer.Serialize(new Dictionary<string, object>
                            {
                                ["kind"] = "2da", ["name"] = export.ObjectName.Instanced, ["path"] = key, ["package"] = package, ["file"] = relative,
                                ["columns"] = t.ColumnNames, ["rows"] = rows,
                            }, Json));
                            Interlocked.Increment(ref tables);
                        }
                        else if (cls == "BioTlkFile" && export.ObjectName.Instanced.StartsWith("GlobalTlk", StringComparison.OrdinalIgnoreCase)
                                 && !export.ObjectName.Instanced.EndsWith("_M", StringComparison.OrdinalIgnoreCase)
                                 && (!package.Contains("_LOC_", StringComparison.OrdinalIgnoreCase) || package.EndsWith("_INT", StringComparison.OrdinalIgnoreCase)))
                        {
                            lock (Le1Tlks) Le1Tlks.Add((file, export.UIndex));
                        }
                        else if (cls is "BioPower" or "BioPowerVFXAppearance" or "BioVFXTemplate" or "SFXPowerVFX" || cls.EndsWith("Appearance", StringComparison.Ordinal) && cls.Contains("Power"))
                        {
                            lines.Add(JsonSerializer.Serialize(new Dictionary<string, object>
                            {
                                ["kind"] = "object", ["class"] = cls, ["path"] = export.InstancedFullPath, ["package"] = package, ["file"] = relative,
                                ["props"] = Props(pcc, export),
                            }, Json));
                        }
                    }
                    catch (Exception e)
                    {
                        lines.Add(JsonSerializer.Serialize(new Dictionary<string, object>
                        {
                            ["kind"] = "error", ["path"] = export.InstancedFullPath, ["package"] = package, ["error"] = e.Message,
                        }, Json));
                    }
                }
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
                if (packages % 250 == 0) Console.Error.WriteLine($"{packages}/{files.Length} packages, {classes} classes, {defaults} defaults, {started.Elapsed.TotalSeconds:0} s");
            }
        });
        int sections = Config(root, writer);
        int strings = Strings(root, writer);
        Console.Error.WriteLine($"{strings} strings resolved");
        writer.WriteLine(JsonSerializer.Serialize(new Dictionary<string, object>
        {
            ["kind"] = "summary", ["game"] = Program.GameName, ["packages"] = packages, ["failed"] = failed, ["files"] = files.Length,
            ["classes"] = classes, ["defaults"] = defaults, ["tables"] = tables, ["sections"] = sections,
            ["seconds"] = Math.Round(started.Elapsed.TotalSeconds, 1),
        }, Json));
        Console.WriteLine($"{packages} packages ({failed} failed): {classes} classes, {defaults} defaults, {tables} tables, {sections} config sections in {started.Elapsed.TotalSeconds:0} s -> {outPath}");
        return failed > 0 && packages == 0 ? 1 : 0;
    }

    // The game's English config, base and DLC: LE1/LE2 Coalesced_INT.bin (inis), LE3 Coalesced.bin and the DLCs' Default_DLC_*.bin.
    static int Config(string root, StreamWriter writer)
    {
        int written = 0;
        var bins = new List<string>();
        foreach (string dir in new[] { root }.Concat(Directory.Exists(Path.Combine(root, "DLC")) ? Directory.GetDirectories(Path.Combine(root, "DLC")) : Array.Empty<string>()))
        {
            string cooked = Path.Combine(dir, "CookedPCConsole");
            if (!Directory.Exists(cooked)) continue;
            bins.AddRange(Directory.GetFiles(cooked, "*.bin").Where(f =>
            {
                string n = Path.GetFileName(f);
                return n.Equals("Coalesced_INT.bin", StringComparison.OrdinalIgnoreCase) || n.Equals("Coalesced.bin", StringComparison.OrdinalIgnoreCase)
                       || n.StartsWith("Default_DLC", StringComparison.OrdinalIgnoreCase) && !n.Contains("_LOC", StringComparison.OrdinalIgnoreCase);
            }));
        }
        foreach (string bin in bins.OrderBy(b => b))
        {
            string relative = Path.GetRelativePath(Path.GetFullPath(root), Path.GetFullPath(bin));
            try
            {
                using FileStream stream = File.OpenRead(bin);
                CaseInsensitiveDictionaryOfAssets assets = InspectionContext.IsLe3
                    ? new(CoalescedConverter.DecompileGame3ToAssets(stream, Path.GetFileName(bin), true))
                    : new(CoalescedConverter.DecompileLE1LE2ToAssets(stream, Path.GetFileName(bin), true));
                foreach (var (assetName, asset) in assets.Items)
                {
                    foreach (string sectionName in asset.Sections.Keys)
                    {
                        if (!InterestingSection.IsMatch(sectionName)) continue;
                        CoalesceSection section = asset.Sections[sectionName];
                        var props = new Dictionary<string, List<string>>();
                        foreach (CoalesceProperty prop in section.Values)
                        {
                            var values = new List<string>();
                            for (int i = 0; i < prop.Count; i++) values.Add(prop[i].Value);
                            props[prop.Name] = values;
                        }
                        writer.WriteLine(JsonSerializer.Serialize(new Dictionary<string, object>
                        {
                            ["kind"] = "config", ["bin"] = relative, ["asset"] = assetName, ["section"] = sectionName, ["props"] = props,
                        }, Json));
                        written++;
                    }
                }
            }
            catch (Exception e)
            {
                Console.Error.WriteLine($"{relative}: {e.GetType().Name}: {e.Message}");
                writer.WriteLine(JsonSerializer.Serialize(new Dictionary<string, object> { ["kind"] = "error", ["path"] = relative, ["error"] = e.Message }, Json));
            }
        }
        return written;
    }

    // LEX returns its own case-insensitive dictionary type; walk it as pairs whatever its generic shape.
    private sealed class CaseInsensitiveDictionaryOfAssets
    {
        public readonly List<(string, CoalesceAsset)> Items = new();
        public CaseInsensitiveDictionaryOfAssets(IEnumerable<KeyValuePair<string, CoalesceAsset>> source)
        {
            foreach (var pair in source) Items.Add((pair.Key, pair.Value));
        }
    }

    // The game's base CookedPCConsole and every DLC's (the hands census's set; English only).
    static IEnumerable<string> Files(string root)
    {
        var folders = new List<string>();
        if (Directory.Exists(Path.Combine(root, "CookedPCConsole")))
        {
            folders.Add(Path.Combine(root, "CookedPCConsole"));
            string dlc = Path.Combine(root, "DLC");
            if (Directory.Exists(dlc))
            {
                folders.AddRange(Directory.GetDirectories(dlc).Select(d => Path.Combine(d, "CookedPCConsole")).Where(Directory.Exists).OrderBy(d => d));
            }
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
                if (upper.Contains("_LOC_") ? upper.EndsWith("_LOC_INT") :
                    !(upper.EndsWith("_SND") || upper.EndsWith("_LIGHT") || upper.StartsWith("TEXTURES") || upper.EndsWith("_T")
                      || upper.StartsWith("STARTUP_") && !upper.EndsWith("_INT")))
                {
                    yield return file;
                }
            }
        }
    }
}
