// SPDX-License-Identifier: GPL-3.0-only
// mevr-rig movie: a Scaleform movie and the images beside it, from the player's own game files (the owner, 2026-12-01: "using the
// games own icons would be best"; ME2's and ME3's power icons are images beside their wheel's movie, not vector art as ME1's).
// `movie <package> <path prefix> --out <folder>` writes every GFxMovieInfo under that path as <name>.gfx (its RawData: what
// mevr-gfx-dump reads) and every Texture2D under it as <name>.png. The files are the player's game data: local, never committed or
// shipped. Uses Legendary Explorer's library (GPL-3.0).
using System;
using System.IO;
using System.Linq;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Unreal;

namespace Mevr.Rig;

internal static class Movies
{
    public static int Run(string[] args)
    {
        if (args.Length < 3)
        {
            Console.Error.WriteLine("mevr-rig movie <package> <path prefix, e.g. GUI_SF_ME2_PowerWheel> --out <folder>");
            return 2;
        }
        string outDir = Program.Arg(args, "--out") ?? ".";
        Directory.CreateDirectory(outDir);
        string prefix = args[2];
        using var package = MEPackageHandler.OpenMEPackage(args[1], forceLoadFromDisk: true);
        int movies = 0, images = 0, failed = 0;
        foreach (var export in package.Exports.Where(e => e.InstancedFullPath.StartsWith(prefix, StringComparison.OrdinalIgnoreCase)))
        {
            string name = export.ObjectName.Instanced;
            try
            {
                if (export.ClassName == "GFxMovieInfo")
                {
                    byte[] bytes = export.GetProperty<ImmutableByteArrayProperty>("RawData")?.Bytes
                                   ?? export.GetProperty<ArrayProperty<ByteProperty>>("RawData")?.Select(b => b.Value).ToArray();
                    if (bytes == null || bytes.Length == 0)
                    {
                        Console.WriteLine($"{export.InstancedFullPath}: no RawData");
                        ++failed;
                        continue;
                    }
                    File.WriteAllBytes(Path.Combine(outDir, name + ".gfx"), bytes);
                    Console.WriteLine($"{export.InstancedFullPath}: {bytes.Length} bytes -> {name}.gfx");
                    ++movies;
                }
                else if (export.ClassName == "Texture2D")
                {
                    var texture = new LegendaryExplorerCore.Unreal.Classes.Texture2D(export);
                    string file = Path.Combine(outDir, name + ".png");
                    texture.ExportToPNG(file);
                    var top = texture.GetTopMip();
                    Console.WriteLine($"{export.InstancedFullPath}: {top.width}x{top.height} {texture.TextureFormat} -> {name}.png");
                    ++images;
                }
            }
            catch (Exception ex)
            {
                Console.WriteLine($"{export.InstancedFullPath}: {ex.GetType().Name}: {ex.Message}");
                ++failed;
            }
        }
        Console.WriteLine($"{movies} movies, {images} images, {failed} failed -> {outDir}");
        return movies + images > 0 ? 0 : 1;
    }
}
