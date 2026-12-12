// SPDX-License-Identifier: GPL-3.0-only
// The cabin's interior finishes (2026-12-08, the owner: "cheap and shiny"). Pass 1 drew the three authored interior zones
// (graphite, satin, amber) with the taxi's exterior roof material, a reflective vehicle paint, because cloned material
// instances failed in LE2 then. The hub pass (SteeringHubPatch) later proved the clone that works; this pass gives each
// interior zone its own instance of the game's vehicle material with our own textures and no environment reflection.
//
//   mevr-skycar interior-probe <pcc>                        the mesh's material slots and the vehicle material's parameters
//   mevr-skycar interior-build <pcc> <ME2 folder> <out> [name=value ...]
//
// The mesh's slots after pass 1 and the hub pass: 0 body, 1 the game's own interior (door cards, dash, console, A-pillar,
// steering stalk: the cutscene taxi's, with proper UVs), 2 glass (empty), 3 graphite, 4 satin, 5 amber (the lab's added
// parts, their UVs smeared across the atlas: so their textures are uniform finishes that read alike whatever the UVs),
// 6 the hub. The game's vehicle shader (Cinematice_Car_MASTER_MAT): Diffuse_Map; Specular_Stack G = specular strength,
// B = whether the diffuse map shows (the game interior's map: about 199; at 0 the surface renders a pale grey-blue whatever
// its diffuse: seen in the game 2026-12-09, the hub's near-black charcoal and the dash alike); Mask_Stack R = the paint colour's mask, G and B the head and tail lights (Light Intensity x the
// HeadLights / TailLights colours); VEH_ROV_ALL_Cube_Add_Value = the environment reflection (5 on the roof paint).
//
// Slot 1 keeps the game's diffuse and normal map and gets the game's specular map dimmed in linear light (a recipe over the
// player's own texture) and a weaker reflection; slots 3-5 get our own generated finishes (fixed seeds: the same pixels every
// build). Options (defaults in Settings): interiorCube, interiorSpec, graphite / satin / amber colours, spec, glow.
using System.Drawing;
using System.Globalization;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Packages.CloningImportingAndRelinking;
using LegendaryExplorerCore.Textures;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.BinaryConverters;
using Image = LegendaryExplorerCore.Textures.Image;
using NativeTexture = LegendaryExplorerCore.Unreal.Classes.Texture2D;

internal static class InteriorMaterials
{
    private const string TaxiMesh = "MEVR_Skycar_Taxi";
    private const string RoofMaterial = "CIN_VEH_AsariCar_Skel_MAT_2b";
    private const string HubMaterial = "MEVR_Skycar_Hub_Mat";
    private const string HubCharcoal = "MEVR_Skycar_Hub_Charcoal_Mat";

    private sealed class Settings
    {
        public float InteriorCube = 0.5f;     // the game interior's reflection (the roof paint's: 5)
        public float InteriorSpec = 0.3f;     // its specular map's strength, linear (1 = the game's)
        public float InteriorNormal = 1f;     // its normal map's relief (1 = the game's; less flattens the crinkle seen up close)
        public int[]? Graphite = null;        // sRGB, or null (graphite=game): slot 3 keeps the game's material (the pod's depth, owner 2026-12-08)
        public float GraphiteSpec = 0.04f;    // linear specular strength
        public int[] Satin = [72, 72, 75];
        public float SatinSpec = 0.16f;
        public int[] Amber = [150, 72, 22];
        public float AmberSpec = 0.10f;
        public float AmberGlow = 0f;          // Light Intensity on the amber trim (0: no emission)
        public int TrimMaskR = 0;             // the trims' Mask_Stack R (the shader's paint mask)
        public int TrimSpecB = 199;           // our materials' Specular_Stack B: the game interior's (its spec map's mean);
                                              // at 0 every finish rendered the same pale grey-blue whatever its colour (2026-12-09)
        public string? NearField = null;      // blender/export_taxi.py's nearfield folder: the near-field's textures and colours
        public float LeatherSpec = 0.06f;     // the near-field's finishes, linear specular strength
        public float StitchSpec = 0.08f;
        public float FloorSpec = 0.03f;
        public float DashSpec = 0.05f;

        public static Settings Parse(IEnumerable<string> pairs)
        {
            var s = new Settings();
            foreach (var pair in pairs)
            {
                var (key, value) = (pair.Split('=')[0].ToLowerInvariant(), pair.Split('=')[1]);
                float F() => float.Parse(value, CultureInfo.InvariantCulture);
                int[] C() => value.Split(',').Select(int.Parse).ToArray();
                switch (key)
                {
                    case "interiorcube": s.InteriorCube = F(); break;
                    case "interiorspec": s.InteriorSpec = F(); break;
                    case "interiornormal": s.InteriorNormal = F(); break;
                    case "graphite": s.Graphite = value == "game" ? null : C(); break;
                    case "graphitespec": s.GraphiteSpec = F(); break;
                    case "satin": s.Satin = C(); break;
                    case "satinspec": s.SatinSpec = F(); break;
                    case "amber": s.Amber = C(); break;
                    case "amberspec": s.AmberSpec = F(); break;
                    case "amberglow": s.AmberGlow = F(); break;
                    case "trimmaskr": s.TrimMaskR = (int)F(); break;
                    case "trimspecb": s.TrimSpecB = (int)F(); break;
                    case "nearfield": s.NearField = value; break;
                    case "leatherspec": s.LeatherSpec = F(); break;
                    case "stitchspec": s.StitchSpec = F(); break;
                    case "floorspec": s.FloorSpec = F(); break;
                    case "dashspec": s.DashSpec = F(); break;
                    default: throw new ArgumentException("unknown option " + key);
                }
            }
            return s;
        }
    }

    public static int Build(IMEPackage package, string source, string me2, string output, IEnumerable<string> options)
    {
        if (package.Game != MEGame.LE2 || File.Exists(output) || Path.GetFileName(source) != Path.GetFileName(output))
            throw new InvalidDataException("Use a fresh same-name LE2 output.");
        var s = Settings.Parse(options);
        var meshExport = package.FindExport(TaxiMesh);
        var mesh = ObjectBinary.From<SkeletalMesh>(meshExport);
        string Slot(int i) => package.GetEntry(mesh.Materials[i])?.ObjectName.Instanced ?? "";
        // The lab's v013 cabin: 7 slots; the near-field's (blender/export_taxi.py): 11, its four (6 leather, 7 stitch,
        // 8 floor, 9 dash) before the hub's.
        bool near = mesh.Materials.Length == 11;
        int hubSlot = mesh.Materials.Length - 1;
        int[] ours = near ? [1, 3, 4, 5, 6, 7, 8, 9] : [1, 3, 4, 5];
        if ((mesh.Materials.Length != 7 && !near) || ours.Any(i => Slot(i) != RoofMaterial) || Slot(hubSlot) != HubMaterial)
            throw new InvalidDataException("The cabin's material slots are not the hub pass's (run this after hub-build, once).");
        if (near != (s.NearField is not null))
            throw new InvalidDataException(near ? "The near-field cabin needs nearfield=<export_taxi.py's nearfield folder>."
                                                : "nearfield= is for the near-field cabin (11 slots); this one has 7.");
        var roof = package.GetUExport(mesh.Materials[1]);

        // Slot 1: the game's own specular map, dimmed in linear light (the green strength; the blue panel mask as it was).
        LegendaryExplorerCore.GameFilesystem.LE2Directory.DefaultGamePath = me2;
        var specParam = TextureParam(roof, "Specular_Stack");
        var gameSpec = package.GetEntry(specParam) as ExportEntry ?? throw new InvalidDataException("The roof's specular map is not in the package.");
        string temp = Path.Combine(Path.GetTempPath(), $"mevr-skycar-spec-{Environment.ProcessId}.png");
        if (!new NativeTexture(gameSpec).ExportToPNG(temp)) throw new InvalidDataException("Could not read the game's specular map.");
        Image interiorSpec;
        using (var bitmap = new Bitmap(temp))
        using (var half = new Bitmap(bitmap, bitmap.Width / 2, bitmap.Height / 2))
            interiorSpec = Pixels(half.Width, half.Height, (x, y) =>
            {
                var c = half.GetPixel(x, y);
                return (c.R, Srgb(Linear(c.G) * s.InteriorSpec), c.B);
            });
        File.Delete(temp);
        var interiorTextures = new List<(string, ExportEntry)>
            {("Specular_Stack", SteeringHubPatch.CreateTexture(package, "MEVR_Skycar_Interior_Spec", interiorSpec, srgb: true))};
        if (s.InteriorNormal < 1f)
        {
            // The game's normal map with its relief scaled toward flat (BC5 keeps only X and Y; the shader rebuilds Z).
            var gameNormal = package.GetEntry(TextureParam(roof, "Normal_Map")) as ExportEntry
                ?? throw new InvalidDataException("The roof's normal map is not in the package.");
            if (!new NativeTexture(gameNormal).ExportToPNG(temp)) throw new InvalidDataException("Could not read the game's normal map.");
            Image flatter;
            using (var bitmap = new Bitmap(temp))
            using (var half = new Bitmap(bitmap, bitmap.Width / 2, bitmap.Height / 2))
                flatter = Pixels(half.Width, half.Height, (x, y) =>
                {
                    var c = half.GetPixel(x, y);
                    byte Scale(byte v) => (byte)Math.Clamp((int)Math.Round(128 + (v - 128) * s.InteriorNormal), 0, 255);
                    return (Scale(c.R), Scale(c.G), 255);
                });
            File.Delete(temp);
            interiorTextures.Add(("Normal_Map", CreateTexture(package, "MEVR_Skycar_Interior_Norm", flatter, PixelFormat.BC5, srgb: false)));
        }
        var interior = Clone(package, roof, "MEVR_Skycar_Interior_Mat", s.InteriorCube, 0f, null, interiorTextures.ToArray());

        // BC5 like the game's normal maps: the shader rebuilds Z from X and Y (a DXT1 flat normal lit the trims pale).
        var flatNormal = CreateTexture(package, "MEVR_Skycar_Trim_Normal", SteeringHubPatch.Flat(128, 128, 255), PixelFormat.BC5, srgb: false);
        var noMask = SteeringHubPatch.CreateTexture(package, "MEVR_Skycar_Trim_Mask", SteeringHubPatch.Flat((byte)s.TrimMaskR, 0, 0), srgb: false);
        ExportEntry Finish(string name, int[] rgb, float spec, int seed, float grain, float glow)
        {
            var diffuse = SteeringHubPatch.CreateTexture(package, $"MEVR_Skycar_{name}_Diff", Grain(rgb, seed, grain), srgb: true);
            byte g = Srgb(spec);
            var specular = SteeringHubPatch.CreateTexture(package, $"MEVR_Skycar_{name}_Spec", SteeringHubPatch.Flat(0, g, (byte)s.TrimSpecB), srgb: true);
            var mask = glow > 0
                ? SteeringHubPatch.CreateTexture(package, $"MEVR_Skycar_{name}_Mask", SteeringHubPatch.Flat((byte)s.TrimMaskR, 255, 255), srgb: false)
                : noMask;
            float[]? lights = glow > 0 ? [rgb[0] / 255f, rgb[1] / 255f, rgb[2] / 255f, 1f] : null;
            return Clone(package, roof, $"MEVR_Skycar_{name}_Mat", 0f, glow, lights,
                ("Diffuse_Map", diffuse), ("Specular_Stack", specular), ("Normal_Map", flatNormal), ("Mask_Stack", mask));
        }
        var graphite = s.Graphite is null ? null : Finish("Graphite", s.Graphite, s.GraphiteSpec, 11, 3f, 0f);
        var satin = Finish("Satin", s.Satin, s.SatinSpec, 23, 2f, 0f);
        var amber = Finish("Amber", s.Amber, s.AmberSpec, 37, 2f, s.AmberGlow);

        var materials = mesh.Materials.ToArray();
        materials[1] = interior.UIndex;
        if (graphite is not null) materials[3] = graphite.UIndex;
        materials[4] = satin.UIndex;
        materials[5] = amber.UIndex;
        string nearNote = "";
        if (near)
        {
            // The near-field's parts: leather and stitching uniform finishes like the trims; the floor's woven tile and
            // the dash's two bakes (its colour with the console's trim pattern, its parting groove) from the export.
            using var file = File.OpenRead(Path.Combine(s.NearField!, "finishes.json"));
            var finishes = System.Text.Json.JsonDocument.Parse(file).RootElement;
            int[] Rgb(string part) => finishes.GetProperty(part).GetProperty("srgb").EnumerateArray().Select(e => e.GetInt32()).ToArray();
            string In(string name) => Path.Combine(s.NearField!, name);
            var leather = Finish("Leather", Rgb("leather"), s.LeatherSpec, 41, 3f, 0f);
            var stitch = Finish("Stitch", Rgb("stitch"), s.StitchSpec, 53, 2f, 0f);
            ExportEntry Textured(string name, string diffuse, string normal, float spec)
            {
                var diff = SteeringHubPatch.CreateTexture(package, $"MEVR_Skycar_{name}_Diff", LoadBake(In(diffuse), normal: false), srgb: true);
                var norm = CreateTexture(package, $"MEVR_Skycar_{name}_Norm", LoadBake(In(normal), normal: true), PixelFormat.BC5, srgb: false);
                var specular = SteeringHubPatch.CreateTexture(package, $"MEVR_Skycar_{name}_Spec", SteeringHubPatch.Flat(0, Srgb(spec), (byte)s.TrimSpecB), srgb: true);
                return Clone(package, roof, $"MEVR_Skycar_{name}_Mat", 0f, 0f, null,
                    ("Diffuse_Map", diff), ("Specular_Stack", specular), ("Normal_Map", norm), ("Mask_Stack", noMask));
            }
            var floor = Textured("Floor", "Floor_Weave_Diffuse.png", "Floor_Weave_Normal.png", s.FloorSpec);
            var dash = Textured("Dash", "Dash_Diffuse.png", "Dash_Groove_Normal.png", s.DashSpec);
            // The hub's housing in satin charcoal (nearfield.py's HUB_TINT): the hub pass's material, its colour darkened.
            var hubSource = package.GetUExport(mesh.Materials[hubSlot]);
            var hubDiffuse = package.GetEntry(TextureParam(hubSource, "Diffuse_Map")) as ExportEntry
                ?? throw new InvalidDataException("The hub's colour map is not in the package.");
            double[] tint = finishes.GetProperty("hub").GetProperty("tint").EnumerateArray().Select(e => e.GetDouble()).ToArray();
            if (!new NativeTexture(hubDiffuse).ExportToPNG(temp)) throw new InvalidDataException("Could not read the hub's colour map.");
            Image charcoal;
            using (var bitmap = new Bitmap(temp))
            {
                var argb = Argb(bitmap);
                int width = bitmap.Width;
                charcoal = Pixels(bitmap.Width, bitmap.Height, (x, y) =>
                {
                    int c = argb[y * width + x];
                    return (Srgb(Linear((byte)(c >> 16)) * tint[0]), Srgb(Linear((byte)(c >> 8)) * tint[1]), Srgb(Linear((byte)c) * tint[2]));
                });
            }
            File.Delete(temp);
            // Its specular map the hub pass's strength (16, linear) with the trims' B.
            var hub = Clone(package, hubSource, HubCharcoal, 0f, 0f, null,
                ("Diffuse_Map", SteeringHubPatch.CreateTexture(package, "MEVR_Skycar_Hub_Charcoal_Diff", charcoal, srgb: true)),
                ("Specular_Stack", SteeringHubPatch.CreateTexture(package, "MEVR_Skycar_Hub_Charcoal_Spec",
                    SteeringHubPatch.Flat(0, 16, (byte)s.TrimSpecB), srgb: false)));
            materials[6] = leather.UIndex;
            materials[7] = stitch.UIndex;
            materials[8] = floor.UIndex;
            materials[9] = dash.UIndex;
            materials[hubSlot] = hub.UIndex;
            nearNote = $"; near-field leather {string.Join(",", Rgb("leather"))}, stitching {string.Join(",", Rgb("stitch"))}, woven floor, baked dash, hub x{tint[0]}";
        }
        mesh.Materials = materials;
        meshExport.WriteBinary(mesh);
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(output))!);
        package.Save(output, compress: true);

        using var baseline = MEPackageHandler.OpenMEPackage(source, forceLoadFromDisk: true);
        using var reopened = MEPackageHandler.OpenMEPackage(output, forceLoadFromDisk: true);
        var changed = baseline.Exports.Where(e => e.ClassName != "ShaderCache" &&
            !e.Data.AsSpan().SequenceEqual(reopened.GetUExport(e.UIndex).Data)).Select(e => e.UIndex).ToArray();
        var read = ObjectBinary.From<SkeletalMesh>(reopened.GetUExport(meshExport.UIndex));
        string ReadSlot(int i) => reopened.GetEntry(read.Materials[i])?.ObjectName.Instanced ?? "";
        if (!changed.SequenceEqual(new[] {meshExport.UIndex}) || ReadSlot(1) != "MEVR_Skycar_Interior_Mat" ||
            ReadSlot(3) != (graphite is null ? Slot(3) : "MEVR_Skycar_Graphite_Mat") || ReadSlot(4) != "MEVR_Skycar_Satin_Mat" || ReadSlot(5) != "MEVR_Skycar_Amber_Mat" ||
            ReadSlot(0) != Slot(0) || ReadSlot(hubSlot) != (near ? HubCharcoal : HubMaterial) ||
            (near && (ReadSlot(6) != "MEVR_Skycar_Leather_Mat" || ReadSlot(7) != "MEVR_Skycar_Stitch_Mat" ||
                      ReadSlot(8) != "MEVR_Skycar_Floor_Mat" || ReadSlot(9) != "MEVR_Skycar_Dash_Mat")) ||
            !read.LODModels.Single().IndexBuffer.AsSpan().SequenceEqual(mesh.LODModels.Single().IndexBuffer))
            throw new InvalidDataException("The interior materials or the protected package data failed readback.");
        Console.WriteLine($"PASS interior finishes: game interior (reflection {s.InteriorCube}, specular x{s.InteriorSpec}), " +
            $"graphite {(s.Graphite is null ? "the game's" : string.Join(",", s.Graphite))}, satin {string.Join(",", s.Satin)}, amber {string.Join(",", s.Amber)} glow {s.AmberGlow}{nearNote}");
        return 0;
    }

    internal static ExportEntry CreateTexture(IMEPackage package, string name, Image pixels, PixelFormat format, bool srgb)
    {
        var group = new NameReference("TEXTUREGROUP_Environment", 1025);
        var export = NativeTexture.CreateTexture(package, name, pixels.mipMaps[0].origWidth, pixels.mipMaps[0].origHeight, format, true, null, group);
        var props = export.GetProperties();
        props.AddOrReplaceProp(new BoolProperty(srgb, "SRGB"));
        var texture = new NativeTexture(export);
        texture.Replace(pixels, props, isPackageStored: true, forcedNewFormat: format, forceMipping: true);
        var binary = ObjectBinary.From<UTexture2D>(export);
        binary.TextureGuid = Guid.NewGuid();
        export.WriteBinary(binary);
        return export;
    }

    // A Blender bake for the game: the texels no face uses (black: the bake leaves them) filled, so they never bleed into the
    // faces' edges at the smaller mips; a colour bake's with its commonest colour, a normal map's flat. Blender's tangent
    // space has +Y up the texture, the game's down it: a normal map's green is flipped.
    internal static Image LoadBake(string path, bool normal)
    {
        using var bitmap = new Bitmap(path);
        var argb = Argb(bitmap);
        // Black, and the near-black ring the bake's margin leaves round it (no finish of ours is that dark: the dash's
        // graphite is about 52, the floor's darkest groove 40).
        static bool Unbaked(int c) => Math.Max(Math.Max((c >> 16) & 0xFF, (c >> 8) & 0xFF), c & 0xFF) < 24;
        int fill = normal ? 0x8080FF : argb.Where(c => !Unbaked(c)).GroupBy(c => c & 0xFFFFFF).MaxBy(g => g.Count())!.Key;
        int width = bitmap.Width;
        return Pixels(bitmap.Width, bitmap.Height, (x, y) =>
        {
            int c = argb[y * width + x];
            if (Unbaked(c)) c = fill;
            byte r = (byte)(c >> 16), g = (byte)(c >> 8), b = (byte)c;
            return normal ? (r, (byte)(255 - g), b) : (r, g, b);
        });
    }

    private static int[] Argb(Bitmap bitmap)
    {
        var rect = new Rectangle(0, 0, bitmap.Width, bitmap.Height);
        var data = bitmap.LockBits(rect, System.Drawing.Imaging.ImageLockMode.ReadOnly, System.Drawing.Imaging.PixelFormat.Format32bppArgb);
        var argb = new int[bitmap.Width * bitmap.Height];
        try
        {
            for (int y = 0; y < bitmap.Height; y++)
                System.Runtime.InteropServices.Marshal.Copy(data.Scan0 + y * data.Stride, argb, y * bitmap.Width, bitmap.Width);
        }
        finally { bitmap.UnlockBits(data); }
        return argb;
    }

    private static int TextureParam(ExportEntry material, string name) =>
        material.GetProperty<ArrayProperty<StructProperty>>("TextureParameterValues")!
            .Single(p => p.GetProp<NameProperty>("ParameterName").Value.Instanced == name).GetProp<ObjectProperty>("ParameterValue").Value;

    // The hub's working clone (SteeringHubPatch.BuildHubMaterial): a top-level copy of the game's instance, not a forced
    // export, with fresh GUIDs.
    private static ExportEntry Clone(IMEPackage package, ExportEntry source, string name, float cube, float light, float[]? lights,
        params (string Param, ExportEntry Texture)[] textures)
    {
        var material = EntryCloner.CloneEntry(source);
        material.ObjectName = name;
        material.idxLink = 0;
        material.ExportFlags &= ~UnrealFlags.EExportFlags.ForcedExport;
        var props = material.GetProperties();
        var slots = props.GetProp<ArrayProperty<StructProperty>>("TextureParameterValues");
        foreach (var (param, texture) in textures)
            slots.Single(p => p.GetProp<NameProperty>("ParameterName").Value.Instanced == param)
                .GetProp<ObjectProperty>("ParameterValue").Value = texture.UIndex;
        foreach (var p in props.GetProp<ArrayProperty<StructProperty>>("ScalarParameterValues"))
        {
            var param = p.GetProp<NameProperty>("ParameterName").Value.Instanced;
            if (param == "VEH_ROV_ALL_Cube_Add_Value") p.GetProp<FloatProperty>("ParameterValue").Value = cube;
            if (param == "Light Intensity") p.GetProp<FloatProperty>("ParameterValue").Value = light;
        }
        if (lights != null)
            foreach (var p in props.GetProp<ArrayProperty<StructProperty>>("VectorParameterValues"))
            {
                var colour = p.GetProp<StructProperty>("ParameterValue").Properties;
                foreach (var (channel, value) in new[] {"R", "G", "B", "A"}.Zip(lights))
                    colour.GetProp<FloatProperty>(channel).Value = value;
            }
        props.AddOrReplaceProp(CommonStructs.GuidProp(Guid.NewGuid(), "m_Guid"));
        props.AddOrReplaceProp(CommonStructs.GuidProp(Guid.NewGuid(), "LightingGuid"));
        material.WriteProperties(props);
        return material;
    }

    internal static double Linear(byte v) { double c = v / 255.0; return c <= .04045 ? c / 12.92 : Math.Pow((c + .055) / 1.055, 2.4); }
    internal static byte Srgb(double linear)
    {
        double l = Math.Clamp(linear, 0, 1);
        double c = l <= .0031308 ? l * 12.92 : 1.055 * Math.Pow(l, 1 / 2.4) - .055;
        return (byte)Math.Round(c * 255);
    }

    internal static Image Pixels(int width, int height, Func<int, int, (byte R, byte G, byte B)> pixel)
    {
        var bgr = new byte[width * height * 3];
        for (int y = 0; y < height; y++)
            for (int x = 0; x < width; x++)
            {
                var (r, g, b) = pixel(x, y);
                int at = (y * width + x) * 3;
                (bgr[at], bgr[at + 1], bgr[at + 2]) = (b, g, r);
            }
        return Image.LoadFromRaw(bgr, PixelFormat.RGB, width, height);
    }

    // A uniform finish with a faint, fine grain (+-amplitude in sRGB steps, value noise over two octaves; the seed fixes it).
    internal static Image Grain(int[] rgb, int seed, float amplitude)
    {
        const int size = 256;
        float Hash(int x, int y) { unchecked { uint h = (uint)(x * 374761393 + y * 668265263 + seed * 2147483647); h = (h ^ (h >> 13)) * 1274126177; return ((h ^ (h >> 16)) & 0xFFFF) / 65535f; } }
        float Noise(float x, float y, int period)
        {
            int x0 = (int)x, y0 = (int)y;
            float fx = x - x0, fy = y - y0;
            float At(int i, int j) => Hash((x0 + i) % period, (y0 + j) % period);
            float top = At(0, 0) + (At(1, 0) - At(0, 0)) * fx, bottom = At(0, 1) + (At(1, 1) - At(0, 1)) * fx;
            return top + (bottom - top) * fy;
        }
        return Pixels(size, size, (x, y) =>
        {
            float n = .65f * Noise(x / 2f, y / 2f, size / 2) + .35f * Noise(x / 16f, y / 16f, size / 16) - .5f;
            byte C(int v) => (byte)Math.Clamp((int)Math.Round(v + n * 2 * amplitude), 0, 255);
            return (C(rgb[0]), C(rgb[1]), C(rgb[2]));
        });
    }

    public static int Probe(IMEPackage package)
    {
        var export = package.FindExport(TaxiMesh);
        var mesh = ObjectBinary.From<SkeletalMesh>(export);
        var lod = mesh.LODModels.Single();
        for (int i = 0; i < mesh.Materials.Length; i++)
        {
            var entry = package.GetEntry(mesh.Materials[i]);
            int faces = lod.Sections.Where(s => s.MaterialIndex == i).Sum(s => s.NumTriangles);
            Console.WriteLine($"slot {i}: {entry?.InstancedFullPath} ({entry?.ClassName}), {faces} triangles");
        }
        foreach (var material in mesh.Materials.Distinct().Select(package.GetEntry).OfType<ExportEntry>())
            Describe(material, "");
        return 0;
    }

    // material-graph: a material's expression graph, each expression with its inputs and constants, then the material's
    // own inputs (DiffuseColor, SpecularColor, EmissiveColor...): what each parameter feeds.
    public static int Graph(IMEPackage package, string name)
    {
        var material = package.Exports.FirstOrDefault(e => e.ClassName == "Material" &&
            (e.InstancedFullPath == name || e.ObjectName.Instanced == name))
            ?? throw new InvalidDataException($"No material {name} in the package.");
        var props = material.GetProperties();
        var expressions = (props.GetProp<ArrayProperty<ObjectProperty>>("Expressions") ?? new ArrayProperty<ObjectProperty>("x"))
            .Select(o => package.GetEntry(o.Value)).OfType<ExportEntry>().ToList();
        string Id(int uIndex)
        {
            int i = expressions.FindIndex(e => e.UIndex == uIndex);
            var e = i < 0 ? package.GetEntry(uIndex) : expressions[i];
            string param = e is ExportEntry x && x.GetProperty<NameProperty>("ParameterName") is { } n ? $" '{n.Value.Instanced}'" : "";
            return $"#{i} {e?.ClassName.Replace("MaterialExpression", "")}{param}";
        }
        string Props(PropertyCollection collection)
        {
            var parts = new List<string>();
            foreach (var p in collection)
            {
                string key = p.Name.Instanced;
                switch (p)
                {
                    case StructProperty s when s.GetProp<ObjectProperty>("Expression") is { } link:
                        if (link.Value == 0) break;
                        int mask = new[] { "MaskR", "MaskG", "MaskB", "MaskA" }.Select((m, k) => s.GetProp<IntProperty>(m)?.Value > 0 ? 1 << k : 0).Sum();
                        string channels = s.GetProp<IntProperty>("Mask")?.Value > 0 ? "." + string.Concat("RGBA".Where((_, k) => (mask & (1 << k)) != 0)) : "";
                        parts.Add($"{key} <- {Id(link.Value)}{channels}");
                        break;
                    case FloatProperty f: parts.Add($"{key}={f.Value.ToString(CultureInfo.InvariantCulture)}"); break;
                    case IntProperty n when key is not ("EditorX" or "EditorY"): parts.Add($"{key}={n.Value}"); break;
                    case BoolProperty b: parts.Add($"{key}={b.Value}"); break;
                    case EnumProperty en: parts.Add($"{key}={en.Value.Instanced}"); break;
                    case StructProperty s when key is "DefaultValue" or "Constant":
                        parts.Add($"{key}=({string.Join(",", s.Properties.OfType<FloatProperty>().Select(v => v.Value.ToString("0.###", CultureInfo.InvariantCulture)))})");
                        break;
                }
            }
            return string.Join("; ", parts);
        }
        for (int i = 0; i < expressions.Count; i++)
            Console.WriteLine($"{Id(expressions[i].UIndex)}: {Props(expressions[i].GetProperties())}");
        Console.WriteLine($"{material.InstancedFullPath}: {Props(props)}");
        return 0;
    }

    // texture-mips: each mip of a texture as the game would read it (storage, size, mean colour): a top mip that reads right
    // says nothing about the smaller ones the game samples at a distance.
    public static int Mips(IMEPackage package, string name)
    {
        var export = package.Exports.FirstOrDefault(e => e.ClassName == "Texture2D" && (e.InstancedFullPath == name || e.ObjectName.Instanced == name))
            ?? throw new InvalidDataException($"No texture {name} in the package.");
        var texture = new NativeTexture(export);
        var format = Image.getPixelFormatType(texture.TextureFormat);
        Console.WriteLine($"{export.InstancedFullPath} {texture.TextureFormat} srgb={export.GetProperty<BoolProperty>("SRGB")?.Value ?? true} " +
            $"neverStream={export.GetProperty<BoolProperty>("NeverStream")?.Value} group={export.GetProperty<EnumProperty>("LODGroup")?.Value.Instanced}");
        foreach (var mip in texture.Mips)
        {
            if (mip.storageType == StorageTypes.empty) { Console.WriteLine($"  {mip.width}x{mip.height} empty"); continue; }
            var raw = texture.GetImageBytesForMip(mip, package.Game, true, out _);
            int w = mip.width, h = mip.height;
            var argb = Image.convertRawToARGB(raw, ref w, ref h, format);
            long r = 0, g = 0, b = 0; int n = argb.Length / 4;
            for (int i = 0; i < n; i++) { b += argb[i * 4]; g += argb[i * 4 + 1]; r += argb[i * 4 + 2]; }
            Console.WriteLine($"  {mip.width}x{mip.height} {mip.storageType} mean {r / n},{g / n},{b / n}");
        }
        return 0;
    }

    private static void Describe(IEntry entry, string indent)
    {
        Console.WriteLine($"{indent}{entry.InstancedFullPath} ({entry.ClassName})");
        if (entry is not ExportEntry export) return;
        var props = export.GetProperties();
        foreach (var p in props.GetProp<ArrayProperty<StructProperty>>("TextureParameterValues") ?? new ArrayProperty<StructProperty>("x"))
        {
            var value = p.GetProp<ObjectProperty>("ParameterValue");
            var texture = value == null || value.Value == 0 ? null : export.FileRef.GetEntry(value.Value);
            string size = texture is ExportEntry t && t.ClassName == "Texture2D"
                ? $" {t.GetProperty<IntProperty>("SizeX")?.Value}x{t.GetProperty<IntProperty>("SizeY")?.Value} " +
                  $"{t.GetProperty<EnumProperty>("Format")?.Value.Instanced} srgb={t.GetProperty<BoolProperty>("SRGB")?.Value ?? true}"
                : "";
            Console.WriteLine($"{indent}  texture {p.GetProp<NameProperty>("ParameterName")?.Value.Instanced} = {texture?.InstancedFullPath}{size}");
        }
        foreach (var p in props.GetProp<ArrayProperty<StructProperty>>("ScalarParameterValues") ?? new ArrayProperty<StructProperty>("x"))
            Console.WriteLine($"{indent}  scalar {p.GetProp<NameProperty>("ParameterName")?.Value.Instanced} = {p.GetProp<FloatProperty>("ParameterValue")?.Value}");
        foreach (var p in props.GetProp<ArrayProperty<StructProperty>>("VectorParameterValues") ?? new ArrayProperty<StructProperty>("x"))
        {
            var c = p.GetProp<StructProperty>("ParameterValue")?.Properties;
            Console.WriteLine($"{indent}  vector {p.GetProp<NameProperty>("ParameterName")?.Value.Instanced} = " +
                $"({c?.GetProp<FloatProperty>("R")?.Value}, {c?.GetProp<FloatProperty>("G")?.Value}, {c?.GetProp<FloatProperty>("B")?.Value}, {c?.GetProp<FloatProperty>("A")?.Value})");
        }
        var parent = props.GetProp<ObjectProperty>("Parent");
        if (parent != null && parent.Value != 0) Describe(export.FileRef.GetEntry(parent.Value), indent + "  ");
        if (export.ClassName == "Material")
        {
            var expressions = props.GetProp<ArrayProperty<ObjectProperty>>("Expressions") ?? new ArrayProperty<ObjectProperty>("x");
            foreach (var e in expressions.Select(o => export.FileRef.GetEntry(o.Value)).OfType<ExportEntry>())
            {
                var name = e.GetProperty<NameProperty>("ParameterName")?.Value.Instanced;
                if (name != null) Console.WriteLine($"{indent}  expression {e.ClassName} {name}");
            }
        }
    }
}
