// SPDX-License-Identifier: GPL-3.0-only
using System;
using System.IO;
using System.Linq;
using System.Text.Json;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Packages.CloningImportingAndRelinking;
using LegendaryExplorerCore.Textures;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.BinaryConverters;
using LegendaryExplorerCore.Unreal.Classes;
using PortraitMorph = LegendaryExplorerCore.Unreal.BinaryConverters.BioMorphFace;

namespace Mevr.Rig;

internal static class PortraitAssets
{
    public static int BuildQuietLevelPreview(string[] args)
    {
        string output = Program.Arg(args, "--out");
        if (args.Length < 4 || string.IsNullOrWhiteSpace(output) || Directory.Exists(output) || File.Exists(output))
            throw new ArgumentException("portrait-quiet-preview <LE3 scene package> --out <new folder> --game LE3");

        string input = args[1];
        static bool IsLevelLive(ExportEntry entry) => !entry.IsForcedExport &&
            entry.ClassName == "SFXSeqEvt_LevelIsLive" &&
            entry.InstancedFullPath.StartsWith("TheWorld.PersistentLevel.", StringComparison.Ordinal);

        using var package = MEPackageHandler.OpenMEPackage(input, forceLoadFromDisk: true);
        if (package.Game != Lex.Game || package.Game != MEGame.LE3)
            throw new InvalidOperationException("The quiet portrait preview requires an LE3 scene package");
        var events = package.Exports.Where(IsLevelLive).ToArray();
        if (events.Length == 0)
            throw new InvalidOperationException("The scene has no local level-live event to disable");

        Directory.CreateDirectory(output);
        string copy = Path.Combine(output, Path.GetFileName(input));
        foreach (var entry in events)
        {
            entry.WriteProperty(new BoolProperty(false, "bEnabled"));
            entry.WriteProperty(new ArrayProperty<StructProperty>("OutputLinks"));
        }
        package.Save(copy);
        using var saved = MEPackageHandler.OpenMEPackage(copy, forceLoadFromDisk: true);
        var readback = saved.Exports.Where(IsLevelLive).ToArray();
        if (readback.Length != events.Length || readback.Any(entry =>
            entry.GetProperty<BoolProperty>("bEnabled")?.Value != false ||
            entry.GetProperty<ArrayProperty<StructProperty>>("OutputLinks")?.Count != 0))
            throw new InvalidOperationException("The quiet event settings did not persist");
        Console.WriteLine($"{copy}: disabled {events.Length} level-live event(s) for private staging");
        return 0;
    }

    public static int BuildTocPreview(string[] args)
    {
        if (args.Length < 4 || File.Exists(args[3]))
            throw new ArgumentException("portrait-toc-preview <original TOC> <replacement package> <new TOC> [more replacement packages]");
        var toc = new TOCBinFile(args[1]);
        var entries = toc.GetAllEntries().ToArray();
        var replacements = new[] { args[2] }.Concat(args.Skip(4)).Select(path =>
        {
            string name = Path.GetFileName(path);
            var matching = entries.Where(e => Path.GetFileName(e.name).Equals(name, StringComparison.OrdinalIgnoreCase)).ToArray();
            if (matching.Length != 1)
                throw new InvalidOperationException($"Expected exactly one TOC entry for {name}");
            return (Entry: matching[0], Size: checked((int)new FileInfo(path).Length));
        }).ToArray();
        if (replacements.Select(item => item.Entry.name).Distinct(StringComparer.OrdinalIgnoreCase).Count() != replacements.Length)
            throw new InvalidOperationException("A replacement package was listed more than once for the same TOC");
        foreach (var (entry, size) in replacements)
            entry.size = size;
        using (var stream = toc.Save())
            File.WriteAllBytes(args[3], stream.ToArray());
        var written = new TOCBinFile(args[3]).GetAllEntries().ToArray();
        foreach (var (entry, size) in replacements)
        {
            var verified = written.SingleOrDefault(e => e.name == entry.name);
            if (verified == null || verified.size != size || verified.flags != entry.flags)
                throw new InvalidOperationException($"TOC readback differs for {entry.name}");
            Console.WriteLine($"{verified.name} {verified.size} bytes flags {verified.flags:X}");
        }
        return 0;
    }

    public static int InspectSceneProps(string[] args)
    {
        using var package = MEPackageHandler.OpenMEPackage(args[1], forceLoadFromDisk: true);
        foreach (var entry in package.Exports.Where(e => !e.IsForcedExport && e.InstancedFullPath.StartsWith("TheWorld.PersistentLevel.")
                     && e.ClassName is "StaticMeshComponent" or "ParticleSystemComponent" or "Emitter"))
        {
            var references = entry.GetProperties().OfType<ObjectProperty>()
                .Select(p => $"{p.Name.Instanced}={package.GetEntry(p.Value)?.InstancedFullPath}");
            Console.WriteLine($"{entry.ClassName} {entry.InstancedFullPath} {string.Join(" ", references)}");
        }
        return 0;
    }

    public static int BuildHiddenPropPreview(string[] args)
    {
        string output = Program.Arg(args, "--out");
        string[] paths = args.Skip(2).TakeWhile(a => !a.StartsWith("--")).ToArray();
        if (paths.Length == 0 || string.IsNullOrWhiteSpace(output) || Directory.Exists(output) || File.Exists(output))
            throw new ArgumentException("portrait-hide-preview <package> <prop component path> [...] --out <new folder>");
        Directory.CreateDirectory(output);
        string copy = Path.Combine(output, Path.GetFileName(args[1]));
        File.Copy(args[1], copy);
        using (var package = MEPackageHandler.OpenMEPackage(copy, forceLoadFromDisk: true))
        {
            if (package.Game != Lex.Game)
                throw new InvalidOperationException($"Expected {Lex.Game}, found {package.Game} in {package.FilePath}");
            foreach (string path in paths)
            {
                var entry = package.Exports.Single(e => !e.IsForcedExport && e.InstancedFullPath == path);
                if (entry.ClassName is not ("StaticMeshComponent" or "ParticleSystemComponent" or "Emitter"))
                    throw new InvalidOperationException($"Not a supported scene prop: {entry.ClassName} {path}");
                entry.WriteProperty(new BoolProperty(true, entry.ClassName == "Emitter" ? "bHidden" : "HiddenGame"));
            }
            package.Save();
        }
        using var saved = MEPackageHandler.OpenMEPackage(copy, forceLoadFromDisk: true);
        foreach (string path in paths)
        {
            var entry = saved.Exports.Single(e => e.InstancedFullPath == path);
            if (entry.GetProperty<BoolProperty>(entry.ClassName == "Emitter" ? "bHidden" : "HiddenGame")?.Value != true)
                throw new InvalidOperationException($"Hide value did not persist on {path}");
            Console.WriteLine($"Hidden {entry.ClassName} {path}");
        }
        return 0;
    }

    public static int BuildMaterialPreview(string[] args)
    {
        string output = Program.Arg(args, "--out");
        if (args.Length < 4 || string.IsNullOrWhiteSpace(output) || Directory.Exists(output) || File.Exists(output))
            throw new ArgumentException("portrait-material-preview <package> <source instance> <recipient instance> --out <new folder>");
        Directory.CreateDirectory(output);
        string copy = Path.Combine(output, Path.GetFileName(args[1]));
        File.Copy(args[1], copy);
        using (var package = MEPackageHandler.OpenMEPackage(copy, forceLoadFromDisk: true))
        {
            if (package.Game != Lex.Game)
                throw new InvalidOperationException($"Expected {Lex.Game}, found {package.Game} in {package.FilePath}");
            ExportEntry Identify(string path) => package.Exports.Single(e => e.InstancedFullPath == path && e.ClassName == "MaterialInstanceConstant");
            var source = Identify(args[2]);
            var recipient = Identify(args[3]);
            // All object and name indices refer to the same package. Preserve recipient identity and copy the
            // compiled instance data, including its parent and all per-texture overrides.
            recipient.Data = source.Data.ToArray();
            package.Save();
        }
        using var saved = MEPackageHandler.OpenMEPackage(copy, forceLoadFromDisk: true);
        var sourceData = saved.Exports.Single(e => e.InstancedFullPath == args[2]).Data;
        var recipientData = saved.Exports.Single(e => e.InstancedFullPath == args[3]).Data;
        if (!sourceData.SequenceEqual(recipientData))
            throw new InvalidOperationException("Material preview readback differs from the source instance");
        Console.WriteLine(copy);
        return 0;
    }

    public static int BuildWardrobePreview(string[] args)
    {
        string output = Program.Arg(args, "--out");
        if (args.Length < 7 || string.IsNullOrWhiteSpace(output) || Directory.Exists(output) || File.Exists(output))
            throw new ArgumentException("portrait-wardrobe-preview <stage package> <actor path> <body property> <source package> <outfit mesh path> <first-slot material path> --out <new folder>");

        using var source = MEPackageHandler.OpenMEPackage(args[4], forceLoadFromDisk: true);
        var sourceMesh = source.Exports.Single(e => e.InstancedFullPath == args[5] && e.ClassName == "SkeletalMesh");
        var sourceMaterial = source.Exports.Single(e => e.InstancedFullPath == args[6] && e.ClassName is "MaterialInstanceConstant" or "Material");
        var isolatedSlot = Program.Arg(args, "--body-slot");
        var hideProperty = Program.Arg(args, "--hide-component");
        Directory.CreateDirectory(output);
        string copy = Path.Combine(output, Path.GetFileName(args[1]));
        File.Copy(args[1], copy);
        string componentPath;
        string[] materialPaths;
        const string previewMesh = "PortraitWardrobeBody";
        using (var stage = MEPackageHandler.OpenMEPackage(copy, forceLoadFromDisk: true))
        {
            if (stage.Game != Lex.Game || source.Game != stage.Game)
                throw new InvalidOperationException("The wardrobe and stage must belong to the selected game");
            var actor = stage.Exports.Single(e => e.InstancedFullPath == args[2]);
            var component = stage.GetEntry(actor.GetProperty<ObjectProperty>(args[3])?.Value ?? 0) as ExportEntry;
            if (component?.ClassName != "SkeletalMeshComponent" || component.Parent != actor)
                throw new InvalidOperationException($"{args[3]} does not identify a body component belonging to {args[2]}");
            componentPath = component.InstancedFullPath;
            if (hideProperty != null)
            {
                var hidden = stage.GetEntry(actor.GetProperty<ObjectProperty>(hideProperty)?.Value ?? 0) as ExportEntry;
                if (hidden?.ClassName != "SkeletalMeshComponent" || hidden.Parent != actor || hidden == component)
                    throw new InvalidOperationException("Expected a separate skeletal component from the same actor");
                hidden.WriteProperty(new BoolProperty(true,"HiddenGame"));
                hidden.WriteProperty(new BoolProperty(true,"bOnlyOwnerSee"));
                Console.WriteLine($"Hidden original component {hidden.InstancedFullPath}");
            }
            var report = new Report();
            var mesh = Port.Mesh(sourceMesh, stage, previewMesh, report);
            var binary = ObjectBinary.From<SkeletalMesh>(mesh);
            var originalMaterials = ObjectBinary.From<SkeletalMesh>(sourceMesh).Materials;
            if (isolatedSlot != null)
            {
                int donorSlot = int.Parse(isolatedSlot);
                if (donorSlot < 0 || donorSlot >= originalMaterials.Length || originalMaterials[donorSlot] != sourceMaterial.UIndex)
                    throw new InvalidOperationException("The isolated body section must reference the requested source material");
                foreach (var lod in binary.LODModels)
                {
                    lod.Sections = lod.Sections.Where(section => section.MaterialIndex == donorSlot).ToArray();
                    if (lod.Sections.Length == 0) throw new InvalidOperationException("A wardrobe LOD has no body section");
                    for (int i = 0; i < lod.Sections.Length; i++) lod.Sections[i].MaterialIndex = 0;
                }
                originalMaterials = new[] { sourceMaterial.UIndex };
                binary.Materials = new int[1];
            }
            materialPaths = new string[originalMaterials.Length];
            var overrides = new ArrayProperty<ObjectProperty>("Materials");
            for (int slot = 0; slot < originalMaterials.Length; slot++)
            {
                var donor = slot == 0 ? sourceMaterial : source.GetEntry(originalMaterials[slot]) as ExportEntry;
                if (donor == null)
                    throw new InvalidOperationException($"Outfit material {slot} is not embedded in {source.FilePath}");
                var notes = EntryExporter.ExportExportToPackage(donor, stage, out IEntry material);
                foreach (var note in notes)
                    Console.WriteLine($"Wardrobe material {slot}: {note.Message}");
                materialPaths[slot] = material.InstancedFullPath;
                binary.Materials[slot] = material.UIndex;
                overrides.Add(new ObjectProperty(material.UIndex));
            }
            mesh.WriteBinary(binary);
            component.WriteProperty(new ObjectProperty(mesh.UIndex, "SkeletalMesh"));
            component.WriteProperty(overrides);
            stage.Save();
        }
        using var saved = MEPackageHandler.OpenMEPackage(copy, forceLoadFromDisk: true);
        var body = saved.Exports.Single(e => e.InstancedFullPath == componentPath);
        var meshReference = saved.GetEntry(body.GetProperty<ObjectProperty>("SkeletalMesh").Value);
        var materialReferences = body.GetProperty<ArrayProperty<ObjectProperty>>("Materials")
            .Select(p => saved.GetEntry(p.Value)?.InstancedFullPath);
        if (meshReference?.InstancedFullPath != previewMesh || !materialReferences.SequenceEqual(materialPaths))
            throw new InvalidOperationException("Wardrobe mesh or material failed package readback");
        if (isolatedSlot != null)
        {
            var binary = ObjectBinary.From<SkeletalMesh>((ExportEntry)meshReference);
            if (binary.Materials.Length != 1 || binary.LODModels.Any(lod =>
                lod.Sections.Length == 0 || lod.Sections.Any(section => section.MaterialIndex != 0)))
                throw new InvalidOperationException("Wardrobe body section failed package readback");
        }
        Console.WriteLine($"{componentPath} wears {previewMesh} with {string.Join(", ", materialPaths)} in {copy}");
        return 0;
    }

    public static int BuildMaterialScalarPreview(string[] args)
    {
        string output = Program.Arg(args, "--out");
        if (args.Length < 5 || string.IsNullOrWhiteSpace(output) || Directory.Exists(output) || File.Exists(output)
            || !float.TryParse(args[4], System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out float value)
            || !float.IsFinite(value))
            throw new ArgumentException("portrait-material-scalar-preview <package> <material instance path> <scalar name> <value> --out <new folder>");
        Directory.CreateDirectory(output);
        string copy = Path.Combine(output, Path.GetFileName(args[1]));
        File.Copy(args[1], copy);
        ExportEntry Material(IMEPackage package) => package.Exports.Single(e => e.InstancedFullPath == args[2] && e.ClassName == "MaterialInstanceConstant");
        StructProperty Parameter(ArrayProperty<StructProperty> parameters) => parameters.Single(p => p.GetProp<NameProperty>("ParameterName")?.Value.Instanced == args[3]);
        float before;
        using (var package = MEPackageHandler.OpenMEPackage(copy, forceLoadFromDisk: true))
        {
            if (package.Game != Lex.Game)
                throw new InvalidOperationException($"Expected {Lex.Game}, found {package.Game} in {package.FilePath}");
            var material = Material(package);
            var parameters = material.GetProperty<ArrayProperty<StructProperty>>("ScalarParameterValues");
            var scalar = Parameter(parameters).GetProp<FloatProperty>("ParameterValue");
            before = scalar.Value;
            scalar.Value = value;
            material.WriteProperty(parameters);
            package.Save();
        }
        using var saved = MEPackageHandler.OpenMEPackage(copy, forceLoadFromDisk: true);
        if (Parameter(Material(saved).GetProperty<ArrayProperty<StructProperty>>("ScalarParameterValues")).GetProp<FloatProperty>("ParameterValue").Value != value)
            throw new InvalidOperationException("The material scalar failed package readback");
        Console.WriteLine($"{args[3]}: {before:R} -> {value:R} in {copy}");
        return 0;
    }

    // Build a local comparison package with a lossless face diffuse. The installed package is read only.
    public static int BuildTexturePreview(string[] args)
    {
        string output = Program.Arg(args, "--out");
        if (args.Length < 4 || string.IsNullOrWhiteSpace(output) || Directory.Exists(output) || File.Exists(output))
        {
            Console.Error.WriteLine("mevr-rig portrait-texture-preview <package> <texture full path> <png> --out <new folder> [--game LE1|LE2|LE3] [--native-format]");
            return 2;
        }

        Directory.CreateDirectory(output);
        string copy = Path.Combine(output, Path.GetFileName(args[1]));
        File.Copy(args[1], copy);
        bool nativeFormat = args.Contains("--native-format", StringComparer.OrdinalIgnoreCase);
        string expectedFormat = "PF_A8R8G8B8";
        using (var package = MEPackageHandler.OpenMEPackage(copy, forceLoadFromDisk: true))
        {
            if (package.Game != Lex.Game)
                throw new InvalidOperationException($"Expected {Lex.Game}, found {package.Game} in {package.FilePath}");

            var export = FindTexture(package, args[2]);
            var texture = new Texture2D(export);
            var original = texture.GetTopMip();
            PixelFormat format = nativeFormat ? Image.getPixelFormatType(texture.TextureFormat) : PixelFormat.ARGB;
            if (nativeFormat)
                expectedFormat = texture.TextureFormat;
            var image = Image.LoadFromFile(args[3], PixelFormat.ARGB);
            if (image.mipMaps[0].width != original.width || image.mipMaps[0].height != original.height)
                throw new InvalidOperationException("Preview image must have the dimensions of the original top mip");
            if (args.Contains("--stock-readback", StringComparer.OrdinalIgnoreCase) &&
                !texture.ExportToPNG(Path.Combine(output, "stock.png")))
                throw new InvalidOperationException("Could not read back the original texture");

            Console.WriteLine($"{export.InstancedFullPath}: {original.width}×{original.height} {texture.TextureFormat}");
            foreach (string message in texture.Replace(image, export.GetProperties(), isPackageStored: true,
                         forcedNewFormat: format, forceMipping: true))
                Console.WriteLine(message);
            package.Save();
        }

        using var saved = MEPackageHandler.OpenMEPackage(copy, forceLoadFromDisk: true);
        var readback = new Texture2D(FindTexture(saved, args[2]));
        if (readback.TextureFormat != expectedFormat || !readback.ExportToPNG(Path.Combine(output, "readback.png")))
            throw new InvalidOperationException($"Could not read back the expected {expectedFormat} package preview: {readback.TextureFormat}");
        Console.WriteLine($"{copy} | {readback.TextureFormat} | {readback.Mips.Count} mips");
        return 0;
    }

    private static ExportEntry FindTexture(IMEPackage package, string path) => package.Exports.Single(entry =>
        entry.ClassName == "Texture2D" && entry.InstancedFullPath.Equals(path, StringComparison.OrdinalIgnoreCase));

    public static int Run(string[] args)
    {
        string output = Program.Arg(args, "--out");
        if (args.Length < 3 || string.IsNullOrWhiteSpace(output) || Directory.Exists(output))
        {
            Console.Error.WriteLine("mevr-rig portrait-assets <package> <mesh> --out <new folder> [--texture <full path>] [--links <object path prefix>] [--game LE1|LE2|LE3]");
            return 2;
        }

        using var package = MEPackageHandler.OpenMEPackage(args[1], forceLoadFromDisk: true);
        if (package.Game != Lex.Game)
            throw new InvalidOperationException($"Expected {Lex.Game}, found {package.Game} in {package.FilePath}");

        var export = Lex.FindMesh(package, args[2]);
        var mesh = ObjectBinary.From<SkeletalMesh>(export);
        var lod = mesh.LODModels[0];
        string morphPath = Program.Arg(args, "--morph");
        string morphPackagePath = Program.Arg(args, "--morph-package");
        if ((morphPath == null) != (morphPackagePath == null))
            throw new ArgumentException("An actor morph requires both --morph and --morph-package");
        System.Numerics.Vector3[] morphPositions = null;
        if (morphPath != null)
        {
            using var morphPackage = MEPackageHandler.OpenMEPackage(morphPackagePath, forceLoadFromDisk: true);
            if (morphPackage.Game != package.Game)
                throw new InvalidOperationException("The portrait morph and mesh must belong to the same game");
            var morph = morphPackage.Exports.Single(e => e.ClassName == "BioMorphFace" && e.InstancedFullPath == morphPath);
            morphPositions = ObjectBinary.From<PortraitMorph>(morph).LODs.FirstOrDefault();
            if (morphPositions == null || morphPositions.Length != lod.VertexBufferGPUSkin.VertexData.Length)
                throw new InvalidOperationException("The portrait morph does not match the selected head's LOD 0 vertex count");
        }
        var vertices = lod.VertexBufferGPUSkin.VertexData.Select((vertex, index) => new
        {
            position = morphPositions == null
                ? new[] { vertex.Position.X, vertex.Position.Y, vertex.Position.Z }
                : new[] { morphPositions[index].X, morphPositions[index].Y, morphPositions[index].Z },
            uv = new[] { (float)vertex.UV.X, (float)vertex.UV.Y },
            normal = morphPositions == null
                ? new[] { vertex.TangentZ.X / 127.5f - 1, vertex.TangentZ.Y / 127.5f - 1, vertex.TangentZ.Z / 127.5f - 1 }
                : null,
        }).ToArray();

        int TriangleCount(SkelMeshSection section)
        {
            int count = section.NumTriangles;
            // One LE2 hair section packs upper bits into the count. Only accept the low word when
            // an exhaustive single section starts at zero and accounts for the entire index buffer.
            if (lod.Sections.Length == 1 && section.BaseIndex == 0 && count > 0xffff
                && (count & 0xffff) * 3 == lod.IndexBuffer.Length)
                count &= 0xffff;
            if (count < 0 || (long)section.BaseIndex + (long)count * 3 > lod.IndexBuffer.Length)
                throw new InvalidOperationException($"Section {section.MaterialIndex} exceeds the LOD 0 index buffer of {export.InstancedFullPath}");
            return count;
        }
        var sections = lod.Sections.Select(section => new
        {
            slot = section.MaterialIndex,
            triangles = Enumerable.Range(0, TriangleCount(section)).Select(triangle =>
            {
                int index = (int)section.BaseIndex + triangle * 3;
                return new[] { (int)lod.IndexBuffer[index], (int)lod.IndexBuffer[index + 1], (int)lod.IndexBuffer[index + 2] };
            }).ToArray(),
        }).ToArray();
        string texturePath = Program.Arg(args, "--texture");
        ExportEntry texture = texturePath == null ? null : FindTexture(package, texturePath);
        string linkPrefix = Program.Arg(args, "--links");
        var links = linkPrefix == null ? null : package.Exports
            .Where(entry => entry.InstancedFullPath.StartsWith(linkPrefix, StringComparison.OrdinalIgnoreCase))
            .Select(entry => new
            {
                path = entry.InstancedFullPath,
                type = entry.ClassName,
                archetype = entry.Archetype?.InstancedFullPath,
                references = entry.GetProperties().OfType<ObjectProperty>().Select(reference => new
                {
                    name = reference.Name.Instanced,
                    target = package.GetEntry(reference.Value)?.InstancedFullPath,
                }).ToArray(),
                parameterName = entry.GetProperty<NameProperty>("ParameterName")?.Value.Instanced,
                parameterDefault = entry.GetProperty<FloatProperty>("DefaultValue")?.Value,
                scalarParameters = (entry.GetProperty<ArrayProperty<StructProperty>>("ScalarParameterValues") ??
                    new ArrayProperty<StructProperty>("ScalarParameterValues")).Select(parameter => new
                {
                    name = parameter.GetProp<NameProperty>("ParameterName")?.Value.Instanced,
                    value = parameter.GetProp<FloatProperty>("ParameterValue")?.Value,
                }).ToArray(),
                textureParameters = (entry.GetProperty<ArrayProperty<StructProperty>>("TextureParameterValues") ??
                    new ArrayProperty<StructProperty>("TextureParameterValues")).Select(parameter => new
                {
                    name = parameter.GetProp<NameProperty>("ParameterName")?.Value.Instanced,
                    target = package.GetEntry(parameter.GetProp<ObjectProperty>("ParameterValue")?.Value ?? 0)?.InstancedFullPath,
                }).ToArray(),
                vectorParameters = (entry.GetProperty<ArrayProperty<StructProperty>>("VectorParameterValues") ??
                    new ArrayProperty<StructProperty>("VectorParameterValues")).Select(parameter => new
                {
                    name = parameter.GetProp<NameProperty>("ParameterName")?.Value.Instanced,
                    rgba = parameter.GetProp<StructProperty>("ParameterValue")?.Properties.OfType<FloatProperty>()
                        .ToDictionary(channel => channel.Name.Instanced, channel => channel.Value),
                }).ToArray(),
            }).ToArray();

        Directory.CreateDirectory(output);
        if (texture != null)
            new Texture2D(texture).ExportToPNG(Path.Combine(output, "diffuse.png"));

        using var destination = File.Create(Path.Combine(output, "surface.json"));
        JsonSerializer.Serialize(destination, new
        {
            game = package.Game.ToString(),
            package = package.FilePath,
            mesh = export.InstancedFullPath,
            morph = morphPath,
            texture = texture?.InstancedFullPath,
            materials = mesh.Materials.Select(index => package.GetEntry(index)?.InstancedFullPath).ToArray(),
            vertices,
            sections,
            links,
        });
        return 0;
    }
}
