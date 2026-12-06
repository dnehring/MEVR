// SPDX-License-Identifier: GPL-3.0-only
using LegendaryExplorerCore.Unreal;

internal static class TaxiToc
{
    public static int Update(string source, string stagedPackage, string output)
    {
        var originalPath = Path.GetFullPath(source);
        if (File.Exists(output) || Path.GetFullPath(output).Equals(originalPath,StringComparison.OrdinalIgnoreCase))
            throw new IOException("TOC output must be new and separate from the input.");
        var original = new TOCBinFile(originalPath);
        var file = new FileInfo(stagedPackage);
        var entries = original.GetAllEntries();
        var target = entries.SingleOrDefault(e=>Path.GetFileName(e.name).Equals(file.Name,StringComparison.OrdinalIgnoreCase));
        if (target is null)
        {
            Console.WriteLine($"No entry for {file.Name} in {originalPath}.");
            return 3;
        }
        var before = entries.Select(e=>(e.name,e.flags,e.size)).ToArray();
        target.size = checked((int)file.Length);
        using (var content = original.Save())
        using (var outFile = new FileStream(output, FileMode.CreateNew, FileAccess.Write))
            outFile.Write(content.ToArray());
        var actual = new TOCBinFile(output).GetAllEntries().Select(e=>(e.name,e.flags,e.size)).ToArray();
        var expected = before.Select(e=>e.name == target.name ? (e.name,e.flags,target.size) : e).ToArray();
        if (!actual.SequenceEqual(expected)) throw new InvalidDataException("TOC readback differs from expected one-entry change.");
        Console.WriteLine($"Verified matching DLC TOC: {target.name} {target.size} bytes; all other entries preserved.");
        return 0;
    }
}

