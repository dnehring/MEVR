// SPDX-License-Identifier: MIT
// MEVR_RIG_PROFILE=1: the time a verb spends in each named stage, summed over every call and every thread, printed at the end
// (`profile <stage> <seconds> s in <calls> calls`). Off, a stage costs one branch.
using System;
using System.Collections.Concurrent;
using System.Diagnostics;
using System.Linq;
using System.Threading;

namespace Mevr.Rig;

internal static class Profile
{
    public static readonly bool On = Environment.GetEnvironmentVariable("MEVR_RIG_PROFILE") == "1";
    static readonly ConcurrentDictionary<string, long[]> Totals = new();  // ticks, calls

    public readonly struct Scope : IDisposable
    {
        readonly string name;
        readonly long start;
        public Scope(string name) { this.name = name; start = On ? Stopwatch.GetTimestamp() : 0; }
        public void Dispose()
        {
            if (!On || name == null) return;
            long[] t = Totals.GetOrAdd(name, _ => new long[2]);
            Interlocked.Add(ref t[0], Stopwatch.GetTimestamp() - start);
            Interlocked.Increment(ref t[1]);
        }
    }

    public static Scope Stage(string name) => new(On ? name : null);

    public static void Print()
    {
        if (!On) return;
        foreach (var (name, t) in Totals.OrderByDescending(kv => kv.Value[0]))
        {
            Console.WriteLine($"profile {name} {t[0] / (double)Stopwatch.Frequency:0.00} s in {t[1]} calls");
        }
    }
}
