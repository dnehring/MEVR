// SPDX-License-Identifier: MIT
// The continuity census (research/103, lane CENSUS1, 2026-11-29): the facts that say, from the game files alone, where the people
// of the sequels' conversations jump when a scene is drawn from the player's place (research/le2-conversations-in-world.md
// section 21: a line's start pose metres off the pawn, a facing set at once at a cut). `conversation-scan <BioGame> <out.jsonl>
// --pose-census --game LE2|LE3 [--only <file text>] [--threads n]` writes:
//   conversation  each BioConversation: its graph (entries and replies with their export ids and links, the speakers' tags, the
//                 starting list): which line can follow which
//   line          each line matinee a conversation node fires (BioSeqEvt_ConvNode -> SeqAct_Interp -> InterpData): its length,
//                 per actor (a track's m_nmFindActor) the gesture track (the starting pose set, animation and offset; each key's
//                 time, pose, gesture and transition sets and animations, rate, start and end offsets, blend times, weight and
//                 flags), the facing track (BioEvtSysTrackSetFacing: each key's time, stage node, orientation, whether it applies),
//                 the camera switches (BioEvtSysTrackSwitchCamera keys) and the director's cuts (InterpTrackDirector)
//   anim          each animation a line names, once per game (set, sequence): the cooked copy the conversation's own package
//                 carries (its Node_Data_Sequence's BioDynamicAnimSet KIS_DYN_<set>: m_nmOrigSetName and the AnimSequences, named
//                 <owner>.<set>_<sequence>; ME2 and ME3 cook a conversation's gestures into its _LOC_INT package so); its length,
//                 frames and rate; the pelvis's place in the animation's component space (God, Root, Pelvis composed: the space
//                 engine/ScenePose samples) and the body's heading (the Root's X axis, degrees) at about 10 Hz, the last frame exact
//   summary       counts, the animations named but not found, the bone chains seen
// tools/pose-census.py computes the pops. Reads only; everything it writes is game data (names, numbers): keep it out of the
// repository (scratch/pose-census/). `--pose-probe <regex>` lists every export and import whose path matches (where a set lives).
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Numerics;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.BinaryConverters;

namespace Mevr.ConversationScan;

internal static class PoseCensus
{
    static readonly JsonSerializerOptions Json = new() { NumberHandling = System.Text.Json.Serialization.JsonNumberHandling.AllowNamedFloatingPointLiterals };
    const double SampleHz = 10.0;

    // The base CookedPCConsole and every DLC's (or the one folder given).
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

    // English localisation only (the lines and their gestures live there), no sound, texture or startup packages.
    static bool Wanted(string file)
    {
        string upper = Path.GetFileNameWithoutExtension(file).ToUpperInvariant();
        if (upper.Contains("_LOC_")) return upper.EndsWith("_LOC_INT");
        return !(upper.EndsWith("_SND") || upper.StartsWith("TEXTURES") || upper.EndsWith("_T") || upper.StartsWith("STARTUP_"));
    }

    static PropertyCollection Props(ExportEntry e)
    {
        try { return e.GetProperties(); } catch { return null; }
    }

    static double R(double v, int digits = 3) => Math.Round(v, digits);

    public static int Probe(string root, string outPath, string pattern)
    {
        InspectionContext.Initialize();
        var hits = new ConcurrentBag<string>();
        var rx = new System.Text.RegularExpressions.Regex(pattern, System.Text.RegularExpressions.RegexOptions.IgnoreCase);
        Parallel.ForEach(Folders(root).SelectMany(f => Directory.GetFiles(f, "*.pcc")), new ParallelOptions { MaxDegreeOfParallelism = 6 }, file =>
        {
            try
            {
                using IMEPackage p = MEPackageHandler.UnsafePartialLoad(file, e => false);
                foreach (ExportEntry e in p.Exports.Where(e => rx.IsMatch(e.InstancedFullPath)))
                    hits.Add($"{Path.GetFileName(file)} {e.ClassName} {e.InstancedFullPath}");
                foreach (ImportEntry e in p.Imports.Where(e => rx.IsMatch(e.InstancedFullPath)))
                    hits.Add($"{Path.GetFileName(file)} import {e.ClassName} {e.InstancedFullPath}");
            }
            catch (Exception ex) { hits.Add($"ERR {Path.GetFileName(file)} {ex.Message}"); }
        });
        File.WriteAllLines(outPath, hits.OrderBy(h => h));
        Console.WriteLine($"{hits.Count} hits -> {outPath}");
        return 0;
    }

    public static int Run(string root, string outPath, string only, int threads)
    {
        InspectionContext.Initialize();
        try { Process.GetCurrentProcess().PriorityClass = ProcessPriorityClass.BelowNormal; } catch { }
        var started = Stopwatch.StartNew();
        var folders = Folders(root);
        var all = folders.SelectMany(f => Directory.GetFiles(f, "*.pcc").OrderBy(x => x)).Where(Wanted)
            .Where(f => only == null || Path.GetFileName(f).Contains(only, StringComparison.OrdinalIgnoreCase)).ToList();

        // Which packages hold a conversation, and where every AnimSequence is an export (a partial load: the tables only). A line's
        // package may import a gesture's sequence (ME2's English packages import DL_Idle that the other languages' export): it is
        // read from the first package that exports it (any language: a cooked copy of one sequence).
        var convFiles = new ConcurrentBag<string>();
        var sequenceAt = new ConcurrentDictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        var everyFile = folders.SelectMany(f => Directory.GetFiles(f, "*.pcc").OrderBy(x => x)).ToList();
        var wanted = new HashSet<string>(all, StringComparer.OrdinalIgnoreCase);
        var setDataAt = new ConcurrentDictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        // A sequence's track names and flags (its BioAnimSetData), read once from the package that exports them.
        var setDataCache = new ConcurrentDictionary<string, SetData>(StringComparer.OrdinalIgnoreCase);
        SetData ReadSetData(IMEPackage pcc, int uIndex)
        {
            IEntry entry = pcc.GetEntry(uIndex);
            if (entry == null) return null;
            if (setDataCache.TryGetValue(entry.InstancedFullPath, out SetData known)) return known;
            ExportEntry export = entry as ExportEntry;
            IMEPackage other = null;
            try
            {
                if (export == null && setDataAt.TryGetValue(entry.InstancedFullPath, out string file))
                {
                    other = MEPackageHandler.UnsafePartialLoad(file, e => e.ClassName == "BioAnimSetData");
                    export = other.Exports.FirstOrDefault(e => e.ClassName == "BioAnimSetData"
                        && string.Equals(e.InstancedFullPath, entry.InstancedFullPath, StringComparison.OrdinalIgnoreCase));
                }
                SetData data = null;
                if (export != null && Props(export) is { } sp)
                {
                    data = new SetData
                    {
                        Bones = sp.GetProp<ArrayProperty<NameProperty>>("TrackBoneNames")?.Select(n => n.Value.Instanced).ToList(),
                        RotationOnly = sp.GetProp<BoolProperty>("bAnimRotationOnly")?.Value == true,
                        RotationOnlySet = sp.GetProp<BoolProperty>("bAnimRotationOnly") != null,
                        TranslationBones = sp.GetProp<ArrayProperty<NameProperty>>("UseTranslationBoneNames")?.Select(n => n.Value.Instanced).ToList() ?? new List<string>(),
                    };
                }
                setDataCache.TryAdd(entry.InstancedFullPath, data);
                return data;
            }
            catch (Exception)
            {
                return null;
            }
            finally
            {
                other?.Dispose();
            }
        }
        Parallel.ForEach(everyFile, new ParallelOptions { MaxDegreeOfParallelism = Math.Max(1, threads) }, file =>
        {
            try
            {
                using IMEPackage p = MEPackageHandler.UnsafePartialLoad(file, e => false);
                bool conv = false;
                foreach (ExportEntry e in p.Exports)
                {
                    if (e.ClassName == "AnimSequence") sequenceAt.TryAdd(e.InstancedFullPath, file);
                    else if (e.ClassName == "BioAnimSetData") setDataAt.TryAdd(e.InstancedFullPath, file);
                    else if (e.ClassName == "BioConversation" && !e.IsDefaultObject) conv = true;
                }
                if (conv && wanted.Contains(file)) convFiles.Add(file);
            }
            catch (Exception ex)
            {
                Console.Error.WriteLine($"{Path.GetFileName(file)}: index: {ex.Message}");
            }
        });
        Console.Error.WriteLine($"index: {convFiles.Count} of {all.Count} packages hold conversations; {sequenceAt.Count} animation sequences in {everyFile.Count} packages, {started.Elapsed.TotalSeconds:0.0} s");
        var imported = new ConcurrentDictionary<string, (string set, string seq)>(StringComparer.OrdinalIgnoreCase);

        var output = new ConcurrentBag<string>();
        var animsDone = new ConcurrentDictionary<string, byte>(StringComparer.OrdinalIgnoreCase);
        var missing = new ConcurrentDictionary<string, byte>(StringComparer.OrdinalIgnoreCase);
        var chains = new ConcurrentDictionary<string, int>();
        var seenConv = new ConcurrentDictionary<string, byte>(StringComparer.OrdinalIgnoreCase);
        int conversations = 0, lineCount = 0, anims = 0, packages = 0, failed = 0;
        // Base folders first: a DLC's copy of a base conversation counts once.
        var ordered = convFiles.OrderBy(f => all.IndexOf(f)).ToList();
        Parallel.ForEach(ordered, new ParallelOptions { MaxDegreeOfParallelism = Math.Max(1, threads) }, file =>
        {
            string package = Path.GetFileNameWithoutExtension(file);
            string folder = Path.GetFileName(Path.GetDirectoryName(Path.GetDirectoryName(file)) ?? "");
            try
            {
                using IMEPackage pcc = InspectionContext.Open(file);
                // The package's gesture animations: each BioDynamicAnimSet's original set name and its sequences.
                var sets = new Dictionary<string, Dictionary<string, IEntry>>(StringComparer.OrdinalIgnoreCase);
                var setDataOf = new Dictionary<string, SetData>(StringComparer.OrdinalIgnoreCase);
                foreach (ExportEntry dyn in pcc.Exports.Where(e => e.ClassName is "BioDynamicAnimSet" or "AnimSet" && !e.IsDefaultObject))
                {
                    PropertyCollection dp = Props(dyn);
                    string set = dp?.GetProp<NameProperty>("m_nmOrigSetName")?.Value.Instanced;
                    if (string.IsNullOrEmpty(set) || set == "None") set = dyn.ObjectName.Instanced;
                    if (!sets.TryGetValue(set, out var seqs)) sets[set] = seqs = new Dictionary<string, IEntry>(StringComparer.OrdinalIgnoreCase);
                    if (ReadSetData(pcc, dp?.GetProp<ObjectProperty>("m_pBioAnimSetData")?.Value ?? 0) is { } setData) setDataOf.TryAdd(set, setData);
                    foreach (ObjectProperty s in dp?.GetProp<ArrayProperty<ObjectProperty>>("Sequences") ?? new ArrayProperty<ObjectProperty>("Sequences"))
                    {
                        IEntry entry = pcc.GetEntry(s.Value);
                        if (entry is ExportEntry seq)
                        {
                            string n = Props(seq)?.GetProp<NameProperty>("SequenceName")?.Value.Instanced ?? seq.ObjectName.Instanced;
                            seqs.TryAdd(n, seq);
                        }
                        else if (entry is ImportEntry imp && imp.ObjectName.Instanced.StartsWith(set + "_", StringComparison.OrdinalIgnoreCase))
                        {
                            // An import names the sequence <set>_<sequence> (its SequenceName is in the exporting package).
                            seqs.TryAdd(imp.ObjectName.Instanced.Substring(set.Length + 1), imp);
                        }
                    }
                }
                var needed = new HashSet<(string set, string seq)>();
                foreach (ExportEntry conv in pcc.Exports.Where(e => e.ClassName == "BioConversation" && !e.IsDefaultObject))
                {
                    if (!seenConv.TryAdd(conv.InstancedFullPath, 0)) continue;
                    Interlocked.Increment(ref conversations);
                    var record = Conversation(conv);
                    record["package"] = package;
                    record["folder"] = folder;
                    record["game"] = Program.GameName;
                    output.Add(JsonSerializer.Serialize(record, Json));
                    foreach (var line in Lines(pcc, conv, needed))
                    {
                        line["package"] = package;
                        line["conversation"] = conv.InstancedFullPath;
                        line["game"] = Program.GameName;
                        output.Add(JsonSerializer.Serialize(line, Json));
                        Interlocked.Increment(ref lineCount);
                    }
                }
                foreach (var (set, seqName) in needed)
                {
                    string key = set + "." + seqName;
                    if (animsDone.ContainsKey(key)) continue;
                    if (!sets.TryGetValue(set, out var seqs) || !seqs.TryGetValue(seqName, out IEntry entry))
                    {
                        missing.TryAdd(key, 0);
                        continue;
                    }
                    if (entry is not ExportEntry seq)
                    {
                        imported.TryAdd(entry.InstancedFullPath, (set, seqName));
                        continue;
                    }
                    var record = Anim(seq, set, seqName, chains,
                        ReadSetData(pcc, Props(seq)?.GetProp<ObjectProperty>("m_pBioAnimSetData")?.Value ?? 0) ?? setDataOf.GetValueOrDefault(set));
                    if (record == null)
                    {
                        missing.TryAdd(key + " (no data)", 0);
                        continue;
                    }
                    if (!animsDone.TryAdd(key, 0)) continue;
                    record["game"] = Program.GameName;
                    record["package"] = package;
                    output.Add(JsonSerializer.Serialize(record, Json));
                    Interlocked.Increment(ref anims);
                }
                Interlocked.Increment(ref packages);
            }
            catch (Exception ex)
            {
                Interlocked.Increment(ref failed);
                Console.Error.WriteLine($"{package}: {ex.GetType().Name}: {ex.Message}");
            }
        });
        // The imported sequences, from the first package that exports each.
        var importGroups = imported.Where(kv => !animsDone.ContainsKey(kv.Value.set + "." + kv.Value.seq))
            .GroupBy(kv => sequenceAt.TryGetValue(kv.Key, out string f) ? f : "").ToList();
        foreach (var kv in importGroups.Where(g => g.Key == "").SelectMany(g => g)) missing.TryAdd(kv.Value.set + "." + kv.Value.seq + " (imported, exported nowhere)", 0);
        Parallel.ForEach(importGroups.Where(g => g.Key != ""), new ParallelOptions { MaxDegreeOfParallelism = Math.Max(1, threads) }, group =>
        {
            try
            {
                using IMEPackage pcc = MEPackageHandler.UnsafePartialLoad(group.Key, e => e.ClassName is "AnimSequence" or "BioAnimSetData");
                var byPath = pcc.Exports.Where(e => e.ClassName == "AnimSequence").GroupBy(e => e.InstancedFullPath, StringComparer.OrdinalIgnoreCase)
                    .ToDictionary(g => g.Key, g => g.First(), StringComparer.OrdinalIgnoreCase);
                foreach (var kv in group)
                {
                    string key = kv.Value.set + "." + kv.Value.seq;
                    if (animsDone.ContainsKey(key)) continue;
                    if (!byPath.TryGetValue(kv.Key, out ExportEntry seq)) { missing.TryAdd(key, 0); continue; }
                    var record = Anim(seq, kv.Value.set, kv.Value.seq, chains, ReadSetData(pcc, Props(seq)?.GetProp<ObjectProperty>("m_pBioAnimSetData")?.Value ?? 0));
                    if (record == null) { missing.TryAdd(key + " (no data)", 0); continue; }
                    if (!animsDone.TryAdd(key, 0)) continue;
                    record["game"] = Program.GameName;
                    record["package"] = Path.GetFileNameWithoutExtension(group.Key);
                    record["imported"] = true;
                    output.Add(JsonSerializer.Serialize(record, Json));
                    Interlocked.Increment(ref anims);
                }
            }
            catch (Exception ex)
            {
                Console.Error.WriteLine($"{Path.GetFileName(group.Key)}: imported sequences: {ex.GetType().Name}: {ex.Message}");
            }
        });
        // An animation missing in one package may have been found in another.
        var stillMissing = missing.Keys.Where(k => !animsDone.ContainsKey(k.Split(' ')[0])).OrderBy(k => k).ToList();
        using (var writer = new StreamWriter(outPath))
        {
            foreach (string l in output) writer.WriteLine(l);
            writer.WriteLine(JsonSerializer.Serialize(new Dictionary<string, object>
            {
                ["kind"] = "summary", ["game"] = Program.GameName, ["packages"] = all.Count, ["conversationPackages"] = convFiles.Count,
                ["read"] = packages, ["failed"] = failed, ["conversations"] = conversations, ["lines"] = lineCount, ["animations"] = anims,
                ["missingCount"] = stillMissing.Count, ["missing"] = stillMissing.Take(400).ToList(),
                ["chains"] = new SortedDictionary<string, int>(chains),
                ["folders"] = folders.Select(f => Path.GetFileName(Path.GetDirectoryName(f) ?? f)).ToList(),
                ["seconds"] = R(started.Elapsed.TotalSeconds, 1),
            }, Json));
        }
        Console.WriteLine($"{packages} packages ({failed} failed): {conversations} conversations, {lineCount} lines, {anims} animations ({stillMissing.Count} named but not found) in {started.Elapsed.TotalSeconds:0} s -> {outPath}");
        return conversations == 0 ? 1 : 0;
    }

    // ---- The conversation's graph ---------------------------------------------------------------------------------------------

    static Dictionary<string, object> Conversation(ExportEntry export)
    {
        PropertyCollection props = Props(export);
        var entries = new List<object>();
        foreach (StructProperty node in props?.GetProp<ArrayProperty<StructProperty>>("m_EntryList") ?? new ArrayProperty<StructProperty>("m_EntryList"))
        {
            entries.Add(new Dictionary<string, object>
            {
                ["exportId"] = node.GetProp<IntProperty>("nExportID")?.Value ?? -1,
                ["speaker"] = node.GetProp<IntProperty>("nSpeakerIndex")?.Value ?? -1,
                ["listener"] = node.GetProp<IntProperty>("nListenerIndex")?.Value ?? -1,
                ["ambient"] = node.GetProp<BoolProperty>("bAmbient")?.Value == true,
                ["replies"] = node.GetProp<ArrayProperty<StructProperty>>("ReplyListNew")?.Select(r => r.GetProp<IntProperty>("nIndex")?.Value ?? -1).ToList() ?? new List<int>(),
            });
        }
        var replies = new List<object>();
        foreach (StructProperty node in props?.GetProp<ArrayProperty<StructProperty>>("m_ReplyList") ?? new ArrayProperty<StructProperty>("m_ReplyList"))
        {
            replies.Add(new Dictionary<string, object>
            {
                ["exportId"] = node.GetProp<IntProperty>("nExportID")?.Value ?? -1,
                ["type"] = node.GetProp<EnumProperty>("ReplyType")?.Value.Instanced ?? "REPLY_STANDARD",
                ["entries"] = node.GetProp<ArrayProperty<IntProperty>>("EntryList")?.Select(e => e.Value).ToList() ?? new List<int>(),
            });
        }
        return new Dictionary<string, object>
        {
            ["kind"] = "conversation",
            ["name"] = export.InstancedFullPath,
            ["speakers"] = (props?.GetProp<ArrayProperty<StructProperty>>("m_SpeakerList") ?? new ArrayProperty<StructProperty>("m_SpeakerList"))
                .Select(s => s.GetProp<NameProperty>("sSpeakerTag")?.Value.Instanced ?? "?").ToList(),
            ["starting"] = props?.GetProp<ArrayProperty<IntProperty>>("m_StartingList")?.Select(e => e.Value).ToList() ?? new List<int>(),
            ["entries"] = entries,
            ["replies"] = replies,
        };
    }

    // ---- The lines ------------------------------------------------------------------------------------------------------------

    static IEnumerable<ExportEntry> Outputs(IMEPackage pcc, ExportEntry op)
    {
        foreach (StructProperty link in Props(op)?.GetProp<ArrayProperty<StructProperty>>("OutputLinks") ?? new ArrayProperty<StructProperty>("OutputLinks"))
            foreach (StructProperty target in link.GetProp<ArrayProperty<StructProperty>>("Links") ?? new ArrayProperty<StructProperty>("Links"))
                if (pcc.GetEntry(target.GetProp<ObjectProperty>("LinkedOp")?.Value ?? 0) is ExportEntry next)
                    yield return next;
    }

    static IEnumerable<ExportEntry> DataOf(IMEPackage pcc, ExportEntry interp)
    {
        foreach (StructProperty link in Props(interp)?.GetProp<ArrayProperty<StructProperty>>("VariableLinks") ?? new ArrayProperty<StructProperty>("VariableLinks"))
        {
            if (!string.Equals(link.GetProp<StrProperty>("LinkDesc")?.Value, "Data", StringComparison.OrdinalIgnoreCase)) continue;
            foreach (ObjectProperty v in link.GetProp<ArrayProperty<ObjectProperty>>("LinkedVariables") ?? new ArrayProperty<ObjectProperty>("LinkedVariables"))
                if (pcc.GetEntry(v.Value) is ExportEntry d && d.ClassName == "InterpData")
                    yield return d;
        }
    }

    static List<Dictionary<string, object>> Lines(IMEPackage pcc, ExportEntry conv, HashSet<(string, string)> needed)
    {
        var result = new List<Dictionary<string, object>>();
        // The sequels' MatineeSequence; ME1's m_pEvtSystemSeq (its <conversation>_N.Node_Data_Sequence, the same shape inside).
        int seqIndex = Props(conv)?.GetProp<ObjectProperty>("MatineeSequence")?.Value ?? Props(conv)?.GetProp<ObjectProperty>("m_pEvtSystemSeq")?.Value ?? 0;
        if (pcc.GetEntry(seqIndex) is not ExportEntry sequence) return result;
        foreach (ExportEntry ev in pcc.Exports.Where(e => e.ClassName == "BioSeqEvt_ConvNode" && e.Parent == sequence))
        {
            int node = Props(ev)?.GetProp<IntProperty>("m_nNodeID")?.Value ?? -1;
            var visited = new HashSet<int>();
            var frontier = new List<ExportEntry> { ev };
            ExportEntry interp = null;
            for (int depth = 0; depth < 4 && interp == null && frontier.Count > 0; ++depth)
            {
                var next = new List<ExportEntry>();
                foreach (ExportEntry op in frontier)
                {
                    foreach (ExportEntry linked in Outputs(pcc, op).Where(e => visited.Add(e.UIndex)))
                    {
                        if (linked.ClassName == "SeqAct_Interp") { interp = linked; break; }
                        next.Add(linked);
                    }
                    if (interp != null) break;
                }
                frontier = next;
            }
            ExportEntry data = interp != null ? DataOf(pcc, interp).FirstOrDefault() : null;
            if (data == null) continue;
            result.Add(Line(pcc, node, data, needed));
        }
        return result;
    }

    static Dictionary<string, object> Line(IMEPackage pcc, int node, ExportEntry data, HashSet<(string, string)> needed)
    {
        PropertyCollection dp = Props(data);
        float length = dp?.GetProp<FloatProperty>("InterpLength")?.Value ?? 0;
        var gestures = new List<object>();
        var facings = new List<object>();
        var cameras = new List<object>();
        var cuts = new List<object>();
        foreach (ObjectProperty g in dp?.GetProp<ArrayProperty<ObjectProperty>>("InterpGroups") ?? new ArrayProperty<ObjectProperty>("InterpGroups"))
        {
            if (pcc.GetEntry(g.Value) is not ExportEntry group) continue;
            foreach (ObjectProperty t in Props(group)?.GetProp<ArrayProperty<ObjectProperty>>("InterpTracks") ?? new ArrayProperty<ObjectProperty>("InterpTracks"))
            {
                if (pcc.GetEntry(t.Value) is not ExportEntry track) continue;
                PropertyCollection tp = Props(track);
                if (tp == null) continue;
                bool disabled = tp.GetProp<BoolProperty>("bDisableTrack")?.Value == true;
                // Whom it acts on: the sequels' m_nmFindActor, ME1's sActorTag (no tag: the line's speaker, ME1's default).
                string actor = tp.GetProp<NameProperty>("m_nmFindActor")?.Value.Instanced;
                if (string.IsNullOrEmpty(actor) || actor == "None") actor = tp.GetProp<StrProperty>("sActorTag")?.Value;
                if (string.IsNullOrEmpty(actor) && track.ClassName.StartsWith("BioEvtSysTrack", StringComparison.Ordinal)) actor = "speaker";
                var times = (tp.GetProp<ArrayProperty<StructProperty>>("m_aTrackKeys") ?? new ArrayProperty<StructProperty>("m_aTrackKeys"))
                    .Select(k => (double)(k.GetProp<FloatProperty>("fTime")?.Value ?? 0)).ToList();
                switch (track.ClassName)
                {
                    case "BioEvtSysTrackGesture":
                    {
                        var keys = new List<object>();
                        var list = tp.GetProp<ArrayProperty<StructProperty>>("m_aGestures") ?? new ArrayProperty<StructProperty>("m_aGestures");
                        for (int i = 0; i < list.Count; ++i)
                        {
                            PropertyCollection k = list[i].Properties;
                            string N(string f) => k.GetProp<NameProperty>(f)?.Value.Instanced is { } v && v != "None" ? v : null;
                            double F(string f, double fallback) => k.GetProp<FloatProperty>(f)?.Value ?? fallback;
                            bool B(string f) => k.GetProp<BoolProperty>(f)?.Value == true;
                            var key = new Dictionary<string, object>
                            {
                                ["t"] = i < times.Count ? R(times[i]) : null,
                                ["poseSet"] = N("nmPoseSet"), ["pose"] = N("nmPoseAnim"),
                                ["gestureSet"] = N("nmGestureSet"), ["gesture"] = N("nmGestureAnim"),
                                ["transSet"] = N("nmTransitionSet"), ["trans"] = N("nmTransitionAnim"),
                                ["rate"] = R(F("fPlayRate", 1)), ["startOffset"] = R(F("fStartOffset", 0)), ["endOffset"] = R(F("fEndOffset", 0)),
                                ["blendIn"] = R(F("fStartBlendDuration", 0)), ["blendOut"] = R(F("fEndBlendDuration", 0)),
                                ["weight"] = R(F("fWeight", 1)), ["transBlend"] = R(F("fTransBlendTime", 0)),
                                ["oneShot"] = B("bOneShotAnim"), ["chain"] = B("bChainToPrevious"), ["untilNext"] = B("bPlayUntilNext"),
                                ["snap"] = B("bSnapToPose"), ["invalid"] = B("bInvalidData"), ["dynSets"] = B("bUseDynAnimSets"),
                                ["chained"] = (k.GetProp<ArrayProperty<StructProperty>>("aChainedGestures") ?? new ArrayProperty<StructProperty>("aChainedGestures")).Count,
                            };
                            keys.Add(key);
                            foreach ((string s, string a) in new[] { ("poseSet", "pose"), ("gestureSet", "gesture"), ("transSet", "trans") })
                                if (key[s] is string set && key[a] is string anim) needed.Add((set, anim));
                        }
                        string ss = tp.GetProp<NameProperty>("nmStartingPoseSet")?.Value.Instanced, sa = tp.GetProp<NameProperty>("nmStartingPoseAnim")?.Value.Instanced;
                        if (ss == "None") ss = null;
                        if (sa == "None") sa = null;
                        if (ss != null && sa != null) needed.Add((ss, sa));
                        gestures.Add(new Dictionary<string, object>
                        {
                            ["actor"] = actor, ["disabled"] = disabled, ["startSet"] = ss, ["startPose"] = sa,
                            ["startOffset"] = R(tp.GetProp<FloatProperty>("m_fStartPoseOffset")?.Value ?? 0),
                            ["eStartingPose"] = tp.GetProp<EnumProperty>("eStartingPose")?.Value.Instanced,
                            ["keys"] = keys,
                        });
                        break;
                    }
                    case "BioEvtSysTrackSetFacing":
                    {
                        var list = tp.GetProp<ArrayProperty<StructProperty>>("m_aFacingKeys") ?? new ArrayProperty<StructProperty>("m_aFacingKeys");
                        var keys = new List<object>();
                        for (int i = 0; i < list.Count; ++i)
                        {
                            PropertyCollection k = list[i].Properties;
                            keys.Add(new Dictionary<string, object>
                            {
                                ["t"] = i < times.Count ? R(times[i]) : null,
                                ["node"] = k.GetProp<NameProperty>("nmStageNode")?.Value.Instanced,
                                ["ori"] = R(k.GetProp<FloatProperty>("fOrientation")?.Value ?? 0),
                                ["apply"] = k.GetProp<BoolProperty>("bApplyOrientation")?.Value == true,
                                ["current"] = k.GetProp<EnumProperty>("eCurrentStageNode")?.Value.Instanced,
                            });
                        }
                        facings.Add(new Dictionary<string, object> { ["actor"] = actor, ["disabled"] = disabled, ["keys"] = keys });
                        break;
                    }
                    case "BioEvtSysTrackSwitchCamera":
                    {
                        var list = tp.GetProp<ArrayProperty<StructProperty>>("m_aCameras") ?? new ArrayProperty<StructProperty>("m_aCameras");
                        for (int i = 0; i < list.Count && i < times.Count; ++i)
                        {
                            PropertyCollection k = list[i].Properties;
                            string cam = k.GetProp<NameProperty>("nmStageSpecificCam")?.Value.Instanced;
                            cameras.Add(new Dictionary<string, object>
                            {
                                ["t"] = R(times[i]), ["cam"] = cam == "None" ? null : cam, ["disabled"] = disabled,
                                ["standard"] = k.GetProp<EnumProperty>("eStandardCamera")?.Value.Instanced,
                            });
                        }
                        break;
                    }
                    case "InterpTrackDirector":
                        foreach (StructProperty c in tp.GetProp<ArrayProperty<StructProperty>>("CutTrack") ?? new ArrayProperty<StructProperty>("CutTrack"))
                            cuts.Add(R(c.GetProp<FloatProperty>("Time")?.Value ?? 0));
                        break;
                }
            }
        }
        return new Dictionary<string, object>
        {
            ["kind"] = "line", ["node"] = node, ["data"] = data.InstancedFullPath, ["length"] = R(length),
            ["gestures"] = gestures, ["facings"] = facings, ["cameras"] = cameras, ["cuts"] = cuts,
        };
    }

    // ---- The animations -------------------------------------------------------------------------------------------------------

    static Matrix4x4 Local(Quaternion q, Vector3 t) => Matrix4x4.CreateFromQuaternion(Quaternion.Normalize(q)) * Matrix4x4.CreateTranslation(t);

    sealed class SetData
    {
        public List<string> Bones;
        public bool RotationOnly;
        public bool RotationOnlySet;
        public List<string> TranslationBones;
    }

    static Dictionary<string, object> Anim(ExportEntry seq, string set, string name, ConcurrentDictionary<string, int> chains, SetData setData)
    {
        AnimSequence bin;
        try
        {
            bin = ObjectBinary.From<AnimSequence>(seq);
            bin.DecompressAnimationData();
        }
        catch (Exception)
        {
            return null;
        }
        if (bin.RawAnimationData is not { Count: > 0 } raw || bin.Bones == null || bin.Bones.Count != raw.Count) return null;
        var bones = bin.Bones;
        // The sequence's own BioAnimSetData may sit in another package (Legendary Explorer then names its tracks "???"): the dynamic
        // set's, when it has as many tracks.
        if (bones.All(b => b == "???") && setData?.Bones != null && setData.Bones.Count == bones.Count) bones = setData.Bones;
        int Find(string n) => bones.FindIndex(b => string.Equals(b, n, StringComparison.OrdinalIgnoreCase));
        // The chain from the component to the pelvis: the rigs' God -> Root -> Pelvis (research/103: every rig of the census carries
        // these names or a subset; a link the animation has no track for is taken at rest: identity).
        int god = Find("God"), root = Find("Root"), pelvis = Find("Pelvis");
        var chain = new List<int>();
        foreach (int i in new[] { god, root, pelvis }) if (i >= 0) chain.Add(i);
        if (chain.Count == 0) chain.Add(0);
        int heading = root >= 0 ? root : chain[0];
        chains.AddOrUpdate(string.Join(">", chain.Select(i => bones[i])), 1, (_, n) => n + 1);
        int frames = Math.Max(1, bin.NumFrames);
        double length = bin.SequenceLength;
        double fps = length > 0 && frames > 1 ? (frames - 1) / length : 30.0;
        int step = Math.Max(1, (int)Math.Round(fps / SampleHz));
        var at = new List<int>();
        for (int f = 0; f < frames; f += step) at.Add(f);
        if (at[^1] != frames - 1) at.Add(frames - 1);
        Vector3 Pos(int track, int f) => raw[track].Positions is { Count: > 0 } p ? p[Math.Min(f, p.Count - 1)] : Vector3.Zero;
        Quaternion Rot(int track, int f) => raw[track].Rotations is { Count: > 0 } r ? r[Math.Min(f, r.Count - 1)] : Quaternion.Identity;
        var pelvisAt = new List<double>();
        var headingAt = new List<double>();
        // Each chain link's own (parent-space) translation and rotation at every sample (research/103 section 10, lane CENSUS2): the
        // census recomposes the pelvis with a mesh's reference translations where the set takes only rotations (bAnimRotationOnly,
        // BioAnimSetData's class default) and the link isn't the root track or one of the set's UseTranslationBoneNames.
        var linksAt = new List<double>();
        foreach (int f in at)
        {
            Matrix4x4 m = Matrix4x4.Identity;
            Matrix4x4 head = Matrix4x4.Identity;
            foreach (int i in chain)
            {
                m = Local(Rot(i, f), Pos(i, f)) * m;
                if (i == heading) head = m;
                Vector3 lp = Pos(i, f);
                Quaternion lq = Quaternion.Normalize(Rot(i, f));
                linksAt.AddRange(new[] { R(lp.X, 1), R(lp.Y, 1), R(lp.Z, 1), R(lq.X, 4), R(lq.Y, 4), R(lq.Z, 4), R(lq.W, 4) });
            }
            pelvisAt.Add(R(m.M41, 1));
            pelvisAt.Add(R(m.M42, 1));
            pelvisAt.Add(R(m.M43, 1));
            // The body's heading: where the heading bone's X axis points, flat (its Y axis when X stands upright).
            double hx = head.M11, hy = head.M12;
            if (Math.Sqrt(hx * hx + hy * hy) < 0.5) { hx = head.M21; hy = head.M22; }
            headingAt.Add(R(Math.Atan2(hy, hx) * 180.0 / Math.PI, 1));
        }
        // Each chain link's own (parent-space) translation and rotation at the first and the last frame: which link carries an
        // offset (research/103 "The chain": the root's, God's, may be the engine's to discard).
        List<object> Links(int f) => chain.Select(i =>
        {
            Vector3 p = Pos(i, f);
            Quaternion q = Quaternion.Normalize(Rot(i, f));
            return (object)new[] { R(p.X, 1), R(p.Y, 1), R(p.Z, 1), R(q.X, 4), R(q.Y, 4), R(q.Z, 4), R(q.W, 4) };
        }).ToList();
        return new Dictionary<string, object>
        {
            ["links"] = new Dictionary<string, object> { ["first"] = Links(0), ["last"] = Links(frames - 1) },
            ["kind"] = "anim", ["set"] = set, ["seq"] = name, ["path"] = seq.InstancedFullPath, ["length"] = R(length), ["frames"] = frames,
            ["rateScale"] = R(bin.RateScale), ["fps"] = R(fps), ["step"] = step,
            ["chain"] = chain.Select(i => bones[i]).ToList(), ["tracks"] = bones.Count, ["track0"] = bones[0],
            // UE3's AnimSet flag: only the rotations played (each bone's translation the mesh's own, the root's excepted) but for
            // the bones named; the census reads every chain link's translation from the animation (research/103 "What is left").
            ["rotationOnly"] = setData?.RotationOnly ?? false, ["translationBones"] = setData?.TranslationBones ?? new List<string>(),
            // Whether the set's BioAnimSetData serializes bAnimRotationOnly at all (absent: the class default's, true on ME2).
            ["rotationOnlySet"] = setData?.RotationOnlySet ?? false,
            ["pelvis"] = pelvisAt, ["heading"] = headingAt, ["linksAt"] = linksAt,
        };
    }
}
