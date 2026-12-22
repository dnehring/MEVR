// SPDX-License-Identifier: GPL-3.0-only
// Which traversal moves a level REQUIRES (research/81 section 9): the navigation graph of a persistent level and every package
// it streams, its walking regions, and each traversal reach spec judged against them.
// `conversation-scan <BioGame|CookedPCConsole> <out.jsonl> --nav-graph <BioP_package>[,<more packages>] [--game LE2|LE3]
//  [--with-nodes] [--doors-shut] [--threads n]`.
// The rule, by data and never per scene: every NavigationPoint of the levels is a node (its NavGuid ties a reach spec's End in
// another streamed package to it, as the engine's cross-level fix-up does); the floor reach specs join nodes into walking
// regions; a traversal spec (a vault or climb-up MantleReachSpec, a gap jump, a ladder, a jump down, the AI-only climbs) is judged
// against them. Floor specs: ReachSpec and ForcedReachSpec ("strict"), plus the cover moves that stay on the floor (SlotToSlot,
// CoverSlip, CoverTurn, SwatTurn: a player out of cover simply walks those steps) for the verdicts. A floor spec joins its two
// nodes both ways when its reverse exists, it rises at most 64 units, or its slope is at most 0.7; otherwise it is a one-way
// drop, followed only downward. A gap jump's own plain spec is the jump; ProscribedReachSpec is never walked; `--doors-shut`
// walks no spec at a door marker (the pessimistic graph: what a door shut by the script would cut). The graph is the AI's: a
// player-only blocker the path builder ignored can still close a way it shows (ME2's Freedom's Progress barrier, research/81
// section 9), so a "required" answer is a lower bound and an "optional" one is not proof. Records:
//   `package`   each package read: its source folder, nav points, reach specs per class;
//   `region`    each walking region of 5 nodes or more (and every one a crossing touches): nodes, packages, PlayerStarts, centre;
//   `crossing`  each traversal reach spec: its kind, both ends (package, node, place), the rise, the regions and their sizes and
//               plain nodes, the `verdict` (`walk`: the floor reaches the end; `move`: only with another kind of move; `kind`: only
//               with this kind), whether the floor leads back, and the `need` (`bridge`, `unpathed`, `perch`, `alternative`,
//               `optional`, `ai`: see the crossing loop);
//   `node`, `floor` with `--with-nodes`: every nav point (its region) and every floor spec, to follow a route offline;
//   `summary`   totals per kind and verdict, unresolved ends, the island joins, seconds.
// Reads only. The output is game data (names, places): keep it out of the repository.
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text.Json;
using System.Threading.Tasks;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Unreal;

namespace Mevr.ConversationScan;

internal static class NavGraph
{
    static readonly JsonSerializerOptions Json = new() { NumberHandling = System.Text.Json.Serialization.JsonNumberHandling.AllowNamedFloatingPointLiterals };

    // The floor: walked by anyone (strict), and the cover moves that stay on the floor (walked by a player out of cover).
    static readonly HashSet<string> StrictFloor = new(StringComparer.Ordinal) { "ReachSpec", "ForcedReachSpec", "AdvancedReachSpec", "CrossLevelReachSpec" };
    static readonly HashSet<string> CoverFloor = new(StringComparer.Ordinal) { "SlotToSlotReachSpec", "CoverSlipReachSpec", "CoverTurnReachSpec", "SwatTurnReachSpec" };
    static readonly HashSet<string> Never = new(StringComparer.Ordinal) { "ProscribedReachSpec" };

    sealed class Node
    {
        public string Key, Package, Path, Class;
        public float[] At;
        public bool Start;
    }

    sealed class Spec
    {
        public string Package, Path, Class, StartKey, EndPath, EndGuid;
        public bool ClimbUp;
        public string EndKey;
    }

    static Property Prop(PropertyCollection props, string name) =>
        props?.FirstOrDefault(p => p.Name.Instanced.Equals(name, StringComparison.OrdinalIgnoreCase));

    static float[] Vector(Property p) => p is StructProperty v
        ? new[] { v.GetProp<FloatProperty>("X")?.Value ?? 0, v.GetProp<FloatProperty>("Y")?.Value ?? 0, v.GetProp<FloatProperty>("Z")?.Value ?? 0 }
        : null;

    static string Guid(Property p)
    {
        if (p is not StructProperty g) return null;
        int a = g.GetProp<IntProperty>("A")?.Value ?? 0, b = g.GetProp<IntProperty>("B")?.Value ?? 0,
            c = g.GetProp<IntProperty>("C")?.Value ?? 0, d = g.GetProp<IntProperty>("D")?.Value ?? 0;
        return a == 0 && b == 0 && c == 0 && d == 0 ? null : $"{a:X8}{b:X8}{c:X8}{d:X8}";
    }

    // A level's own actor: TheWorld.PersistentLevel.<Name>, nothing deeper (a prefab's archetype or a component is not a node).
    static bool LevelActor(ExportEntry e) =>
        e.Parent is ExportEntry level && level.ObjectName.Instanced.Equals("PersistentLevel", StringComparison.OrdinalIgnoreCase)
        && level.Parent is ExportEntry world && world.ObjectName.Instanced.Equals("TheWorld", StringComparison.OrdinalIgnoreCase);

    internal static string KindOf(string cls, bool climbUp) => cls switch
    {
        "MantleReachSpec" => climbUp ? "climbUp" : "vault",
        "SFXJumpReachSpec" => "gapJump",
        "SFXLadderReachSpec" or "LadderReachSpec" => "ladder",
        "SFXJumpDownReachSpec" => "jumpDown",
        "SFXClimbWallReachSpec" => "aiClimbWall",
        "SFXLargeClimbReachSpec" => "aiLargeClimb",
        "SFXLargeMantleReachSpec" => "aiLargeMantle",
        "SFXBoostReachSpec" or "BoostReachSpec" => "aiBoost",
        _ when cls.Contains("Leap", StringComparison.OrdinalIgnoreCase) => "aiLeap",
        _ => "other:" + cls,
    };

    static IEnumerable<string> Names(IEnumerable<Property> props)
    {
        foreach (Property p in props ?? Enumerable.Empty<Property>())
        {
            switch (p)
            {
                case NameProperty n:
                    yield return n.Value.Instanced;
                    break;
                case StructProperty st:
                    foreach (string inner in Names(st.Properties)) yield return inner;
                    break;
                case ArrayProperty<NameProperty> names:
                    foreach (NameProperty n in names) yield return n.Value.Instanced;
                    break;
                case ArrayProperty<StructProperty> structs:
                    foreach (StructProperty st in structs)
                        foreach (string inner in Names(st.Properties)) yield return inner;
                    break;
            }
        }
    }

    // Every package file by name: the base CookedPCConsole, then each DLC's (a DLC's copy replaces the base's, as the game mounts
    // the patch DLC over it).
    internal static Dictionary<string, (string path, string source)> Index(string root)
    {
        var index = new Dictionary<string, (string, string)>(StringComparer.OrdinalIgnoreCase);
        var folders = new List<(string folder, string source)>();
        if (Directory.Exists(Path.Combine(root, "CookedPCConsole")))
        {
            folders.Add((Path.Combine(root, "CookedPCConsole"), "base"));
            string dlc = Path.Combine(root, "DLC");
            if (Directory.Exists(dlc))
                folders.AddRange(Directory.GetDirectories(dlc).OrderBy(d => d, StringComparer.OrdinalIgnoreCase)
                    .Select(d => (Path.Combine(d, "CookedPCConsole"), Path.GetFileName(d))).Where(f => Directory.Exists(f.Item1)));
        }
        else
        {
            folders.Add((root, "base"));
        }
        foreach (var (folder, source) in folders)
            foreach (string file in Directory.GetFiles(folder, "*.pcc"))
                index[Path.GetFileNameWithoutExtension(file)] = (file, source);
        return index;
    }

    // The packages the persistent levels stream, transitively (ME3's BioP streams its BioA and BioD, whose BioTriggerStreams
    // stream the sub-levels): every package name a streaming object carries (LevelStreaming's PackageName, a BioTriggerStream's
    // states' chunk names: most sub-levels have no LevelStreaming object; the streaming actions' levels). `missing`: a streamed
    // level this folder lacks (a DLC not given, a level name never shipped).
    internal static string[] Streamed(Dictionary<string, (string path, string source)> index, IEnumerable<string> heads, out string[] missing)
    {
        var wanted = new SortedSet<string>(StringComparer.OrdinalIgnoreCase);
        var queue = new Queue<string>();
        foreach (string head in heads)
            if (wanted.Add(head)) queue.Enqueue(head);
        var absent = new SortedSet<string>(StringComparer.OrdinalIgnoreCase);
        while (queue.Count > 0)
        {
            string next = queue.Dequeue();
            if (next.Contains("_LOC_", StringComparison.OrdinalIgnoreCase)) continue;
            using IMEPackage pcc = InspectionContext.Open(index[next].path);
            foreach (ExportEntry e in pcc.Exports.Where(e => !e.IsDefaultObject && e.ClassName.Contains("Stream", StringComparison.Ordinal)))
                foreach (string name in Names(e.GetProperties()))
                {
                    if (index.ContainsKey(name))
                    {
                        if (wanted.Add(name)) queue.Enqueue(name);
                    }
                    else if (name.StartsWith("Bio", StringComparison.OrdinalIgnoreCase))
                    {
                        absent.Add(name);
                    }
                }
        }
        missing = absent.ToArray();
        return wanted.Where(w => !w.Contains("_LOC_", StringComparison.OrdinalIgnoreCase)).ToArray();
    }

    public static int Run(string root, string outPath, string persistents, int threads, bool withNodes, bool doorsShut)
    {
        InspectionContext.Initialize();
        try
        {
            Process.GetCurrentProcess().PriorityClass = ProcessPriorityClass.BelowNormal;  // a game may be running
        }
        catch
        {
        }
        var started = Stopwatch.StartNew();
        var index = Index(root);
        string[] heads = persistents.Split(',', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries);
        foreach (string head in heads)
        {
            if (!index.ContainsKey(head))
            {
                Console.Error.WriteLine($"{head}: no such package");
                return 1;
            }
        }
        string[] files = Streamed(index, heads, out string[] missing);

        var nodes = new ConcurrentBag<Node>();
        var guids = new ConcurrentDictionary<string, string>(StringComparer.Ordinal);
        var specs = new ConcurrentBag<Spec>();
        var packageLines = new ConcurrentBag<string>();
        int failed = 0;
        Parallel.ForEach(files, new ParallelOptions { MaxDegreeOfParallelism = Math.Max(1, threads) }, package =>
        {
            var (file, source) = index[package];
            try
            {
                using IMEPackage pcc = InspectionContext.Open(file);
                var nodeClasses = new SortedDictionary<string, int>();
                var specClasses = new SortedDictionary<string, int>();
                foreach (ExportEntry e in pcc.Exports)
                {
                    if (e.IsDefaultObject || !LevelActor(e)) continue;
                    string cls = e.ClassName;
                    bool isSpec = cls.EndsWith("ReachSpec", StringComparison.Ordinal);
                    PropertyCollection props = null;
                    try
                    {
                        props = e.GetProperties();
                    }
                    catch
                    {
                        continue;
                    }
                    if (isSpec)
                    {
                        var spec = new Spec { Package = package, Path = e.InstancedFullPath, Class = cls };
                        if (Prop(props, "Start") is ObjectProperty start && pcc.GetEntry(start.Value) is ExportEntry s)
                            spec.StartKey = package + ":" + s.InstancedFullPath;
                        if (Prop(props, "End") is StructProperty end)
                        {
                            if (end.GetProp<ObjectProperty>("Actor") is ObjectProperty actor && pcc.GetEntry(actor.Value) is ExportEntry a)
                                spec.EndPath = package + ":" + a.InstancedFullPath;
                            spec.EndGuid = Guid(end.GetProp<StructProperty>("Guid"));
                        }
                        spec.ClimbUp = Prop(props, "bClimbUp") is BoolProperty b && b.Value;
                        specs.Add(spec);
                        specClasses[cls] = specClasses.TryGetValue(cls, out int n) ? n + 1 : 1;
                        continue;
                    }
                    // A navigation point: anything placed with a NavGuid or a PathList.
                    if (Prop(props, "NavGuid") is not StructProperty && Prop(props, "PathList") is not ArrayProperty<ObjectProperty>) continue;
                    var node = new Node
                    {
                        Key = package + ":" + e.InstancedFullPath, Package = package, Path = e.InstancedFullPath, Class = cls,
                        At = Vector(Prop(props, "Location")), Start = cls.Contains("PlayerStart", StringComparison.OrdinalIgnoreCase),
                    };
                    nodes.Add(node);
                    string guid = Guid(Prop(props, "NavGuid"));
                    if (guid != null) guids.TryAdd(guid, node.Key);
                    nodeClasses[cls] = nodeClasses.TryGetValue(cls, out int m) ? m + 1 : 1;
                }
                packageLines.Add(JsonSerializer.Serialize(new Dictionary<string, object>
                {
                    ["kind"] = "package", ["game"] = Program.GameName, ["package"] = package, ["source"] = source,
                    ["navPoints"] = nodeClasses.Values.Sum(), ["reachSpecs"] = specClasses.Values.Sum(),
                    ["navClasses"] = nodeClasses, ["specClasses"] = specClasses,
                }, Json));
            }
            catch (Exception ex)
            {
                System.Threading.Interlocked.Increment(ref failed);
                Console.Error.WriteLine($"{package}: {ex.GetType().Name}: {ex.Message}");
            }
        });

        var byKey = nodes.GroupBy(n => n.Key).ToDictionary(g => g.Key, g => g.First());
        int unresolved = 0, noStart = 0;
        foreach (Spec s in specs)
        {
            if (s.EndPath != null && byKey.ContainsKey(s.EndPath)) s.EndKey = s.EndPath;
            else if (s.EndGuid != null && guids.TryGetValue(s.EndGuid, out string key)) s.EndKey = key;
            if (s.StartKey == null || !byKey.ContainsKey(s.StartKey)) noStart++;
            else if (s.EndKey == null) unresolved++;
        }
        var usable = specs.Where(s => s.EndKey != null && s.StartKey != null && byKey.ContainsKey(s.StartKey)).ToList();

        // The walking regions: union-find over the two-way floor specs (strict and with the floor's cover moves).
        var keys = byKey.Keys.OrderBy(k => k, StringComparer.Ordinal).ToArray();
        var id = new Dictionary<string, int>(StringComparer.Ordinal);
        for (int i = 0; i < keys.Length; i++) id[keys[i]] = i;
        var pairs = new HashSet<(int, int)>(usable.Select(s => (id[s.StartKey], id[s.EndKey])));
        bool TwoWay(Spec s)
        {
            int a = id[s.StartKey], b = id[s.EndKey];
            if (pairs.Contains((b, a))) return true;
            float[] p = byKey[s.StartKey].At, q = byKey[s.EndKey].At;
            if (p == null || q == null) return true;
            double rise = q[2] - p[2], flat = Math.Sqrt((q[0] - p[0]) * (q[0] - p[0]) + (q[1] - p[1]) * (q[1] - p[1]));
            return Math.Abs(rise) <= 64 || (flat > 1 && Math.Abs(rise) / flat <= 0.7);
        }
        // A floor spec between a gap jump's two nodes is the jump itself (the builder walked the gap over the jump node's path-blocking
        // volume), never floor. A floor spec beside a climb-up stays floor (`floorBesideMoves` counts both): the builder found a walk
        // there too, so that climb is optional.
        var moved = new HashSet<(int, int)>(usable.Where(s => KindOf(s.Class, s.ClimbUp) == "gapJump")
            .Select(s => (Math.Min(id[s.StartKey], id[s.EndKey]), Math.Max(id[s.StartKey], id[s.EndKey]))));
        var moveKind = new Dictionary<(int, int), string>();
        foreach (Spec s in usable.Where(s => !StrictFloor.Contains(s.Class) && !CoverFloor.Contains(s.Class) && !Never.Contains(s.Class)))
            moveKind[(Math.Min(id[s.StartKey], id[s.EndKey]), Math.Max(id[s.StartKey], id[s.EndKey]))] = KindOf(s.Class, s.ClimbUp);
        var floorTaken = new SortedDictionary<string, int>(StringComparer.Ordinal);
        foreach (Spec s in usable.Where(s => StrictFloor.Contains(s.Class) || CoverFloor.Contains(s.Class)))
            if (moveKind.TryGetValue((Math.Min(id[s.StartKey], id[s.EndKey]), Math.Max(id[s.StartKey], id[s.EndKey])), out string k))
                floorTaken[s.Class + " beside " + k] = floorTaken.TryGetValue(s.Class + " beside " + k, out int c) ? c + 1 : 1;
        int joined = 0;
        var islandClasses = new SortedDictionary<string, int>(StringComparer.Ordinal);
        (int[] region, Dictionary<int, HashSet<int>> down) Regions(Func<string, bool> floor, bool joinIslands)
        {
            var parent = Enumerable.Range(0, keys.Length).ToArray();
            int Find(int x)
            {
                while (parent[x] != x) x = parent[x] = parent[parent[x]];
                return x;
            }
            var oneWay = new List<(int, int)>();
            var onFloor = new bool[keys.Length];
            foreach (Spec s in usable.Where(s => floor(s.Class)))
            {
                int a = id[s.StartKey], b = id[s.EndKey];
                if (moved.Contains((Math.Min(a, b), Math.Max(a, b)))) continue;
                if (doorsShut && (byKey[keys[a]].Class.Contains("Door", StringComparison.Ordinal) || byKey[keys[b]].Class.Contains("Door", StringComparison.Ordinal))) continue;
                onFloor[a] = onFloor[b] = true;
                if (TwoWay(s)) parent[Find(a)] = Find(b);
                else oneWay.Add((a, b));
            }
            // A node no floor spec reaches (a jump's or a ladder's end, a scripted stretch's mark) stands on the floor of the nearest
            // floor node of its package within 300 units flat and 64 up or down (never the far end of its own move): the player walks
            // there on the level's collision. Only for the verdicts' regions (the strict floor's regions stay as the specs say).
            foreach (var package in joinIslands ? Enumerable.Range(0, keys.Length).GroupBy(i => byKey[keys[i]].Package) : Enumerable.Empty<IGrouping<string, int>>())
            {
                var floorNodes = package.Where(i => onFloor[i] && byKey[keys[i]].At != null).ToArray();
                foreach (int i in package.Where(i => !onFloor[i] && byKey[keys[i]].At != null))
                {
                    float[] p = byKey[keys[i]].At;
                    int best = -1;
                    double bestFlat = 300;
                    foreach (int j in floorNodes)
                    {
                        float[] q = byKey[keys[j]].At;
                        double flat = Math.Sqrt((q[0] - p[0]) * (q[0] - p[0]) + (q[1] - p[1]) * (q[1] - p[1]));
                        if (Math.Abs(q[2] - p[2]) <= 64 && flat < bestFlat && !moveKind.ContainsKey((Math.Min(i, j), Math.Max(i, j))))
                        {
                            bestFlat = flat;
                            best = j;
                        }
                    }
                    if (best >= 0)
                    {
                        parent[Find(i)] = Find(best);
                        joined++;
                        string cls = byKey[keys[i]].Class;
                        islandClasses[cls] = islandClasses.TryGetValue(cls, out int n) ? n + 1 : 1;
                    }
                }
            }
            var region = Enumerable.Range(0, keys.Length).Select(Find).ToArray();
            var downEdges = new Dictionary<int, HashSet<int>>();
            foreach (var (a, b) in oneWay)
                if (region[a] != region[b])
                {
                    if (!downEdges.TryGetValue(region[a], out var set)) downEdges[region[a]] = set = new HashSet<int>();
                    set.Add(region[b]);
                }
            return (region, downEdges);
        }
        bool IsFloor(string cls) => StrictFloor.Contains(cls) || CoverFloor.Contains(cls);
        var (regionOf, downOf) = Regions(IsFloor, true);
        var (strictOf, strictDown) = Regions(StrictFloor.Contains, false);
        var regionSize = regionOf.GroupBy(r => r).ToDictionary(g => g.Key, g => g.Count());

        // The moves between regions, by kind (the player's: a move to the region it lands in).
        var moves = new List<(int from, int to, string kind)>();
        foreach (Spec s in usable.Where(s => !IsFloor(s.Class) && !Never.Contains(s.Class)))
        {
            int a = regionOf[id[s.StartKey]], b = regionOf[id[s.EndKey]];
            if (a != b) moves.Add((a, b, KindOf(s.Class, s.ClimbUp)));
        }
        bool Reaches(int from, int to, Dictionary<int, HashSet<int>> walk, Func<string, bool> moveAllowed)
        {
            if (from == to) return true;
            var seen = new HashSet<int> { from };
            var queue = new Queue<int>();
            queue.Enqueue(from);
            var byFrom = moveAllowed == null ? null : moves.Where(m => moveAllowed(m.kind)).GroupBy(m => m.from).ToDictionary(g => g.Key, g => g.Select(m => m.to).ToList());
            while (queue.Count > 0)
            {
                int r = queue.Dequeue();
                IEnumerable<int> next = walk.TryGetValue(r, out var w) ? w : Enumerable.Empty<int>();
                if (byFrom != null && byFrom.TryGetValue(r, out var m)) next = next.Concat(m);
                foreach (int n in next)
                {
                    if (n == to) return true;
                    if (seen.Add(n)) queue.Enqueue(n);
                }
            }
            return false;
        }

        // A region's plain nodes (path nodes, cover markers...: not a move's own node). A region with none is "unpathed": the move's
        // nodes stand alone on a stretch the level built no navigation for (a scripted walk), so the graph can't judge it.
        bool MoveNode(string cls) => cls.Contains("JumpNode", StringComparison.Ordinal) || cls.Contains("JumpDownNode", StringComparison.Ordinal)
            || cls.Contains("LadderNode", StringComparison.Ordinal) || cls.Contains("ClimbWallNode", StringComparison.Ordinal)
            || cls.Contains("LargeClimbNode", StringComparison.Ordinal) || cls.Contains("LargeMantleNode", StringComparison.Ordinal);
        var plain = new Dictionary<int, int>();
        foreach (Node n in byKey.Values)
            if (!MoveNode(n.Class)) plain[regionOf[id[n.Key]]] = plain.TryGetValue(regionOf[id[n.Key]], out int c) ? c + 1 : 1;
        int Plain(int region) => plain.TryGetValue(region, out int c) ? c : 0;
        // A BRIDGE: the moves between two regions (either way, every player kind) are the only link, by floor or by the player's
        // other moves (undirected), between two parts of the level that each hold at least `kArea` plain nodes (a part of fewer is a
        // dead end: a ledge, a table top, a platform).
        const int kArea = 20;
        var undirected = new Dictionary<int, List<(int to, (int, int) pair)>>();
        void Link(int x, int y, (int, int) pair)
        {
            if (!undirected.TryGetValue(x, out var lx)) undirected[x] = lx = new List<(int, (int, int))>();
            if (!undirected.TryGetValue(y, out var ly)) undirected[y] = ly = new List<(int, (int, int))>();
            lx.Add((y, pair));
            ly.Add((x, pair));
        }
        foreach (var (x, set) in downOf)
            foreach (int y in set) Link(x, y, (-1, -1));
        foreach (var m in moves.Where(m => !m.kind.StartsWith("ai", StringComparison.Ordinal)))
            Link(m.from, m.to, (Math.Min(m.from, m.to), Math.Max(m.from, m.to)));
        HashSet<int> Part(int start, (int, int) without)
        {
            var seen = new HashSet<int> { start };
            var queue = new Queue<int>();
            queue.Enqueue(start);
            while (queue.Count > 0)
                if (undirected.TryGetValue(queue.Dequeue(), out var next))
                    foreach (var (to, pair) in next)
                        if (pair != without && seen.Add(to)) queue.Enqueue(to);
            return seen;
        }
        var bridges = new Dictionary<(int, int), (int fromAreas, int toAreas)>();
        (int, int) Bridge(int a, int b)
        {
            var pair = (Math.Min(a, b), Math.Max(a, b));
            if (bridges.TryGetValue(pair, out var known)) return known;
            var side = Part(pair.Item1, pair);
            var result = (0, 0);
            if (!side.Contains(pair.Item2))
            {
                int areasA = side.Sum(Plain), areasB = Part(pair.Item2, pair).Sum(Plain);
                result = a == pair.Item1 ? (areasA, areasB) : (areasB, areasA);
            }
            return bridges[pair] = result;
        }

        using var writer = new StreamWriter(outPath);
        foreach (string line in packageLines.OrderBy(l => l, StringComparer.Ordinal)) writer.WriteLine(line);
        var touched = new HashSet<int>();
        var verdicts = new SortedDictionary<string, int>(StringComparer.Ordinal);
        var crossingLines = new List<string>();
        foreach (Spec s in usable.Where(s => !IsFloor(s.Class) && !Never.Contains(s.Class)).OrderBy(s => s.Package).ThenBy(s => s.Path, StringComparer.Ordinal))
        {
            Node from = byKey[s.StartKey], to = byKey[s.EndKey];
            int a = regionOf[id[s.StartKey]], b = regionOf[id[s.EndKey]];
            string kind = KindOf(s.Class, s.ClimbUp);
            string verdict = a == b || Reaches(a, b, downOf, null) ? "walk" : Reaches(a, b, downOf, k => k != kind && !k.StartsWith("ai", StringComparison.Ordinal)) ? "move" : "kind";
            bool back = a == b || Reaches(b, a, downOf, null);
            bool strictWalk = strictOf[id[s.StartKey]] == strictOf[id[s.EndKey]] || Reaches(strictOf[id[s.StartKey]], strictOf[id[s.EndKey]], strictDown, null);
            touched.Add(a);
            touched.Add(b);
            var (fromAreas, toAreas) = a == b || kind.StartsWith("ai", StringComparison.Ordinal) ? (0, 0) : Bridge(a, b);
            bool unpathed = Plain(a) == 0 || Plain(b) == 0;
            // required: a bridge between two areas, or a player move whose ends the level built no navigation around ("unpathed");
            // not: "optional" (the floor reaches its end), "alternative" (other moves link the same two areas), "perch" (it leads to
            // or from a small region off the way: a table top, a ledge, a platform); "ai" (an AI-only move).
            string need = kind.StartsWith("ai", StringComparison.Ordinal) ? "ai" : unpathed ? "unpathed"
                : fromAreas >= kArea && toAreas >= kArea ? "bridge" : verdict == "walk" ? "optional"
                : Plain(a) >= kArea && Plain(b) >= kArea ? "alternative" : "perch";
            if (verdict != "walk" || need != "optional") verdict += "/" + need;
            string tally = kind + " " + verdict;
            verdicts[tally] = verdicts.TryGetValue(tally, out int t) ? t + 1 : 1;
            crossingLines.Add(JsonSerializer.Serialize(new Dictionary<string, object>
            {
                ["kind"] = "crossing", ["game"] = Program.GameName, ["move"] = kind, ["class"] = s.Class, ["package"] = s.Package,
                ["spec"] = s.Path, ["from"] = from.Path, ["fromClass"] = from.Class, ["to"] = to.Path, ["toClass"] = to.Class,
                ["toPackage"] = to.Package, ["fromAt"] = from.At, ["toAt"] = to.At,
                ["riseUnits"] = from.At != null && to.At != null ? Math.Round(to.At[2] - from.At[2], 1) : null,
                ["flatUnits"] = from.At != null && to.At != null ? Math.Round(Math.Sqrt((to.At[0] - from.At[0]) * (to.At[0] - from.At[0]) + (to.At[1] - from.At[1]) * (to.At[1] - from.At[1])), 1) : null,
                ["fromRegion"] = a, ["fromRegionNodes"] = regionSize[a], ["toRegion"] = b, ["toRegionNodes"] = regionSize[b],
                ["fromRegionPlain"] = Plain(a), ["toRegionPlain"] = Plain(b), ["need"] = need, ["plainOnFromSide"] = fromAreas,
                ["plainOnToSide"] = toAreas, ["verdict"] = verdict, ["floorBack"] = back, ["strictWalk"] = strictWalk,
            }, Json));
        }
        var starts = nodes.Where(n => n.Start).Select(n => regionOf[id[n.Key]]).ToHashSet();
        foreach (var group in byKey.Values.GroupBy(n => regionOf[id[n.Key]]).OrderByDescending(g => g.Count()).ThenBy(g => g.Key))
        {
            if (group.Count() < 5 && !touched.Contains(group.Key) && !starts.Contains(group.Key)) continue;
            var at = group.Where(n => n.At != null).ToList();
            writer.WriteLine(JsonSerializer.Serialize(new Dictionary<string, object>
            {
                ["kind"] = "region", ["game"] = Program.GameName, ["region"] = group.Key, ["nodes"] = group.Count(),
                ["packages"] = new SortedDictionary<string, int>(group.GroupBy(n => n.Package).ToDictionary(g => g.Key, g => g.Count())),
                ["playerStarts"] = group.Count(n => n.Start),
                ["centre"] = at.Count == 0 ? null : new[] { Math.Round(at.Average(n => n.At[0])), Math.Round(at.Average(n => n.At[1])), Math.Round(at.Average(n => n.At[2])) },
                ["minZ"] = at.Count == 0 ? null : Math.Round(at.Min(n => n.At[2])), ["maxZ"] = at.Count == 0 ? null : Math.Round(at.Max(n => n.At[2])),
                ["strictRegions"] = group.Select(n => strictOf[id[n.Key]]).Distinct().Count(),
            }, Json));
        }
        foreach (string line in crossingLines) writer.WriteLine(line);
        if (withNodes)
            foreach (Node n in byKey.Values.OrderBy(n => n.Key, StringComparer.Ordinal))
                writer.WriteLine(JsonSerializer.Serialize(new Dictionary<string, object>
                {
                    ["kind"] = "node", ["game"] = Program.GameName, ["package"] = n.Package, ["path"] = n.Path, ["class"] = n.Class,
                    ["at"] = n.At, ["region"] = regionOf[id[n.Key]], ["playerStart"] = n.Start,
                }, Json));
        if (withNodes)  // and the floor specs, to follow a route between two nodes offline
            foreach (Spec s in usable.Where(s => IsFloor(s.Class)).OrderBy(s => s.StartKey, StringComparer.Ordinal).ThenBy(s => s.Path, StringComparer.Ordinal))
                writer.WriteLine(JsonSerializer.Serialize(new Dictionary<string, object>
                {
                    ["kind"] = "floor", ["game"] = Program.GameName, ["package"] = s.Package, ["class"] = s.Class, ["from"] = s.StartKey,
                    ["to"] = s.EndKey, ["twoWay"] = TwoWay(s),
                }, Json));
        writer.WriteLine(JsonSerializer.Serialize(new Dictionary<string, object>
        {
            ["kind"] = "summary", ["game"] = Program.GameName, ["persistent"] = heads, ["packagesRead"] = files.Length, ["failed"] = failed,
            ["missingPackages"] = missing, ["navPoints"] = byKey.Count, ["reachSpecs"] = specs.Count, ["unresolvedEnds"] = unresolved,
            ["specsWithoutStart"] = noStart, ["regions"] = regionSize.Count, ["regionsOf5"] = regionSize.Values.Count(v => v >= 5),
            ["doorsShut"] = doorsShut, ["playerStarts"] = nodes.Count(n => n.Start), ["proximityJoins"] = joined, ["joinedClasses"] = islandClasses, ["floorBesideMoves"] = floorTaken,["verdicts"] = verdicts, ["seconds"] = Math.Round(started.Elapsed.TotalSeconds, 1),
        }, Json));
        Console.WriteLine($"{string.Join(",", heads)}: {files.Length} packages ({failed} failed, {missing.Length} missing), {byKey.Count} nav points, "
            + $"{specs.Count} reach specs ({unresolved} ends unresolved), {regionSize.Count} regions in {started.Elapsed.TotalSeconds:0} s -> {outPath}");
        foreach (var pair in verdicts) Console.WriteLine($"  {pair.Key}: {pair.Value}");
        return failed > 0 && files.Length == failed ? 1 : byKey.Count == 0 ? 1 : 0;
    }
}
