// SPDX-License-Identifier: GPL-3.0-only
// Every LE1 conversation from the game's packages, without running the game (research/59 "The scan"): one JSON line per
//   conversation   a BioConversation (the _LOC_INT packages hold them): its lines, speakers, camera intimacy, GUI styles, and its
//                  graph (the start entries, each entry's ambient flag, speaker and replies, each reply's type and entries), so
//                  the scan can tell a chain (a play that never reaches a wheel) from a conversation (research/59 "Flowing
//                  conversations")
//   start          a BioSeqAct_StartConversation in a level's script: which conversation, its owner (the actor the conversation
//                  belongs to: its class and, when it is placed in the level, its Location) and its stage (a BioStage: the marks
//                  the game puts the actors on, and the stage's cameras) or none (the actors stay where they stand); the launcher
//                  (tools/conversation-launch.ps1) opens the level, streams the chunk in and stands Shepard by the owner
//   volume         a BioTriggerStream (a streaming volume) and its states: the chunks each shows and loads, the world streaming
//                  state it needs (StateName; None is the plain touch) and the chunk it applies in; the catalogue says per start
//                  whether a touch shows its chunk or which named state the plot would set (mevr stream state <name> on)
//   level          a persistent level's streaming list (its WorldInfo's StreamingLevels: the packages it can stream in), so the
//                  catalogue names the level to open for a start by what the game streams, not by the package's name (the
//                  medical bay's wake-up scene, BIOA_NOR10_07wake_DSG, is streamed by the Citadel's BIOA_STA00)
//   vo             a BioSeqAct_FaceOnlyVO in a level's script: lines of a conversation played as voice-over, with no conversation
//                  mode (a squadmate's remark on foot, radio chatter, the lines under an animated cutscene: Saren and
//                  Benezia after Eden Prime are an ANIMCUTSCENE sequence with such actions); the sweep's predictions tell
//                  these from the conversations a level starts
//   teleport       a SeqAct_Teleport: its targets' variable classes and its destination's place
//   event          the player used something or touched a trigger: the event and its originator's place
//   matinee        every SeqAct_Interp of a level script, with its groups and tracks, whatever starts it
//   trigger        a trigger or trigger volume placed in a level (any class named *Trigger*, the streaming volumes too): its
//                  class and place, so the sweep's predictions can say which conversations play within a walk of one (the
//                  mod refuses a walk step that would change which triggers Shepard overlaps; research/69 item 5)
//   cinematic      a SeqAct_Interp a conversation node fires in a level's script (BioSeqEvt_ConvNode -> ... -> the matinee):
//                  its groups and tracks, so authored camera cuts (a director track) and actor moves (move tracks) show
// Reads only; writes nothing into the game. Its output is game data: keep it out of the repository.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text.Json;
using System.Threading.Tasks;
using LegendaryExplorerCore;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Unreal;

namespace Mevr.ConversationScan;

internal static class Scan
{
    public static int Run(string cooked, string outPath, string only)
    {
        InspectionContext.Initialize();
        var files = Directory.GetFiles(cooked, "*.pcc").OrderBy(f => f).Where(f => Wanted(Path.GetFileNameWithoutExtension(f)));
        if (only != null)
        {
            files = files.Where(f => Path.GetFileName(f).Contains(only, StringComparison.OrdinalIgnoreCase));
        }
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        int packages = 0, lines = 0, failed = 0;
        using var writer = new StreamWriter(outPath);
        foreach (string file in files)
        {
            string package = Path.GetFileNameWithoutExtension(file);
            try
            {
                using IMEPackage pcc = InspectionContext.Open(file);
                string packageHash = null;
                if (InspectionContext.IsSequel)
                {
                    using var bytes = File.OpenRead(file);
                    packageHash = Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();
                }
                ++packages;
                foreach (ExportEntry export in pcc.Exports)
                {
                    Dictionary<string, object> record = export.ClassName switch
                    {
                        "BioConversation" => seen.Add((InspectionContext.IsSequel ? package + ":" : "") + export.InstancedFullPath) ? Conversation(pcc, export) : null,
                        "BioEvtSysTrackInterrupt" when InspectionContext.IsSequel => Le2Inspection.Interrupt(pcc, export),
                        "BioSeqAct_StartConversation" => Start(pcc, export),
                        // ME2's level scripts start most staged conversations with their own action (Tali's meeting at Freedom's
                        // Progress): the same Conv, Owner and Stage links (research/le2-conversations-in-world.md).
                        "SFXSeqAct_StartConversation" when InspectionContext.IsSequel => Start(pcc, export),
                        "BioSeqEvt_ConvNode" => Cinematic(pcc, export),
                        "BioTriggerStream" => Volume(export),
                        "BioSeqAct_FaceOnlyVO" => VoiceOver(pcc, export),
                        "SeqAct_Interp" => LevelMatinee(pcc, export),
                        "SeqAct_Teleport" => Teleport(pcc, export),
                        "BioSeqEvt_OnPlayerActivate" or "SeqEvent_Touch" or "SeqEvent_Used" => Event(pcc, export),
                        "BioWorldInfo" or "WorldInfo" => Level(pcc, export),
                        _ => null,
                    };
                    if (record != null)
                    {
                        record["package"] = package;
                        if (InspectionContext.IsSequel)
                        {
                            record["game"] = Program.GameName;
                            record["packageSha256"] = packageHash;
                            record["packageFile"] = Path.GetFullPath(file);
                            record["exportIndex"] = export.UIndex;
                        }
                        writer.WriteLine(JsonSerializer.Serialize(record));
                        ++lines;
                    }
                    if (export.ClassName.Contains("Trigger", StringComparison.OrdinalIgnoreCase) && export.Parent?.ClassName == "Level"
                        && export.GetProperties().GetProp<StructProperty>("Location") is { } triggerAt)
                    {
                        var trigger = new Dictionary<string, object>
                        {
                            ["kind"] = "trigger", ["name"] = export.InstancedFullPath, ["class"] = export.ClassName, ["package"] = package,
                            ["at"] = new[] { triggerAt.GetProp<FloatProperty>("X")?.Value ?? 0, triggerAt.GetProp<FloatProperty>("Y")?.Value ?? 0, triggerAt.GetProp<FloatProperty>("Z")?.Value ?? 0 },
                        };
                        if (InspectionContext.IsSequel)
                        {
                            trigger["game"] = Program.GameName;
                            trigger["packageSha256"] = packageHash;
                            trigger["packageFile"] = Path.GetFullPath(file);
                            trigger["exportIndex"] = export.UIndex;
                        }
                        writer.WriteLine(JsonSerializer.Serialize(trigger));
                        ++lines;
                    }
                    // A placed person (research/98, the scene ledger): its tag and place, so the offline predictor finds a
                    // conversation's speakers where the level stands them (the scan's start knows only the owner's place).
                    if (export.Parent?.ClassName == "Level" && (export.ClassName.Contains("Pawn", StringComparison.OrdinalIgnoreCase)
                        || export.ClassName.Contains("StuntActor", StringComparison.OrdinalIgnoreCase)) && !export.IsDefaultObject
                        && export.GetProperties() is { } pawnProps && pawnProps.GetProp<StructProperty>("Location") is { } pawnAt)
                    {
                        var pawn = new Dictionary<string, object>
                        {
                            ["kind"] = "pawn", ["name"] = export.InstancedFullPath, ["class"] = export.ClassName, ["package"] = package,
                            ["tag"] = pawnProps.GetProp<NameProperty>("Tag")?.Value.Instanced,
                            ["at"] = new[] { pawnAt.GetProp<FloatProperty>("X")?.Value ?? 0, pawnAt.GetProp<FloatProperty>("Y")?.Value ?? 0, pawnAt.GetProp<FloatProperty>("Z")?.Value ?? 0 },
                            ["yaw"] = (pawnProps.GetProp<StructProperty>("Rotation")?.GetProp<IntProperty>("Yaw")?.Value ?? 0) * 360.0 / 65536.0,
                        };
                        if (InspectionContext.IsSequel) pawn["game"] = Program.GameName;
                        writer.WriteLine(JsonSerializer.Serialize(pawn));
                        ++lines;
                    }
                }
            }
            catch (Exception e)
            {
                ++failed;
                Console.Error.WriteLine($"{package}: {e.GetType().Name}: {e.Message}");
            }
            if (packages % 200 == 0)
            {
                Console.Error.WriteLine($"{packages} packages, {lines} records");
            }
        }
        Console.WriteLine($"{packages} packages read ({failed} failed), {lines} records -> {outPath}");
        return failed > 0 || (InspectionContext.IsSequel && lines == 0) ? 1 : 0;
    }

    // Conversations live in the English localised packages; starts, stages and matinees in the levels' own. The other
    // languages, the sound, art, lighting and texture packages hold none of them. (The placeables' packages, _PLC, do:
    // Ilos's archive door starts its conversation from BIOA_LOS40_01_PLC; they were skipped until 2026-11-09.)
    private static bool Wanted(string name)
    {
        string upper = name.ToUpperInvariant();
        if (upper.Contains("_LOC_"))
        {
            return upper.EndsWith("_LOC_INT");
        }
        return !(upper.EndsWith("_SND") || upper.EndsWith("_ART") || upper.EndsWith("_LIGHT") || upper.StartsWith("TEXTURES"));
    }

    // Preserve array positions, including duplicate and unresolved slots. Dialogue
    // graph indices refer to these slots, not the order actors appear in the level.
    internal static List<string> SpeakerTags(PropertyCollection props)
    {
        if (props?.GetProp<ArrayProperty<NameProperty>>("m_aSpeakerList") is { } names)
            return names.Select(n => n.Value.Instanced).ToList();
        return props?.GetProp<ArrayProperty<StructProperty>>("m_SpeakerList")
            ?.Select(s => s.GetProp<NameProperty>("sSpeakerTag")?.Value.Instanced ?? "?").ToList() ?? new List<string>();
    }

    private static Dictionary<string, object> Conversation(IMEPackage pcc, ExportEntry export)
    {
        PropertyCollection props = export.GetProperties();
        var entries = props.GetProp<ArrayProperty<StructProperty>>("m_EntryList");
        var replies = props.GetProp<ArrayProperty<StructProperty>>("m_ReplyList");
        var intimacy = new SortedDictionary<int, int>();
        var styles = new SortedDictionary<string, int>();
        int ambient = 0, unskippable = 0;
        // The graph itself, for the opening run and the wheels (research/59 "Flowing conversations"): each entry's ambient flag,
        // speaker and the replies it offers; each reply's type (REPLY_STANDARD and REPLY_DIALOGEND show the wheel,
        // REPLY_AUTOCONTINUE goes on by itself), ambient flag and the entries it leads to.
        var nodes = new List<Dictionary<string, object>>();
        var replyNodes = new List<Dictionary<string, object>>();
        foreach (StructProperty node in entries ?? new ArrayProperty<StructProperty>("m_EntryList"))
        {
            int camera = node.GetProp<IntProperty>("nCameraIntimacy")?.Value ?? -1;
            intimacy[camera] = intimacy.GetValueOrDefault(camera) + 1;
            string style = node.GetProp<EnumProperty>("eGUIStyle")?.Value.Instanced ?? "?";
            styles[style] = styles.GetValueOrDefault(style) + 1;
            bool isAmbient = node.GetProp<BoolProperty>("bAmbient")?.Value == true;
            ambient += isAmbient ? 1 : 0;
            unskippable += node.GetProp<BoolProperty>("bSkippable")?.Value == false ? 1 : 0;
            nodes.Add(new Dictionary<string, object>
            {
                ["ambient"] = isAmbient,
                ["nonText"] = node.GetProp<BoolProperty>("bNonTextLine")?.Value == true,
                ["speaker"] = node.GetProp<IntProperty>("nSpeakerIndex")?.Value ?? -1,
                // Who the line is said to (research/69 item 7, seats for the pairs): its index as the speaker's (-1 the owner, 0.. m_SpeakerList).
                ["listener"] = node.GetProp<IntProperty>("nListenerIndex")?.Value ?? -1,
                ["text"] = node.GetProp<IntProperty>("srText")?.Value ?? 0,
                ["conditional"] = node.GetProp<IntProperty>("nConditionalFunc")?.Value ?? -1,  // -1: none (a start entry always eligible)
                // What the id is (research/69 item 12): bFireConditional set, a conditional function (BioAutoConditionals.F<id> in
                // PlotManager.pcc) called with the parameter; clear, the plot flag <id> checked against the parameter (1 set, 0 clear).
                ["fireConditional"] = node.GetProp<BoolProperty>("bFireConditional")?.Value == true,
                ["conditionalParam"] = node.GetProp<IntProperty>("nConditionalParam")?.Value ?? 0,
                // The line's plot effects (research/69 item 1): the state transition it runs when it starts, and the Kismet
                // conversation-node event it fires (nScriptIndex into m_ScriptList; -1 none).
                ["transition"] = node.GetProp<IntProperty>("nStateTransition")?.Value ?? -1,
                ["script"] = node.GetProp<IntProperty>("nScriptIndex")?.Value ?? -1,
                ["replies"] = node.GetProp<ArrayProperty<StructProperty>>("ReplyListNew")?.Select(r => r.GetProp<IntProperty>("nIndex")?.Value ?? -1).ToList()
                              ?? new List<int>(),
            });
            if (InspectionContext.IsSequel) Le2Inspection.ExtendNode(nodes[^1], node.Properties, true);
        }
        foreach (StructProperty node in replies ?? new ArrayProperty<StructProperty>("m_ReplyList"))
        {
            replyNodes.Add(new Dictionary<string, object>
            {
                ["type"] = node.GetProp<EnumProperty>("ReplyType")?.Value.Instanced ?? "REPLY_STANDARD",
                ["listener"] = node.GetProp<IntProperty>("nListenerIndex")?.Value ?? -1,
                ["ambient"] = node.GetProp<BoolProperty>("bAmbient")?.Value == true,
                ["nonText"] = node.GetProp<BoolProperty>("bNonTextLine")?.Value == true,
                ["text"] = node.GetProp<IntProperty>("srText")?.Value ?? 0,
                ["conditional"] = node.GetProp<IntProperty>("nConditionalFunc")?.Value ?? -1,
                ["fireConditional"] = node.GetProp<BoolProperty>("bFireConditional")?.Value == true,
                ["conditionalParam"] = node.GetProp<IntProperty>("nConditionalParam")?.Value ?? 0,
                ["transition"] = node.GetProp<IntProperty>("nStateTransition")?.Value ?? -1,
                ["script"] = node.GetProp<IntProperty>("nScriptIndex")?.Value ?? -1,
                ["entries"] = node.GetProp<ArrayProperty<IntProperty>>("EntryList")?.Select(e => e.Value).ToList() ?? new List<int>(),
            });
            if (InspectionContext.IsSequel) Le2Inspection.ExtendNode(replyNodes[^1], node.Properties, false);
        }
        var result = new Dictionary<string, object>
        {
            ["kind"] = "conversation",
            ["name"] = export.InstancedFullPath,
            ["entries"] = entries?.Count ?? 0,
            ["replies"] = replies?.Count ?? 0,
            ["speakers"] = SpeakerTags(props),
            ["intimacy"] = intimacy.ToDictionary(p => p.Key.ToString(), p => p.Value),
            ["styles"] = styles,
            ["ambient"] = ambient,
            ["unskippable"] = unskippable,
            ["starting"] = props.GetProp<ArrayProperty<IntProperty>>("m_StartingList")?.Select(e => e.Value).ToList() ?? new List<int>(),
            ["nodes"] = nodes,
            ["replyNodes"] = replyNodes,
        };
        if (InspectionContext.IsSequel)
            result["matineeSequence"] = Le2Inspection.Identity(pcc.GetEntry(props.GetProp<ObjectProperty>("MatineeSequence")?.Value ?? 0));
        return result;
    }

    private static Dictionary<string, object> Start(IMEPackage pcc, ExportEntry export)
    {
        PropertyCollection props = export.GetProperties();
        IEntry conv = pcc.GetEntry(props.GetProp<ObjectProperty>("Conv")?.Value ?? 0);
        var record = new Dictionary<string, object>
        {
            ["kind"] = "start",
            ["path"] = export.InstancedFullPath,
            ["conv"] = conv?.InstancedFullPath,
            ["comment"] = props.GetProp<ArrayProperty<StrProperty>>("m_aObjComment")?.FirstOrDefault()?.Value,
        };
        if (InspectionContext.IsSequel)
        {
            record["startClass"] = export.ClassName;
            // The start under black (research/le3-conversations-in-world.md 5.4: ME3's start action's m_bBlackOut / m_bFadeIn): the
            // opening is a cut (cw::OpeningFacts::coveredByBlack).
            if (props.GetProp<BoolProperty>("m_bBlackOut")?.Value == true) record["blackOut"] = true;
            if (props.GetProp<BoolProperty>("m_bFadeIn")?.Value == true) record["fadeIn"] = true;
            if (props.GetProp<BoolProperty>("m_bNoGestures")?.Value == true) record["noGestures"] = true;
        }
        foreach (ExportEntry variable in Linked(pcc, props, "Owner"))
        {
            // The owner link is a SeqVar_Object (its ObjValue the actor) or a SeqVar_Player / a named variable (found at run time).
            PropertyCollection vp = variable.GetProperties();
            ExportEntry owner = pcc.GetEntry(vp.GetProp<ObjectProperty>("ObjValue")?.Value ?? 0) as ExportEntry;
            record["ownerVar"] = variable.ClassName;
            if (vp.GetProp<NameProperty>("m_sObjectTagToFind") is { } findTag)
            {
                record["ownerTag"] = findTag.Value.Instanced;  // BioSeqVar_ObjectFindByTag: the actor by its Tag at run time
            }
            if (owner == null)
            {
                continue;
            }
            record["owner"] = owner.InstancedFullPath;
            record["ownerClass"] = owner.ClassName;
            PropertyCollection op = owner.GetProperties();
            if (op.GetProp<StructProperty>("Location") is { } at)
            {
                record["ownerAt"] = new[] { at.GetProp<FloatProperty>("X")?.Value ?? 0, at.GetProp<FloatProperty>("Y")?.Value ?? 0, at.GetProp<FloatProperty>("Z")?.Value ?? 0 };
            }
            if (op.GetProp<StructProperty>("Rotation") is { } rot)
            {
                record["ownerYaw"] = (rot.GetProp<IntProperty>("Yaw")?.Value ?? 0) * 360.0 / 65536.0;
            }
            if (op.GetProp<NameProperty>("Tag") is { } tag)
            {
                record["ownerTag"] = tag.Value.Instanced;
            }
        }
        // What leads to this start in the level's script (research/69, "fire a scene from its own event"): the nearest event
        // upstream of it, the first action behind that event (firing that one plays the script as authored: plot checks,
        // streaming states, teleports, matinees, then this start) and the classes of everything in between.
        if (Upstream(pcc, export) is { } via)
        {
            record["via"] = via;
        }
        foreach (ExportEntry variable in Linked(pcc, props, "Stage"))
        {
            ExportEntry stage = pcc.GetEntry(variable.GetProperties().GetProp<ObjectProperty>("ObjValue")?.Value ?? 0) as ExportEntry;
            if (stage == null)
            {
                continue;
            }
            PropertyCollection stageProps = stage.GetProperties();
            record["stage"] = stage.InstancedFullPath;
            record["stageType"] = pcc.GetEntry(stageProps.GetProp<ObjectProperty>("Type")?.Value ?? 0)?.InstancedFullPath;
            record["stageCameras"] = stageProps.GetProp<ArrayProperty<StructProperty>>("m_CameraCustomList")?.Count ?? 0;
            if (stageProps.GetProp<StructProperty>("Location") is { } stageAt)
            {
                record["stageAt"] = new[] { stageAt.GetProp<FloatProperty>("X")?.Value ?? 0, stageAt.GetProp<FloatProperty>("Y")?.Value ?? 0, stageAt.GetProp<FloatProperty>("Z")?.Value ?? 0 };
                double yaw = (stageProps.GetProp<StructProperty>("Rotation")?.GetProp<IntProperty>("Yaw")?.Value ?? 0) * 360.0 / 65536.0;
                record["stageYaw"] = yaw;
                if (StageNodes(pcc, stage, stageProps, stageAt, yaw) is { Count: > 0 } nodes)
                {
                    record["stageNodes"] = nodes;
                }
            }
        }
        return record;
    }

    // The stage's marks in the world (research/98, the scene ledger): a stage type's mesh (BioStageType.m_Mesh, a skeletal mesh in
    // the level's package) is a skeleton whose bones are the nodes the game puts the conversation's actors on. Each bone's rest
    // place in the mesh's space (the rig tools' rule: P_b = P_p + W_p(t_b)), turned by the stage's yaw, scaled by its DrawScale
    // and moved to its Location. Empty when the mesh is an import (another package holds it) or not a skeletal mesh.
    private static List<Dictionary<string, object>> StageNodes(IMEPackage pcc, ExportEntry stage, PropertyCollection stageProps,
        StructProperty stageAt, double yawDeg)
    {
        var nodes = new List<Dictionary<string, object>>();
        try
        {
            var type = pcc.GetEntry(stageProps.GetProp<ObjectProperty>("Type")?.Value ?? 0) as ExportEntry;
            var mesh = type == null ? null : pcc.GetEntry(type.GetProperties().GetProp<ObjectProperty>("m_Mesh")?.Value ?? 0) as ExportEntry;
            // ME3's stages have no stage type (research/115): the stage's own mesh component (m_pMeshComp) names the skeleton, on the
            // instance or on its archetype (the stage's archetype package, cooked into the level's file).
            mesh ??= ComponentMesh(pcc, stage, stageProps);
            if (mesh == null || mesh.ClassName != "SkeletalMesh")
            {
                return nodes;
            }
            var bin = LegendaryExplorerCore.Unreal.BinaryConverters.ObjectBinary.From<LegendaryExplorerCore.Unreal.BinaryConverters.SkeletalMesh>(mesh);
            float scale = stageProps.GetProp<FloatProperty>("DrawScale")?.Value ?? 1.0f;
            float x0 = stageAt.GetProp<FloatProperty>("X")?.Value ?? 0, y0 = stageAt.GetProp<FloatProperty>("Y")?.Value ?? 0, z0 = stageAt.GetProp<FloatProperty>("Z")?.Value ?? 0;
            double c = Math.Cos(yawDeg * Math.PI / 180.0), s = Math.Sin(yawDeg * Math.PI / 180.0);
            var rot = new System.Numerics.Quaternion[bin.RefSkeleton.Length];
            var pos = new System.Numerics.Vector3[bin.RefSkeleton.Length];
            for (int i = 0; i < bin.RefSkeleton.Length; ++i)
            {
                var b = bin.RefSkeleton[i];
                if (i == 0 || b.ParentIndex < 0 || b.ParentIndex >= i)
                {
                    rot[i] = b.Orientation;
                    pos[i] = b.Position;
                }
                else
                {
                    rot[i] = System.Numerics.Quaternion.Normalize(rot[b.ParentIndex] * b.Orientation);
                    pos[i] = pos[b.ParentIndex] + System.Numerics.Vector3.Transform(b.Position, rot[b.ParentIndex]);
                }
                double lx = pos[i].X * scale, ly = pos[i].Y * scale;
                // The node's heading in the world (research/103, the continuity census: a facing key's fOrientation is taken from
                // its node's): where the bone's X axis points, flat, turned by the stage's yaw.
                var axis = System.Numerics.Vector3.Transform(System.Numerics.Vector3.UnitX, rot[i]);
                double heading = Math.Atan2(axis.Y, axis.X) * 180.0 / Math.PI + yawDeg;
                nodes.Add(new Dictionary<string, object>
                {
                    ["name"] = b.Name.Instanced,
                    ["at"] = new[] { Math.Round(x0 + c * lx - s * ly, 0), Math.Round(y0 + s * lx + c * ly, 0), Math.Round(z0 + pos[i].Z * scale, 0) },
                    ["yaw"] = Math.Round((heading + 540.0) % 360.0 - 180.0, 1),
                });
            }
        }
        catch (Exception)
        {
            nodes.Clear();  // a mesh the binary reader can't read: no nodes (the start keeps its stage's place)
        }
        return nodes;
    }

    // The skeletal mesh of a stage's own mesh component (ME3: BioStage.m_pMeshComp), from the component or its archetypes, then
    // from the stage's archetypes' components; null when none names one in this package (an import is not read).
    private static ExportEntry ComponentMesh(IMEPackage pcc, ExportEntry stage, PropertyCollection stageProps)
    {
        IEntry owner = stage;
        PropertyCollection ownerProps = stageProps;
        for (int up = 0; up < 4 && owner is ExportEntry; ++up)
        {
            IEntry comp = pcc.GetEntry(ownerProps?.GetProp<ObjectProperty>("m_pMeshComp")?.Value ?? 0);
            for (int depth = 0; depth < 4 && comp is ExportEntry c; ++depth)
            {
                if (pcc.GetEntry(c.GetProperties().GetProp<ObjectProperty>("SkeletalMesh")?.Value ?? 0) is ExportEntry found)
                {
                    return found;
                }
                comp = c.Archetype;
            }
            owner = ((ExportEntry)owner).Archetype;
            ownerProps = (owner as ExportEntry)?.GetProperties();
        }
        return null;
    }

    // A streaming volume and its states (BioTriggerStream.StreamingStates): from every scanned package (the persistent one and
    // the chunks' own); the catalogue groups them by the persistent level.
    private static Dictionary<string, object> Volume(ExportEntry export)
    {
        var states = new List<object>();
        foreach (StructProperty state in export.GetProperties().GetProp<ArrayProperty<StructProperty>>("StreamingStates") ?? new ArrayProperty<StructProperty>("StreamingStates"))
        {
            states.Add(new Dictionary<string, object>
            {
                ["state"] = state.GetProp<NameProperty>("StateName")?.Value.Instanced,
                ["in"] = state.GetProp<NameProperty>("InChunkName")?.Value.Instanced,
                ["visible"] = Names(state, "VisibleChunkNames"),
                ["load"] = Names(state, "LoadChunkNames"),
            });
        }
        return new Dictionary<string, object> { ["kind"] = "volume", ["name"] = export.InstancedFullPath, ["states"] = states };
    }

    // Every matinee of a level script, with its groups and tracks ("matinee" records): the authored moments around scenes
    // (Anderson walking Shepard to the council hearing is one, in cinematic mode, before the conversation starts).
    private static Dictionary<string, object> LevelMatinee(IMEPackage pcc, ExportEntry export)
    {
        Dictionary<string, object> record = Matinee(pcc, export);
        record["kind"] = "matinee";
        // A matinee that moves the player by a track: what leads to it (the sweep's "moments": the walk to the council).
        bool movesPlayer = ((List<object>)record["groups"]).Cast<Dictionary<string, object>>().Any(g =>
            ((List<string>)g["tracks"]).Contains("InterpTrackMove") && ((string)g["name"] ?? "").Contains("player", StringComparison.OrdinalIgnoreCase));
        // ME2's cutscenes name Shepard's group PC_, HMM_PC_, HMF_PC_ (its imported ANIMCUTSCENE matinees).
        if (InspectionContext.IsSequel && !movesPlayer)
            movesPlayer = ((List<object>)record["groups"]).Cast<Dictionary<string, object>>().Any(g =>
                ((List<string>)g["tracks"]).Contains("InterpTrackMove") && Le2Inspection.IsShepardGroup((string)g["name"]));
        if (movesPlayer && Upstream(pcc, export) is { } via)
        {
            record["via"] = via;
        }
        return record;
    }

    // A level script's teleport: whom it moves (the player, when a player variable is its target) and where to (the
    // destination actor's place). With the events below, how far a scripted cut takes the player (research/69 "Authored
    // scenes": a teleport within the same space can be walked instead).
    private static Dictionary<string, object> Teleport(IMEPackage pcc, ExportEntry export)
    {
        PropertyCollection props = export.GetProperties();
        var record = new Dictionary<string, object> { ["kind"] = "teleport", ["path"] = export.InstancedFullPath };
        record["targets"] = Linked(pcc, props, "Target").Select(v => v.ClassName).ToList();
        foreach (ExportEntry variable in Linked(pcc, props, "Destination"))
        {
            if (pcc.GetEntry(variable.GetProperties().GetProp<ObjectProperty>("ObjValue")?.Value ?? 0) is ExportEntry destination
                && destination.GetProperties().GetProp<StructProperty>("Location") is { } at)
            {
                record["destination"] = destination.ObjectName.Instanced;
                record["destinationAt"] = new[] { at.GetProp<FloatProperty>("X")?.Value ?? 0, at.GetProp<FloatProperty>("Y")?.Value ?? 0, at.GetProp<FloatProperty>("Z")?.Value ?? 0 };
            }
        }
        return record;
    }

    // An event of the player's doing in a level script (he used something, he touched a trigger) and where its originator is
    // placed: where the player stands when the script that follows runs.
    private static Dictionary<string, object> Event(IMEPackage pcc, ExportEntry export)
    {
        if (pcc.GetEntry(export.GetProperties().GetProp<ObjectProperty>("Originator")?.Value ?? 0) is not ExportEntry originator
            || originator.GetProperties().GetProp<StructProperty>("Location") is not { } at)
        {
            return null;
        }
        return new Dictionary<string, object>
        {
            ["kind"] = "event", ["path"] = export.InstancedFullPath, ["class"] = export.ClassName, ["originator"] = originator.ObjectName.Instanced,
            ["at"] = new[] { at.GetProp<FloatProperty>("X")?.Value ?? 0, at.GetProp<FloatProperty>("Y")?.Value ?? 0, at.GetProp<FloatProperty>("Z")?.Value ?? 0 },
        };
    }

    private static Dictionary<string, object> VoiceOver(IMEPackage pcc, ExportEntry export)
    {
        IEntry conv = pcc.GetEntry(export.GetProperties().GetProp<ObjectProperty>("m_pConversation")?.Value ?? 0);
        return conv == null ? null : new Dictionary<string, object> { ["kind"] = "vo", ["path"] = export.InstancedFullPath, ["conv"] = conv.InstancedFullPath };
    }

    private static string reverseFor;
    private static Dictionary<int, List<(ExportEntry source, int input, string output)>> reverse;

    // Who links to whom, backwards, for every sequence object of a package (built once per package that has a start).
    private static Dictionary<int, List<(ExportEntry source, int input, string output)>> Reverse(IMEPackage pcc)
    {
        if (reverseFor == pcc.FilePath && reverse != null)
        {
            return reverse;
        }
        reverse = new Dictionary<int, List<(ExportEntry, int, string)>>();
        reverseFor = pcc.FilePath;
        foreach (ExportEntry op in pcc.Exports.Where(e => e.ClassName.Contains("Seq", StringComparison.Ordinal)))
        {
            PropertyCollection props;
            try
            {
                props = op.GetProperties();
            }
            catch
            {
                continue;
            }
            foreach (StructProperty link in props.GetProp<ArrayProperty<StructProperty>>("OutputLinks") ?? new ArrayProperty<StructProperty>("OutputLinks"))
            {
                foreach (StructProperty target in link.GetProp<ArrayProperty<StructProperty>>("Links") ?? new ArrayProperty<StructProperty>("Links"))
                {
                    int to = target.GetProp<ObjectProperty>("LinkedOp")?.Value ?? 0;
                    if (to == 0)
                    {
                        continue;
                    }
                    if (!reverse.TryGetValue(to, out var list))
                    {
                        reverse[to] = list = new List<(ExportEntry, int, string)>();
                    }
                    list.Add((op, target.GetProp<IntProperty>("InputLinkIdx")?.Value ?? 0, link.GetProp<StrProperty>("LinkDesc")?.Value));
                }
            }
        }
        return reverse;
    }

    private static bool IsEvent(ExportEntry e) => e.ClassName.Contains("Evt_", StringComparison.Ordinal) || e.ClassName.StartsWith("SeqEvent", StringComparison.Ordinal);

    private static Dictionary<string, object> Upstream(IMEPackage pcc, ExportEntry start)
    {
        var links = Reverse(pcc);
        // op -> the op it leads to on the way to the start, the input it enters there and the output it leaves by
        var parent = new Dictionary<int, (ExportEntry next, int input, string output)>();
        var queue = new Queue<(ExportEntry op, int depth)>();
        queue.Enqueue((start, 0));
        parent[start.UIndex] = (null, 0, null);
        while (queue.Count > 0)
        {
            (ExportEntry op, int depth) = queue.Dequeue();
            if (depth >= 24 || !links.TryGetValue(op.UIndex, out var sources))
            {
                continue;
            }
            foreach ((ExportEntry source, int input, string output) in sources)
            {
                if (IsEvent(source) && source.ClassName != "SeqEvent_SequenceActivated")
                {
                    // The way from the event to the start, action by action, each with the input it is entered through: a
                    // runner that finds the first action a plot check the fresh level does not pass can fire the one behind it.
                    var between = new List<string>();
                    var chain = new List<object>();
                    int entered = input;
                    for (ExportEntry at = op; at != null; at = parent[at.UIndex].next)
                    {
                        // A plot check on the way: the plot value it reads and the output the way leaves it by ("True",
                        // "False"), so a save for the scene can be written with the plot as the scene wants it.
                        var step = new Dictionary<string, object> { ["op"] = at.InstancedFullPath, ["class"] = at.ClassName, ["input"] = entered };
                        if (at.UIndex != start.UIndex && parent[at.UIndex].output is { } leaves)
                        {
                            step["out"] = leaves;
                        }
                        if (at.ClassName.Contains("PMCheck", StringComparison.Ordinal) && at.GetProperties().GetProp<IntProperty>("m_nIndex") is { } plot)
                        {
                            step["plot"] = plot.Value;
                        }
                        // A local comparison can read a plot bool directly. Do not resolve
                        // named variables or infer a value from an ambiguous link.
                        if (at.ClassName == "SeqCond_CompareBool")
                        {
                            if (SingleLink(at.GetProperties(), "Bool") is int index && pcc.GetEntry(index) is ExportEntry variable
                                && variable.ClassName == "BioSeqVar_StoryManagerBool"
                                && variable.GetProperties().GetProp<IntProperty>("m_nIndex") is { Value: >= 0 } flag)
                            {
                                step["storyBool"] = flag.Value;
                            }
                        }
                        chain.Add(step);
                        entered = parent[at.UIndex].input;
                        if (at.UIndex == start.UIndex)
                        {
                            break;
                        }
                        between.Add(at.ClassName);
                    }
                    PropertyCollection ep = source.GetProperties();
                    float[] originatorAt = null;
                    double? originatorYaw = null;
                    if (pcc.GetEntry(ep.GetProp<ObjectProperty>("Originator")?.Value ?? 0) is ExportEntry originator)
                    {
                        PropertyCollection op2 = originator.GetProperties();
                        if (op2.GetProp<StructProperty>("Location") is { } oat)
                        {
                            originatorAt = new[] { oat.GetProp<FloatProperty>("X")?.Value ?? 0, oat.GetProp<FloatProperty>("Y")?.Value ?? 0, oat.GetProp<FloatProperty>("Z")?.Value ?? 0 };
                        }
                        if (op2.GetProp<StructProperty>("Rotation") is { } orot)
                        {
                            originatorYaw = (orot.GetProp<IntProperty>("Yaw")?.Value ?? 0) * 360.0 / 65536.0;
                        }
                    }
                    return new Dictionary<string, object>
                    {
                        ["event"] = source.InstancedFullPath, ["eventClass"] = source.ClassName, ["originatorAt"] = originatorAt,
                        ["originatorYaw"] = originatorYaw, ["originatorClass"] = pcc.GetEntry(ep.GetProp<ObjectProperty>("Originator")?.Value ?? 0)?.ClassName,
                        ["originator"] = pcc.GetEntry(ep.GetProp<ObjectProperty>("Originator")?.Value ?? 0)?.ObjectName.Instanced,
                        ["eventName"] = ep.GetProp<NameProperty>("EventName")?.Value.Instanced,
                        ["firstOp"] = op.InstancedFullPath, ["firstOpClass"] = op.ClassName, ["firstOpInput"] = input,
                        ["hops"] = depth + 1, ["between"] = between, ["chain"] = chain,
                    };
                }
                // A sub-sequence's own input: go on from the sequence object in its parent.
                ExportEntry next = source.ClassName == "SeqEvent_SequenceActivated" && source.Parent is ExportEntry sequence ? sequence : source;
                if (parent.ContainsKey(next.UIndex))
                {
                    continue;
                }
                parent[next.UIndex] = (op, input, output);
                queue.Enqueue((next, depth + 1));
            }
        }
        return null;
    }

    // A level's streaming list: the packages its WorldInfo can stream in (LevelStreaming objects' PackageName). A chunk's own
    // WorldInfo has none and gives no record.
    private static Dictionary<string, object> Level(IMEPackage pcc, ExportEntry export)
    {
        var streaming = new List<string>();
        foreach (ObjectProperty level in export.GetProperties().GetProp<ArrayProperty<ObjectProperty>>("StreamingLevels") ?? new ArrayProperty<ObjectProperty>("StreamingLevels"))
        {
            if (pcc.GetEntry(level.Value) is ExportEntry entry && entry.GetProperties().GetProp<NameProperty>("PackageName") is { } name)
            {
                streaming.Add(name.Value.Instanced);
            }
        }
        return streaming.Count == 0 ? null : new Dictionary<string, object> { ["kind"] = "level", ["name"] = export.InstancedFullPath, ["streaming"] = streaming };
    }

    private static List<string> Names(StructProperty owner, string property)
    {
        return (owner.GetProp<ArrayProperty<NameProperty>>(property) ?? new ArrayProperty<NameProperty>(property)).Select(n => n.Value.Instanced).ToList();
    }

    // A conversation node's event in a level's script and the matinees it fires (followed through up to 4 actions).
    private static Dictionary<string, object> Cinematic(IMEPackage pcc, ExportEntry export)
    {
        PropertyCollection props = export.GetProperties();
        var simple = new Dictionary<string, object>();
        foreach (Property p in props)
        {
            switch (p)
            {
                case IntProperty i: simple[p.Name.Instanced] = i.Value; break;
                case NameProperty n: simple[p.Name.Instanced] = n.Value.Instanced; break;
                case StrProperty s: simple[p.Name.Instanced] = s.Value; break;
                case BoolProperty b: simple[p.Name.Instanced] = b.Value; break;
                case ObjectProperty o when p.Name.Instanced != "ParentSequence": simple[p.Name.Instanced] = pcc.GetEntry(o.Value)?.InstancedFullPath; break;
            }
        }
        var matinees = new List<object>();
        var visited = new HashSet<int>();
        var frontier = new List<ExportEntry> { export };
        for (int depth = 0; depth < 4 && frontier.Count > 0; ++depth)
        {
            var next = new List<ExportEntry>();
            foreach (ExportEntry op in frontier)
            {
                foreach (ExportEntry linked in Outputs(pcc, op).Where(e => visited.Add(e.UIndex)))
                {
                    if (linked.ClassName == "SeqAct_Interp")
                    {
                        matinees.Add(Matinee(pcc, linked));
                    }
                    else
                    {
                        next.Add(linked);
                    }
                }
            }
            frontier = next;
        }
        return new Dictionary<string, object> { ["kind"] = "cinematic", ["path"] = export.InstancedFullPath, ["props"] = simple, ["matinees"] = matinees };
    }

    private static Dictionary<string, object> Matinee(IMEPackage pcc, ExportEntry interp)
    {
        var groups = new List<object>();
        var dataLinks = new List<object>();
        float length = 0;
        foreach (ExportEntry data in Linked(pcc, interp.GetProperties(), "Data").Where(e => e.ClassName == "InterpData"))
        {
            PropertyCollection dataProps = data.GetProperties();
            length = dataProps.GetProp<FloatProperty>("InterpLength")?.Value ?? 0;
            dataLinks.Add(Le2Inspection.Identity(data));
            foreach (ObjectProperty g in dataProps.GetProp<ArrayProperty<ObjectProperty>>("InterpGroups") ?? new ArrayProperty<ObjectProperty>("InterpGroups"))
            {
                if (pcc.GetEntry(g.Value) is not ExportEntry group)
                {
                    continue;
                }
                PropertyCollection groupProps = group.GetProperties();
                var tracks = (groupProps.GetProp<ArrayProperty<ObjectProperty>>("InterpTracks") ?? new ArrayProperty<ObjectProperty>("InterpTracks"))
                    .Select(t => pcc.GetEntry(t.Value)?.ClassName ?? "?").ToList();
                var groupRecord = new Dictionary<string, object>
                {
                    ["class"] = group.ClassName,
                    ["name"] = groupProps.GetProp<NameProperty>("GroupName")?.Value.Instanced,
                    ["tracks"] = tracks,
                };
                if (InspectionContext.IsSequel) Le2Inspection.ExtendGroup(pcc, groupRecord, groupProps);
                groups.Add(groupRecord);
            }
        }
        var result = new Dictionary<string, object> { ["path"] = interp.InstancedFullPath, ["length"] = length, ["groups"] = groups };
        if (InspectionContext.IsSequel) result["data"] = dataLinks;
        return result;
    }

    private static IEnumerable<ExportEntry> Outputs(IMEPackage pcc, ExportEntry op)
    {
        foreach (StructProperty link in op.GetProperties().GetProp<ArrayProperty<StructProperty>>("OutputLinks") ?? new ArrayProperty<StructProperty>("OutputLinks"))
        {
            foreach (StructProperty target in link.GetProp<ArrayProperty<StructProperty>>("Links") ?? new ArrayProperty<StructProperty>("Links"))
            {
                if (pcc.GetEntry(target.GetProp<ObjectProperty>("LinkedOp")?.Value ?? 0) is ExportEntry next)
                {
                    yield return next;
                }
            }
        }
    }

    internal static int? SingleLink(PropertyCollection props, string linkDesc)
    {
        var refs = LinkIndices(props, linkDesc).Take(2).ToArray();
        return refs.Length == 1 ? refs[0] : null;
    }

    private static IEnumerable<ExportEntry> Linked(IMEPackage pcc, PropertyCollection props, string linkDesc)
    {
        foreach (int index in LinkIndices(props, linkDesc))
            if (pcc.GetEntry(index) is ExportEntry variable)
                yield return variable;
    }

    private static IEnumerable<int> LinkIndices(PropertyCollection props, string linkDesc)
    {
        foreach (StructProperty link in props.GetProp<ArrayProperty<StructProperty>>("VariableLinks") ?? new ArrayProperty<StructProperty>("VariableLinks"))
        {
            if (!string.Equals(link.GetProp<StrProperty>("LinkDesc")?.Value, linkDesc, StringComparison.OrdinalIgnoreCase))
            {
                continue;
            }
            foreach (ObjectProperty v in link.GetProp<ArrayProperty<ObjectProperty>>("LinkedVariables") ?? new ArrayProperty<ObjectProperty>("LinkedVariables"))
            {
                yield return v.Value;
            }
        }
    }
}
