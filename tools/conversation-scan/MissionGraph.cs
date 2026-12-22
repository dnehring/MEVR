// SPDX-License-Identifier: GPL-3.0-only
// A mission's level script as data (research/130): what tools/mission-saves.py needs to write a save at each of the game's own
// checkpoints, without the game. `conversation-scan <BioGame|CookedPCConsole> <out.jsonl> --mission-graph <BioP_package>
// [--game LE2|LE3] [--threads n]`: one JSON line per
//   `package`   each package the persistent level streams (NavGraph.Streamed): `ops`, its sequence objects: class, path, simple
//               properties, what an AI factory `makes`, where each output leads (`out`: [output, op index, input]) and its variables (`vars`: label -> op
//               indices, a saved bool with its `guid` as a save's kismet_records spells it);
//               `actors`, the placed actors the script or the streaming names: the streaming volumes with their states and their
//               hull's box, the player starts, the originators of events (the touch volumes, with their box), vehicles, turrets.
//   `summary`   packages, failures, seconds.
// `conversation-scan <BioGame> <out.jsonl> --plot-events [--game LE2|LE3]`: every plot transition (BioStateEventMap) of the
// packages that carry the plot (Startup*, SFXGameInfoSP*): its id and its elements, so the bools a transition sets are known.
// Reads only. The output is game data: keep it out of the repository.
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Numerics;
using System.Text.Json;
using System.Threading.Tasks;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.BinaryConverters;

namespace Mevr.ConversationScan;

internal static class MissionGraph
{
    static readonly JsonSerializerOptions Json = new()
    {
        IncludeFields = true, NumberHandling = System.Text.Json.Serialization.JsonNumberHandling.AllowNamedFloatingPointLiterals,
    };
    static readonly HashSet<string> Skipped = new(StringComparer.OrdinalIgnoreCase)
    {
        "ParentSequence", "OutputLinks", "VariableLinks", "InputLinks", "EventLinks", "ObjPosX", "ObjPosY", "DrawWidth", "DrawHeight",
        "MaxWidth", "MaxHeight", "ObjInstanceVersion", "SequenceObjects", "ObjName", "DefaultViewX", "DefaultViewY", "DefaultViewZoom", "Originator",
    };

    // The GUID as the save's reader prints it: four little-endian words read as one Windows GUID.
    static string SaveGuid(StructProperty g)
    {
        if (g == null) return null;
        var bytes = new byte[16];
        int at = 0;
        foreach (string word in new[] { "A", "B", "C", "D" })
        {
            BitConverter.TryWriteBytes(bytes.AsSpan(at), g.GetProp<IntProperty>(word)?.Value ?? 0);
            at += 4;
        }
        return new Guid(bytes).ToString();
    }

    static float[] Triple(Vector3 v) => new[] { v.X, v.Y, v.Z };

    static bool LevelActor(ExportEntry e) => e.Parent is ExportEntry { ClassName: "Level" };

    static object Simple(IMEPackage pcc, Property p) => p switch
    {
        ObjectProperty o => pcc.GetEntry(o.Value)?.InstancedFullPath,
        NameProperty n => n.Value.Instanced,
        StrProperty s => s.Value,
        IntProperty i => i.Value,
        StringRefProperty sr => sr.Value,
        FloatProperty f => f.Value,
        BoolProperty b => b.Value,
        EnumProperty e => e.Value.Instanced,
        ByteProperty by => by.Value,
        ArrayProperty<StrProperty> strings => strings.Select(x => x.Value).ToArray(),
        ArrayProperty<NameProperty> names => names.Select(x => x.Value.Instanced).ToArray(),
        _ => null,
    };

    static IEnumerable<string> Objects(IMEPackage pcc, IEnumerable<Property> props)
    {
        foreach (Property p in props)
            switch (p)
            {
                case ObjectProperty o when pcc.GetEntry(o.Value) is { } entry:
                    yield return entry.InstancedFullPath;
                    break;
                case StructProperty st:
                    foreach (string inner in Objects(pcc, st.Properties)) yield return inner;
                    break;
                case ArrayPropertyBase array:
                    foreach (string inner in Objects(pcc, array.Properties)) yield return inner;
                    break;
            }
    }

    // The box of a volume's collision hull in the world, or null without one.
    static float[][] Box(ExportEntry actor, PropertyCollection props)
    {
        int id = props.GetProp<ObjectProperty>("CollisionComponent")?.Value ?? props.GetProp<ObjectProperty>("BrushComponent")?.Value ?? 0;
        if (id <= 0 || actor.FileRef.GetEntry(id) is not ExportEntry component) return null;
        var hulls = component.GetProperty<StructProperty>("BrushAggGeom")?.GetProp<ArrayProperty<StructProperty>>("ConvexElems");
        if (hulls == null || hulls.Count == 0) return null;
        var matrix = Geometry.ComponentTransform(actor, component);
        Vector3 lo = new(float.MaxValue), hi = new(float.MinValue);
        bool any = false;
        foreach (StructProperty hull in hulls)
            foreach (StructProperty v in hull.GetProp<ArrayProperty<StructProperty>>("VertexData") ?? new ArrayProperty<StructProperty>("VertexData"))
            {
                Vector3 at = Vector3.Transform(CommonStructs.GetVector3(v), matrix);
                lo = Vector3.Min(lo, at);
                hi = Vector3.Max(hi, at);
                any = true;
            }
        return any ? new[] { Triple(lo), Triple(hi) } : null;
    }

    static Dictionary<string, object> Actor(ExportEntry e)
    {
        PropertyCollection props = e.GetProperties();
        var record = new Dictionary<string, object> { ["name"] = e.ObjectName.Instanced, ["class"] = e.ClassName };
        if (props.FirstOrDefault(p => p.Name.Instanced.Equals("Location", StringComparison.OrdinalIgnoreCase)) is StructProperty at)
            record["at"] = Triple(CommonStructs.GetVector3(at));
        if (props.FirstOrDefault(p => p.Name.Instanced.Equals("Rotation", StringComparison.OrdinalIgnoreCase)) is StructProperty turn)
            record["yaw"] = (turn.GetProp<IntProperty>("Yaw")?.Value ?? 0) * 360.0 / 65536.0;
        if (Simple(e.FileRef, props.GetProp<NameProperty>("Tag")) is string tag) record["tag"] = tag;
        if (Box(e, props) is { } box) record["box"] = box;
        if (e.ClassName == "BioTriggerStream")
        {
            record["tier"] = props.GetProp<NameProperty>("TierName")?.Value.Instanced ?? props.GetProp<EnumProperty>("TierName")?.Value.Instanced;
            var states = new List<object>();
            foreach (StructProperty state in props.GetProp<ArrayProperty<StructProperty>>("StreamingStates") ?? new ArrayProperty<StructProperty>("StreamingStates"))
            {
                string[] Chunks(string field) => state.GetProp<ArrayProperty<NameProperty>>(field)?.Select(n => n.Value.Instanced).ToArray() ?? Array.Empty<string>();
                states.Add(new Dictionary<string, object>
                {
                    ["state"] = state.GetProp<NameProperty>("StateName")?.Value.Instanced, ["in"] = state.GetProp<NameProperty>("InChunkName")?.Value.Instanced,
                    ["visible"] = Chunks("VisibleChunkNames"), ["load"] = Chunks("LoadChunkNames"),
                });
            }
            record["states"] = states;
        }
        return record;
    }

    static bool Placed(string cls) => cls is "BioTriggerStream" or "PlayerStart" or "BioStartLocation" or "SFXPlayerStart"
        || cls.Contains("PlayerStart", StringComparison.Ordinal) || cls.Contains("MountedGun", StringComparison.Ordinal)
        || cls.StartsWith("SFXVehicle", StringComparison.Ordinal) || cls.Contains("Atlas", StringComparison.Ordinal);

    static Dictionary<string, object> Package(IMEPackage pcc, string package, string source)
    {
        var ops = pcc.Exports.Where(e => !e.IsDefaultObject && e.InstancedFullPath.Contains("PersistentLevel.Main_Sequence", StringComparison.OrdinalIgnoreCase)
            && (e.ClassName.StartsWith("Seq", StringComparison.Ordinal) || e.ClassName.Contains("Seq", StringComparison.Ordinal))).ToList();
        var index = new Dictionary<int, int>();
        for (int i = 0; i < ops.Count; ++i) index[ops[i].UIndex] = i;
        var originators = new HashSet<int>();
        var records = new List<object>();
        foreach (ExportEntry op in ops)
        {
            var record = new Dictionary<string, object> { ["class"] = op.ClassName, ["path"] = op.InstancedFullPath.Split("PersistentLevel.").Last() };
            if (op.Parent is ExportEntry parent && index.TryGetValue(parent.UIndex, out int up)) record["parent"] = up;
            PropertyCollection props = op.GetProperties();
            var facts = new Dictionary<string, object>();
            foreach (Property p in props)
                if (!Skipped.Contains(p.Name.Instanced) && Simple(pcc, p) is { } value) facts[p.Name.Instanced] = value;
            if (facts.Count > 0) record["props"] = facts;
            if (op.ClassName == "SFXSeqVar_SavedBool") record["guid"] = SaveGuid(props.GetProp<StructProperty>("MyGuid"));
            if (pcc.GetEntry(props.GetProp<ObjectProperty>("Originator")?.Value ?? 0) is ExportEntry origin)
            {
                record["origin"] = origin.ObjectName.Instanced;
                if (LevelActor(origin)) originators.Add(origin.UIndex);
            }
            // A variable that names a placed actor (a teleport's destination, a mounted gun handed to the player).
            if (op.ClassName.StartsWith("SeqVar_Object", StringComparison.Ordinal)
                && pcc.GetEntry(props.GetProp<ObjectProperty>("ObjValue")?.Value ?? 0) is ExportEntry held && LevelActor(held))
                originators.Add(held.UIndex);
            // What an AI factory makes: every object its nested settings name (the Atlas the player can take is one of these).
            if (op.ClassName.Contains("AIFactory", StringComparison.Ordinal))
                record["makes"] = Objects(pcc, props.Where(p => !Skipped.Contains(p.Name.Instanced))).Distinct().ToArray();
            var outs = new List<object>();
            foreach (StructProperty link in props.GetProp<ArrayProperty<StructProperty>>("OutputLinks") ?? new ArrayProperty<StructProperty>("OutputLinks"))
                foreach (StructProperty target in link.GetProp<ArrayProperty<StructProperty>>("Links") ?? new ArrayProperty<StructProperty>("Links"))
                    if (index.TryGetValue(target.GetProp<ObjectProperty>("LinkedOp")?.Value ?? 0, out int next))
                        outs.Add(new object[] { link.GetProp<StrProperty>("LinkDesc")?.Value ?? "", next, target.GetProp<IntProperty>("InputLinkIdx")?.Value ?? 0 });
            if (outs.Count > 0) record["out"] = outs;
            var vars = new Dictionary<string, List<int>>();
            foreach (StructProperty link in props.GetProp<ArrayProperty<StructProperty>>("VariableLinks") ?? new ArrayProperty<StructProperty>("VariableLinks"))
                foreach (ObjectProperty v in link.GetProp<ArrayProperty<ObjectProperty>>("LinkedVariables") ?? new ArrayProperty<ObjectProperty>("LinkedVariables"))
                    if (index.TryGetValue(v.Value, out int variable))
                    {
                        string label = link.GetProp<StrProperty>("LinkDesc")?.Value ?? "";
                        if (!vars.TryGetValue(label, out var list)) vars[label] = list = new List<int>();
                        list.Add(variable);
                    }
            if (vars.Count > 0) record["vars"] = vars;
            records.Add(record);
        }
        var actors = pcc.Exports.Where(e => !e.IsDefaultObject && LevelActor(e) && (originators.Contains(e.UIndex) || Placed(e.ClassName)))
            .Select(Actor).ToList();
        return new Dictionary<string, object> { ["kind"] = "package", ["package"] = package, ["source"] = source, ["ops"] = records, ["actors"] = actors };
    }

    public static int Run(string root, string outPath, string persistent, int threads)
    {
        InspectionContext.Initialize();
        var started = Stopwatch.StartNew();
        var index = NavGraph.Index(root);
        if (!index.ContainsKey(persistent))
        {
            Console.Error.WriteLine($"{persistent}: no such package");
            return 1;
        }
        string[] files = NavGraph.Streamed(index, new[] { persistent }, out _);
        var lines = new ConcurrentDictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        var failures = new ConcurrentBag<string>();
        Parallel.ForEach(files, new ParallelOptions { MaxDegreeOfParallelism = Math.Max(1, threads) }, package =>
        {
            try
            {
                using IMEPackage pcc = InspectionContext.Open(index[package].path);
                lines[package] = JsonSerializer.Serialize(Package(pcc, package, index[package].source), Json);
            }
            catch (Exception e)
            {
                failures.Add($"{package}: {e.GetType().Name}: {e.Message}");
            }
        });
        using var writer = new StreamWriter(outPath);
        foreach (var pair in lines.OrderBy(p => p.Key, StringComparer.OrdinalIgnoreCase)) writer.WriteLine(pair.Value);
        writer.WriteLine(JsonSerializer.Serialize(new Dictionary<string, object>
        {
            ["kind"] = "summary", ["game"] = Program.GameName, ["persistent"] = persistent, ["packages"] = lines.Count,
            ["failures"] = failures.ToArray(), ["seconds"] = Math.Round(started.Elapsed.TotalSeconds, 1),
        }, Json));
        foreach (string failure in failures) Console.Error.WriteLine(failure);
        Console.WriteLine($"{persistent}: {lines.Count} packages, {failures.Count} failed, {started.Elapsed.TotalSeconds:0.0} s -> {outPath}");
        return failures.IsEmpty ? 0 : 1;
    }

    public static int PlotEvents(string root, string outPath)
    {
        InspectionContext.Initialize();
        var index = NavGraph.Index(root);
        int count = 0, failed = 0;
        using var writer = new StreamWriter(outPath);
        foreach (var pair in index.Where(p => p.Key.StartsWith("Startup", StringComparison.OrdinalIgnoreCase) || p.Key.StartsWith("SFXGameInfoSP", StringComparison.OrdinalIgnoreCase))
            .OrderBy(p => p.Key, StringComparer.OrdinalIgnoreCase))
        {
            using IMEPackage pcc = InspectionContext.Open(pair.Value.path);
            foreach (ExportEntry map in pcc.Exports.Where(e => e.ClassName == "BioStateEventMap" && !e.IsDefaultObject))
            {
                try
                {
                    foreach (var stateEvent in ObjectBinary.From<BioStateEventMap>(map).StateEvents)
                    {
                        writer.WriteLine(JsonSerializer.Serialize(new
                        {
                            kind = "event", id = stateEvent.ID, package = pair.Key,
                            elements = stateEvent.Elements.Select(x => new { type = x.GetType().Name, data = JsonSerializer.SerializeToElement(x, x.GetType(), Json) }),
                        }, Json));
                        ++count;
                    }
                }
                catch (Exception e)
                {
                    ++failed;
                    Console.Error.WriteLine($"{pair.Key}: {map.InstancedFullPath}: {e.GetType().Name}: {e.Message}");
                }
            }
        }
        Console.WriteLine($"{count} plot transitions, {failed} maps failed -> {outPath}");
        return failed > 0 || count == 0 ? 1 : 0;
    }
}
