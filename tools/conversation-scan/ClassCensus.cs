// SPDX-License-Identifier: GPL-3.0-only
// Which packages hold which classes (research/90, the vehicle and mounted-weapon audit): `conversation-scan <BioGame>
// <out.jsonl> --class-census <regex> --game LE2|LE3 [--only <file text>]` reads every package under the folder (base and
// DLC) and writes one JSON line per package entry whose class (or, for a class object, whose own name) matches the regex:
// the package, its DLC folder, export or import, the class, the object's path and, for an export, its archetype. Used to
// find every level that spawns, places or references a vehicle, mech, turret or their game modes without the game.
// Reads only. Its output is game data: keep it out of the repository.
using System;
using System.Collections.Concurrent;
using System.IO;
using System.Linq;
using System.Text.Json;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using LegendaryExplorerCore.Packages;

namespace Mevr.ConversationScan;

internal static class ClassCensus
{
    private static string Dlc(string root, string file)
    {
        string rel = Path.GetRelativePath(root, file);
        string[] parts = rel.Split(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar);
        int i = Array.FindIndex(parts, p => p.Equals("DLC", StringComparison.OrdinalIgnoreCase));
        return i >= 0 && i + 1 < parts.Length ? parts[i + 1] : "base";
    }

    public static int Run(string root, string outPath, string pattern, string only, int threads)
    {
        InspectionContext.Initialize();
        var regex = new Regex(pattern, RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
        var lines = new ConcurrentBag<string>();
        int failures = 0, packages = 0;
        string[] files = Directory.GetFiles(root, "*.pcc", SearchOption.AllDirectories)
            .Where(f => only == null || Path.GetFileName(f).Contains(only, StringComparison.OrdinalIgnoreCase)).ToArray();
        Parallel.ForEach(files, new ParallelOptions { MaxDegreeOfParallelism = threads }, file =>
        {
            try
            {
                using IMEPackage pcc = InspectionContext.Open(file);
                Interlocked.Increment(ref packages);
                string package = Path.GetFileNameWithoutExtension(file), dlc = Dlc(root, file);
                foreach (IEntry entry in pcc.Exports.Cast<IEntry>().Concat(pcc.Imports))
                {
                    string cls = entry.ClassName;
                    bool isClass = cls == "Class";
                    if (!regex.IsMatch(isClass ? entry.ObjectName.Instanced : cls) || (entry is ExportEntry ex && ex.IsDefaultObject))
                        continue;
                    string archetype = entry is ExportEntry e && e.Archetype != null ? e.Archetype.InstancedFullPath : null;
                    lines.Add(JsonSerializer.Serialize(new
                    {
                        package, dlc,
                        kind = entry is ExportEntry ? "export" : "import",
                        @class = cls,
                        path = entry.InstancedFullPath,
                        archetype,
                    }));
                }
            }
            catch (Exception ex)
            {
                Interlocked.Increment(ref failures);
                Console.Error.WriteLine($"{Path.GetFileName(file)}: {ex.Message}");
            }
        });
        File.WriteAllLines(outPath, lines.OrderBy(l => l, StringComparer.Ordinal));
        Console.WriteLine($"{lines.Count} entries matching /{pattern}/ in {packages} of {files.Length} packages ({failures} failed) -> {outPath}");
        return failures > 0 ? 1 : 0;
    }
}
