// SPDX-License-Identifier: GPL-3.0-only
// mevr-rig dances <out.pcc> <regex> <source.pcc> [<source.pcc> ...] [--game LE3] [--dump]
//
// The clubs' dance animations in a package of ours (tools/dance-stage/README.md), from the player's own game files: every
// AnimSequence whose name matches <regex> in the sources (the club levels carry them as forced exports of BIOG_HMF_AM_A),
// copied with what it needs under one AnimSet of ours at the package's root, `<package>.Dances`, so the mod loads the whole
// set by DynamicLoadObject anywhere (the cabin never loads a club level). The set's bone tracks come from the sequences'
// BioAnimSetData (the sequences of one set share it). A sequence already copied (the same name from another source) is
// skipped. --dump prints the source set data's and the first sequence's properties.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Packages.CloningImportingAndRelinking;
using LegendaryExplorerCore.Unreal;

namespace Mevr.Rig;

internal static class Dances
{
    public static int Run(string[] args)
    {
        var positional = new List<string>();
        for (int i = 1; i < args.Length; ++i)
        {
            if (args[i] == "--game") { ++i; continue; }
            if (args[i].StartsWith("--", StringComparison.Ordinal)) continue;
            positional.Add(args[i]);
        }
        if (positional.Count < 3)
        {
            Console.Error.WriteLine("usage: mevr-rig dances <out.pcc> <regex> <source.pcc> [...] [--game LE3] [--dump]");
            return 2;
        }
        bool dump = args.Contains("--dump");
        if (args.Contains("--compare"))
        {
            // mevr-rig dances <ours.pcc> <regex> <source.pcc> --compare: each matching sequence's bytes in both.
            using var ours = MEPackageHandler.OpenMEPackage(positional[0], forceLoadFromDisk: true);
            using var theirs = MEPackageHandler.OpenMEPackage(positional[2], forceLoadFromDisk: true);
            var rx = new System.Text.RegularExpressions.Regex(positional[1], System.Text.RegularExpressions.RegexOptions.IgnoreCase);
            Console.WriteLine($"ours {ours.Game} flags {ours.Flags}; theirs {theirs.Game} flags {theirs.Flags}");
            foreach (var a in ours.Exports.Where(e => e.ClassName == "AnimSequence" && rx.IsMatch(e.ObjectName.Instanced)))
            {
                var b = theirs.Exports.FirstOrDefault(e => e.ClassName == "AnimSequence" && e.ObjectName.Instanced == a.ObjectName.Instanced);
                if (b == null) continue;
                byte[] ba = a.GetBinaryData(), bb = b.GetBinaryData();
                int firstDiff = Enumerable.Range(0, Math.Min(ba.Length, bb.Length)).FirstOrDefault(i => ba[i] != bb[i], -1);
                Console.WriteLine($"{a.ObjectName.Instanced}: data {a.DataSize}/{b.DataSize}, props end {a.propsEnd()}/{b.propsEnd()}, binary {ba.Length}/{bb.Length}, first difference {firstDiff}; objflags {a.ObjectFlags} / {b.ObjectFlags}; expflags {a.ExportFlags} / {b.ExportFlags}");
                Console.WriteLine($"  ours:   {BitConverter.ToString(ba.Take(48).ToArray())}");
                Console.WriteLine($"  theirs: {BitConverter.ToString(bb.Take(48).ToArray())}");
            }
            return 0;
        }
        string outPath = Path.GetFullPath(positional[0]);
        var regex = new System.Text.RegularExpressions.Regex(positional[1], System.Text.RegularExpressions.RegexOptions.IgnoreCase);
        Directory.CreateDirectory(Path.GetDirectoryName(outPath));
        File.Delete(outPath);
        using IMEPackage pcc = MEPackageHandler.CreateAndOpenPackage(outPath, Lex.Game, forceLoadFromDisk: true);
        ExportEntry set = ExportCreator.CreateExport(pcc, new NameReference("Dances", 0), "AnimSet", indexed: false);
        var copied = new Dictionary<string, ExportEntry>(StringComparer.OrdinalIgnoreCase);
        PropertyCollection setData = null;
        ExportEntry ourData = null;  // the set data, ported once as the set's child
        foreach (string source in positional.Skip(2))
        {
            using var package = MEPackageHandler.OpenMEPackage(source, forceLoadFromDisk: true);
            foreach (var e in package.Exports.Where(e => e.ClassName == "AnimSequence" && regex.IsMatch(e.ObjectName.Instanced)).ToList())
            {
                string name = e.ObjectName.Instanced;
                if (copied.ContainsKey(name)) continue;
                if (setData == null)
                {
                    var data = e.GetProperty<ObjectProperty>("m_pBioAnimSetData");
                    if (data != null && package.GetEntry(data.Value) is ExportEntry d)
                    {
                        setData = d.GetProperties();
                        if (dump)
                        {
                            Console.WriteLine($"  {d.InstancedFullPath} properties:");
                            foreach (var p in setData) Console.WriteLine($"    {p.Name.Instanced}: {Describe(p)}");
                            Console.WriteLine($"  {e.InstancedFullPath} properties:");
                            foreach (var p in e.GetProperties()) Console.WriteLine($"    {p.Name.Instanced}: {Describe(p)}");
                        }
                    }
                }
                // Nothing brought along by dependency: a dependency keeps its forced outer (a level's copy of BIOG_HMF_AM_A),
                // and that forced package crashed the game's loader when ours was loaded on its own (2026-11-26).
                var dataRef = e.GetProperty<ObjectProperty>("m_pBioAnimSetData");
                if (ourData == null && dataRef != null && package.GetEntry(dataRef.Value) is ExportEntry sourceData)
                {
                    EntryImporter.ImportAndRelinkEntries(EntryImporter.PortingOption.AddSingularAsChild, sourceData, pcc, null, true,
                        new RelinkerOptionsPackage { ImportExportDependencies = false }, out IEntry d2);
                    ourData = (ExportEntry)d2;
                    ourData.ExportFlags &= ~UnrealFlags.EExportFlags.ForcedExport;
                }
                var rop = new RelinkerOptionsPackage { ImportExportDependencies = false };
                EntryImporter.ImportAndRelinkEntries(EntryImporter.PortingOption.AddSingularAsChild, e, pcc, null, true, rop, out IEntry entry);
                var sequence = (ExportEntry)entry;
                sequence.ExportFlags &= ~UnrealFlags.EExportFlags.ForcedExport;
                var seqProps = sequence.GetProperties();
                seqProps.RemoveAll(x => x.Name.Instanced == "m_pBioAnimSetData");
                if (ourData != null) seqProps.Add(new ObjectProperty(ourData.UIndex, "m_pBioAnimSetData"));
                sequence.WriteProperties(seqProps);
                copied[name] = sequence;
                float length = sequence.GetProperty<FloatProperty>("SequenceLength")?.Value ?? 0f;
                Console.WriteLine($"  {name} ({length:F1} s) from {Path.GetFileName(source)}");
                foreach (var note in rop.RelinkReport) Console.WriteLine($"    relink: {note.Message}");
            }
        }
        if (copied.Count == 0)
        {
            Console.Error.WriteLine("no AnimSequence matched");
            return 1;
        }
        var cooked = UnrealFlags.EObjectFlags.Public | UnrealFlags.EObjectFlags.LoadForClient | UnrealFlags.EObjectFlags.LoadForServer
                     | UnrealFlags.EObjectFlags.LoadForEdit | UnrealFlags.EObjectFlags.Standalone;
        set.ObjectFlags |= cooked;
        foreach (var e in pcc.Exports.Where(x => x != set))
        {
            e.ObjectFlags |= UnrealFlags.EObjectFlags.Public | UnrealFlags.EObjectFlags.LoadForClient | UnrealFlags.EObjectFlags.LoadForServer | UnrealFlags.EObjectFlags.LoadForEdit;
        }
        var props = new PropertyCollection();
        if (setData != null)
        {
            // BioAnimSetData holds the AnimSet's own track fields (the set the club's BioDynamicAnimSet makes from it).
            foreach (string key in new[] { "TrackBoneNames", "UseTranslationBoneNames", "bAnimRotationOnly", "ForceMeshTranslationBoneNames", "PreviewSkelMeshName" })
            {
                var p = setData.FirstOrDefault(x => x.Name.Instanced == key);
                if (p != null) props.Add(p);
            }
        }
        var list = new ArrayProperty<ObjectProperty>("Sequences");
        foreach (var s in copied.Values) list.Add(new ObjectProperty(s.UIndex));
        props.Add(list);
        set.WriteProperties(props);
        pcc.Save();
        Console.WriteLine($"{outPath}: {copied.Count} dance(s) in {pcc.FileNameNoExtension}.Dances ({pcc.ExportCount} exports, {pcc.ImportCount} imports)" +
                          (setData == null ? "; NO BioAnimSetData found: the set has no bone tracks" : ""));
        return 0;
    }

    private static string Describe(Property p) => p is ArrayPropertyBase a ? $"array of {a.Count}" : p.ToString();
}
