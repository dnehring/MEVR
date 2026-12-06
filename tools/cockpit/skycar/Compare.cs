// SPDX-License-Identifier: GPL-3.0-only
// `mevr-skycar compare <a.pcc> <b.pcc>`: whether two builds of the chase package hold the same content, GUIDs set aside.
// The passes that make materials or textures mint fresh GUIDs (TaxiPatch's swatches, SteeringHubPatch, Legendary Explorer's
// shader-map copies), so two runs of one pass never match byte for byte; this compares what the game reads instead:
// the export table (path, class, flags), every export's properties with Guid structs zeroed, its binary (textures by their
// decompressed mips; elsewhere equal, or differing only in runs of at most 16 bytes, reported as GUID-like), the names and
// imports. Exit 0 the same, 1 different (each difference printed), 2 usage.
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Unreal;

internal static class Compare
{
    public static int Run(string pathA, string pathB)
    {
        using var a = MEPackageHandler.OpenMEPackage(pathA, forceLoadFromDisk: true);
        using var b = MEPackageHandler.OpenMEPackage(pathB, forceLoadFromDisk: true);
        int differences = 0;
        void Differ(string what) { if (++differences <= 60) Console.WriteLine("DIFF " + what); }

        var importsA = a.Imports.Select(i => i.InstancedFullPath + " " + i.ClassName).OrderBy(s => s, StringComparer.Ordinal).ToList();
        var importsB = b.Imports.Select(i => i.InstancedFullPath + " " + i.ClassName).OrderBy(s => s, StringComparer.Ordinal).ToList();
        foreach (var only in importsA.Except(importsB)) Differ("import only in A: " + only);
        foreach (var only in importsB.Except(importsA)) Differ("import only in B: " + only);

        var exportsB = Index(b);
        var seen = new HashSet<string>(StringComparer.Ordinal);
        int guidLike = 0, textures = 0, same = 0;
        foreach (var (key, x) in Index(a))
        {
            seen.Add(key);
            if (!exportsB.TryGetValue(key, out var y)) { Differ("export only in A: " + key); continue; }
            if (x.ClassName != y.ClassName) { Differ($"class {key}: {x.ClassName} / {y.ClassName}"); continue; }
            if (x.ObjectFlags != y.ObjectFlags) Differ($"object flags {key}: {x.ObjectFlags} / {y.ObjectFlags}");
            if (x.ExportFlags != y.ExportFlags) Differ($"export flags {key}: {x.ExportFlags} / {y.ExportFlags}");
            if (!x.IsDefaultObject && x.ClassName != "Class")
            {
                byte[] propsA = Normalized(x), propsB = Normalized(y);
                if (!propsA.AsSpan().SequenceEqual(propsB)) Differ($"properties {key} ({x.ClassName})");
            }
            var binA = x.GetBinaryData();
            var binB = y.GetBinaryData();
            if (binA.AsSpan().SequenceEqual(binB)) { same++; continue; }
            if (x.ClassName is "Texture2D" or "LightMapTexture2D" or "ShadowMapTexture2D")
            {
                if (SameMips(x, y)) { textures++; continue; }
                Differ($"texture mips {key}");
                continue;
            }
            if (OnlyShortRuns(binA, binB)) { guidLike++; continue; }
            Differ($"binary {key} ({x.ClassName}): {binA.Length} / {binB.Length} bytes");
        }
        foreach (var key in exportsB.Keys.Where(k => !seen.Contains(k))) Differ("export only in B: " + key);
        Console.WriteLine($"{a.ExportCount} / {b.ExportCount} exports; binary equal {same}, GUID-like runs only {guidLike}, " +
            $"textures equal by mips {textures}; differences {differences}");
        Console.WriteLine(differences == 0 ? "SAME (GUIDs aside)" : "DIFFERENT");
        return differences == 0 ? 0 : 1;
    }

    // Exports by their instanced path; a path two exports share gets its order of appearance.
    private static Dictionary<string, ExportEntry> Index(IMEPackage package)
    {
        var map = new Dictionary<string, ExportEntry>(StringComparer.Ordinal);
        foreach (var e in package.Exports)
        {
            string key = e.InstancedFullPath + " " + e.ClassName;
            for (int n = 2; map.ContainsKey(key); n++) key = e.InstancedFullPath + " " + e.ClassName + "#" + n;
            map[key] = e;
        }
        return map;
    }

    private static byte[] Normalized(ExportEntry export)
    {
        var props = export.GetProperties();
        var targets = new List<string>();
        Normalize(props, export.FileRef, targets);
        using var stream = new MemoryStream();
        props.WriteTo(new LegendaryExplorerCore.Gammtek.IO.EndianWriter(stream), export.FileRef, false);
        var written = new System.Text.StringBuilder(Convert.ToHexString(stream.ToArray()));
        foreach (var target in targets) written.Append('|').Append(target);  // object references by what they point to
        return System.Text.Encoding.UTF8.GetBytes(written.ToString());
    }

    // Guid structs zeroed; object references replaced by their target's path and class (export numbers differ when two builds
    // create exports in another order).
    private static void Normalize(PropertyCollection props, IMEPackage package, List<string> targets)
    {
        foreach (var property in props)
        {
            if (property is StructProperty s)
            {
                if (s.StructType == "Guid")
                    foreach (var field in s.Properties.OfType<IntProperty>()) field.Value = 0;
                else Normalize(s.Properties, package, targets);
            }
            else if (property is ObjectProperty o) Target(o);
            else if (property is ArrayProperty<ObjectProperty> objects) foreach (var item in objects) Target(item);
            else if (property is ArrayProperty<StructProperty> array)
                foreach (var item in array) Normalize(item.Properties, package, targets);
        }

        void Target(ObjectProperty o)
        {
            var entry = o.Value == 0 ? null : package.GetEntry(o.Value);
            targets.Add(entry == null ? "null" : entry.InstancedFullPath + " " + entry.ClassName);
            o.Value = 0;
        }
    }

    private static bool SameMips(ExportEntry x, ExportEntry y)
    {
        var tx = new LegendaryExplorerCore.Unreal.Classes.Texture2D(x);
        var ty = new LegendaryExplorerCore.Unreal.Classes.Texture2D(y);
        if (tx.Mips.Count != ty.Mips.Count) return false;
        for (int i = 0; i < tx.Mips.Count; i++)
        {
            if (tx.Mips[i].storageType == StorageTypes.empty && ty.Mips[i].storageType == StorageTypes.empty) continue;
            if (!tx.GetImageBytesForMip(tx.Mips[i], x.Game, true, out _).AsSpan()
                    .SequenceEqual(ty.GetImageBytesForMip(ty.Mips[i], y.Game, true, out _))) return false;
        }
        return true;
    }

    // Equal length, and every differing byte inside a 16-byte window where at least 13 bytes differ: two freshly minted GUIDs
    // differ in about 15.9 of 16 places, a changed index or count (a material reference, a size) in one to four.
    private static bool OnlyShortRuns(byte[] p, byte[] q)
    {
        if (p.Length != q.Length) return false;
        int coveredTo = 0;
        for (int i = 0; i < p.Length; i++)
        {
            if (p[i] == q[i] || i < coveredTo) continue;
            bool found = false;
            for (int w = Math.Max(0, i - 15); w <= i && w + 16 <= p.Length; w++)
            {
                int differ = 0;
                for (int k = w; k < w + 16; k++) if (p[k] != q[k]) differ++;
                if (differ >= 13) { coveredTo = w + 16; found = true; break; }
            }
            if (!found) return false;
        }
        return true;
    }
}
