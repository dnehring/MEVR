// SPDX-License-Identifier: GPL-3.0-only
// The conversation scanner (research/59 "The scan"): finds Legendary Explorer's assemblies, then scans.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Runtime.Loader;

namespace Mevr.ConversationScan;

internal static class Program
{
    internal static string GameName { get; private set; } = "LE1";

    public static int Main(string[] args)
    {
        if (args.Length < 2)
        {
            Console.Error.WriteLine("conversation-scan <CookedPCConsole> <out.jsonl.gz> --geometry <region.json> --game LE1|LE2|LE3  local static collision and trigger hulls");
            Console.Error.WriteLine("conversation-scan <CookedPCConsole> <out.jsonl> [--game LE1|LE2|LE3 (LE3: --script, --class-dump and --sequence only)] [--lex-dir <Legendary Explorer nightly>] [--only <text>]");
            Console.Error.WriteLine("conversation-scan <CookedPCConsole> <out.jsonl> --wheels [--only <file text>] [--isb <ISACT folder>]  every line as text (Thespian mode, research/70)");
            Console.Error.WriteLine("conversation-scan <ISACT folder> <out folder> --vo-extract <list.tsv>  lines' recordings as WAV (Thespian mode's bench, research/70)");
            Console.Error.WriteLine("conversation-scan <CookedPCConsole> <out> --state-events <id,id,...> [--game LE2 --only <package>]   direct serialized state-transition elements");
            Console.Error.WriteLine("conversation-scan <BioGame> <out.jsonl> --hands-census [--game LE1|LE2|LE3] [--only <text>] [--threads n]  scripted scenes where Shepard's hands may act (research/74)");
            Console.Error.WriteLine("conversation-scan <BioGame> <out.jsonl> --pose-census [--game LE2|LE3] [--only <text>] [--threads n]  every conversation line's poses, facings, cuts and animations' pelvis curves (research/103)");
            Console.Error.WriteLine("conversation-scan <BioGame> <out.jsonl> --traversal-census [--game LE1|LE2|LE3] [--only <text>] [--threads n]  ladders, cover moves and traversal classes (research/81)");
            Console.Error.WriteLine("conversation-scan <BioGame> <out.jsonl> --nav-graph <BioP_package>[,<more>] [--game LE2|LE3] [--with-nodes] [--doors-shut] [--threads n]  a level's walking regions and the traversal moves it requires (research/81 section 9)");
            Console.Error.WriteLine("conversation-scan <BioGame> <out.jsonl> --power-census [--game LE1|LE2|LE3] [--threads n]  power classes, defaults, talent tables, power config (research/86)");
            Console.Error.WriteLine("conversation-scan <CookedPCConsole> <out.txt> --references <name,name,...>  which level objects point at those conversations");
            Console.Error.WriteLine("conversation-scan <CookedPCConsole> <out.txt> --class-dump <Class> [--only <file text>] [--with-defaults]  every object of a class, its properties (with its default objects)");
            Console.Error.WriteLine("conversation-scan <BioGame> <out.jsonl> --class-census <regex> [--game LE1|LE2|LE3] [--only <file text>] [--threads n]  which packages hold which classes (research/90)");
            Console.Error.WriteLine("conversation-scan <CookedPCConsole> <out.txt> --script <Class.Function> [--only <file text>]  a script function or state, decompiled (game code: never commit it)");
            return 2;
        }
        int gameIndex = Array.IndexOf(args, "--game");
        if (gameIndex >= 0)
        {
            if (gameIndex + 1 >= args.Length || (args[gameIndex + 1] != "LE1" && args[gameIndex + 1] != "LE2" && args[gameIndex + 1] != "LE3")
                || args.Count(a => a == "--game") != 1)
            {
                Console.Error.WriteLine("--game requires exactly one LE1, LE2 or LE3 value.");
                return 2;
            }
            GameName = args[gameIndex + 1];
        }
        // ME3: the plain scan with ME2's inspection (conversations, their line matinees and whom their tracks act on, starts,
        // level matinees: research/le2-conversations-in-world.md section 7), scripts, classes and (since research/81 section 9)
        // a level's sequences as ME2's; not its state events.
        if (GameName == "LE3" && args.Any(a => a is "--state-events" or "--wheels" or "--vo-extract" or "--references"))
        {
            Console.Error.WriteLine("LE3 reads only the plain scan, scripts, classes and sequences (--script, --class-dump, --sequence): its state events, wheels, audio and references are not implemented.");
            return 2;
        }
        if (GameName == "LE2" && args.Any(a => a is "--wheels" or "--vo-extract" or "--references"))
        {
            Console.Error.WriteLine("LE2 wheels/audio and reference search are not implemented; use the read-only scan, class, script, sequence or scoped state-event inspection modes.");
            return 2;
        }
        string lexDir = args.SkipWhile(a => a != "--lex-dir").Skip(1).FirstOrDefault()
            ?? Environment.GetEnvironmentVariable("MEVR_LEX_DIR")
            ?? typeof(Program).Assembly.GetCustomAttributes<AssemblyMetadataAttribute>().FirstOrDefault(a => a.Key == "LexDir")?.Value;
        if (lexDir == null || !File.Exists(Path.Combine(lexDir, "LegendaryExplorerCore.dll")))
        {
            Console.Error.WriteLine($"No LegendaryExplorerCore.dll in '{lexDir}': pass --lex-dir.");
            return 2;
        }
        lexDir = Path.GetFullPath(lexDir);
        AssemblyLoadContext.Default.Resolving += (context, name) =>
        {
            string path = Path.Combine(lexDir, name.Name + ".dll");
            return File.Exists(path) ? context.LoadFromAssemblyPath(path) : null;
        };
        AssemblyLoadContext.Default.ResolvingUnmanagedDll += (assembly, name) =>
        {
            foreach (string folder in new[] { lexDir, Path.Combine(lexDir, "runtimes", "win-x64", "native") })
            {
                foreach (string candidate in new[] { name, name + ".dll" })
                {
                    string path = Path.Combine(folder, candidate);
                    if (File.Exists(path))
                    {
                        return NativeLibrary.Load(path);
                    }
                }
            }
            return IntPtr.Zero;
        };
        // In its own method: nothing of LEC may be touched before the resolver above is up.
        try
        {
            return Dispatch(args);
        }
        catch (Exception e)
        {
            Console.Error.WriteLine($"{e.GetType().Name}: {e.Message}");
            return 1;
        }
    }

    private static int Dispatch(string[] args)
    {
        if (args.Contains("--self-test"))
        {
            return InspectionTests.Run();
        }
        if (GameName is "LE2" or "LE3")
        {
            string source = Path.GetFullPath(args[0]).TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar);
            string output = Path.GetFullPath(args[1]);
            if (File.Exists(output) || Directory.Exists(output)
                || output.Equals(source, StringComparison.OrdinalIgnoreCase)
                || output.StartsWith(source + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase))
                throw new IOException("LE2 and LE3 inspection require a new output file outside the input package directory.");
        }
        if (args.Contains("--geometry"))
            return Geometry.Run(args[0], args[1], args.SkipWhile(a => a != "--geometry").Skip(1).First());
        if (args.SkipWhile(a => a != "--pose-probe").Skip(1).FirstOrDefault() is { } probe)
        {
            return PoseCensus.Probe(args[0], args[1], probe);
        }
        if (args.Contains("--pose-census"))
        {
            string threads = args.SkipWhile(a => a != "--threads").Skip(1).FirstOrDefault();
            return PoseCensus.Run(args[0], args[1], args.SkipWhile(a => a != "--only").Skip(1).FirstOrDefault(),
                threads != null ? int.Parse(threads) : 4);
        }
        if (args.Contains("--rig-census"))
        {
            string threads = args.SkipWhile(a => a != "--threads").Skip(1).FirstOrDefault();
            return RigCensus.Run(args[0], args[1], args.SkipWhile(a => a != "--only").Skip(1).FirstOrDefault(),
                threads != null ? int.Parse(threads) : 4);
        }
        if (args.Contains("--hands-census"))
        {
            string threads = args.SkipWhile(a => a != "--threads").Skip(1).FirstOrDefault();
            return HandsCensus.Run(args[0], args[1], args.SkipWhile(a => a != "--only").Skip(1).FirstOrDefault(),
                threads != null ? int.Parse(threads) : 4);
        }
        string navGraph = args.SkipWhile(a => a != "--nav-graph").Skip(1).FirstOrDefault();
        if (navGraph != null)
        {
            string threads = args.SkipWhile(a => a != "--threads").Skip(1).FirstOrDefault();
            return NavGraph.Run(args[0], args[1], navGraph, threads != null ? int.Parse(threads) : 4, args.Contains("--with-nodes"), args.Contains("--doors-shut"));
        }
        string missionGraph = args.SkipWhile(a => a != "--mission-graph").Skip(1).FirstOrDefault();
        if (missionGraph != null)
        {
            string threads = args.SkipWhile(a => a != "--threads").Skip(1).FirstOrDefault();
            return MissionGraph.Run(args[0], args[1], missionGraph, threads != null ? int.Parse(threads) : 6);
        }
        if (args.Contains("--plot-events"))
        {
            return MissionGraph.PlotEvents(args[0], args[1]);
        }
        if (args.Contains("--traversal-census"))
        {
            string threads = args.SkipWhile(a => a != "--threads").Skip(1).FirstOrDefault();
            return TraversalCensus.Run(args[0], args[1], args.SkipWhile(a => a != "--only").Skip(1).FirstOrDefault(),
                threads != null ? int.Parse(threads) : 4);
        }
        if (args.Contains("--power-census"))
        {
            string threads = args.SkipWhile(a => a != "--threads").Skip(1).FirstOrDefault();
            return PowerCensus.Run(args[0], args[1], threads != null ? int.Parse(threads) : 4);
        }
        string voExtract = args.SkipWhile(a => a != "--vo-extract").Skip(1).FirstOrDefault();
        if (voExtract != null)
        {
            return VoExtract.Run(args[0], args[1], voExtract);
        }
        if (args.Contains("--wheels"))
        {
            return Wheels.Run(args[0], args[1], args.SkipWhile(a => a != "--only").Skip(1).FirstOrDefault(),
                args.SkipWhile(a => a != "--isb").Skip(1).FirstOrDefault());
        }
        string stateEvents = args.SkipWhile(a => a != "--state-events").Skip(1).FirstOrDefault();
        if (stateEvents != null)
        {
            return StateEvents.Run(args[0], args[1], stateEvents, args.SkipWhile(a => a != "--only").Skip(1).FirstOrDefault());
        }
        string sequence = args.SkipWhile(a => a != "--sequence").Skip(1).FirstOrDefault();
        if (sequence != null)
        {
            return SequenceDump.Run(args[0], args[1], sequence);
        }
        string script = args.SkipWhile(a => a != "--script").Skip(1).FirstOrDefault();
        if (script != null)
        {
            return ScriptDump.Run(args[0], args[1], script, args.SkipWhile(a => a != "--only").Skip(1).FirstOrDefault());
        }
        string classCensus = args.SkipWhile(a => a != "--class-census").Skip(1).FirstOrDefault();
        if (classCensus != null)
        {
            string threads = args.SkipWhile(a => a != "--threads").Skip(1).FirstOrDefault();
            return ClassCensus.Run(args[0], args[1], classCensus, args.SkipWhile(a => a != "--only").Skip(1).FirstOrDefault(),
                threads != null ? int.Parse(threads) : 6);
        }
        string classDump = args.SkipWhile(a => a != "--class-dump").Skip(1).FirstOrDefault();
        if (classDump != null)
        {
            return ClassDump.Run(args[0], args[1], classDump, args.SkipWhile(a => a != "--only").Skip(1).FirstOrDefault(),
                args.Contains("--with-defaults"));
        }
        string references = args.SkipWhile(a => a != "--references").Skip(1).FirstOrDefault();
        if (references != null)
        {
            return References.Run(args[0], args[1], references);
        }
        return Scan.Run(args[0], args[1], args.SkipWhile(a => a != "--only").Skip(1).FirstOrDefault());
    }
}
