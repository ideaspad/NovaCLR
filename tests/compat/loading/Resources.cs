using System.Globalization;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
using System.Resources;
using System.Runtime.Loader;
using System.Text;

string output = Path.GetFullPath(args.Single());
Directory.CreateDirectory(output);
Version version = new(1, 0, 0, 0);
AssemblyName runtime = Assembly.Load("System.Runtime").GetName();
const MethodAttributes methodFlags = MethodAttributes.Public | MethodAttributes.Static;

byte[] WriteMessages(string? culture)
{
    using var stream = new MemoryStream();
    using var writer = new ResourceWriter(stream);
    writer.AddResource("Title", culture ?? "default");
    writer.AddResource("MixedCase", "exact");
    if (culture == null)
    {
        writer.AddResource("Fallback", "main");
        writer.AddResource("Nullable", "from-main");
        writer.AddResource("Empty", "not-empty");
        writer.AddResource("Bytes", new byte[] { 0, 255, 42 });
        writer.AddResource("Long", long.MinValue);
        writer.AddResource("Character", '风');
        writer.AddResource("Byte", byte.MaxValue);
        writer.AddResource("SignedByte", sbyte.MinValue);
        writer.AddResource("Short", short.MinValue);
        writer.AddResource("UShort", ushort.MaxValue);
        writer.AddResource("ULong", ulong.MaxValue);
        writer.AddResource("Float", -0.25f);
        // Equal ResourceWriter name hashes, distinct ordinal keys.
        writer.AddResource("B-", 100);
        writer.AddResource("CL", 200);
        writer.AddResource("Flag", true);
        writer.AddResource("Ratio", -123.5);
        writer.AddResource("NotSupported", 123.45m);
        writer.AddResource("世界🌏", new string('好', 100) + "\0end");
        writer.AddResource(new string('k', 100), uint.MaxValue);
    }
    else if (culture == "fr")
    {
        writer.AddResource("Parent", -17);
        writer.AddResource("Nullable", (object?)null);
    }
    else if (culture == "fr-CA")
    {
        writer.AddResource("Empty", "");
        writer.AddResource("Bytes", Array.Empty<byte>());
        writer.AddResource("Flag", false);
    }
    // One lookup can visit three variants, the region, the language and the main assembly.
    else if (culture == "sl-SI-ROZAJ-BISKE-1994")
    {
        writer.AddResource("Nullable", (object?)null);
    }
    else if (culture == "sl-SI-ROZAJ-BISKE")
    {
        writer.AddResource("Parent", 1994);
        writer.AddResource("Nullable", "from-dialect");
    }
    else if (culture == "sl-SI-ROZAJ")
    {
        writer.AddResource("Empty", "");
    }
    else if (culture == "sl-SI")
    {
        writer.AddResource("Flag", false);
    }
    else if (culture == "sl")
    {
        writer.AddResource("Bytes", new byte[] { 17, 25 });
    }
    else if (culture == "sl-SI-ROZAJ-BISKE-1994-u-nu-latn")
    {
        writer.AddResource("Nullable", (object?)null);
        writer.AddResource("Empty", "extended");
    }
    else if (culture == "fr-CA-u-ca-gregory-nu-latn")
    {
        writer.AddResource("Nullable", (object?)null);
        writer.AddResource("Flag", false);
    }
    else if (culture == "fr-CA-u-nu-latn-ca-gregory")
    {
        writer.AddResource("Parent", 121);
        writer.AddResource("Empty", "");
    }
    else if (culture == "sl-SI-ROZAJ-BISKE-1994-u-nu-latn-ca-islamic-civil")
    {
        writer.AddResource("Nullable", (object?)null);
    }
    // Competing values distinguish the script parent from the unextended
    // region and the satellite for a prefix of the requested extension.
    else if (culture == "sr")
    {
        writer.AddResource("Bytes", new byte[] { 1, 2 });
    }
    else if (culture == "sr-Cyrl")
    {
        writer.AddResource("Parent", 101);
        writer.AddResource("Nullable", "from-script");
    }
    else if (culture == "sr-Cyrl-RS")
    {
        writer.AddResource("Parent", 102);
        writer.AddResource("Nullable", "from-region");
    }
    else if (culture == "sr-Cyrl-RS-u-ca-gregory")
    {
        writer.AddResource("Parent", 103);
        writer.AddResource("Nullable", "from-calendar");
    }
    else if (culture == "sr-Cyrl-RS-u-ca-gregory-nu-latn")
    {
        writer.AddResource("Nullable", (object?)null);
        writer.AddResource("Empty", "");
    }
    else if (culture == "it")
    {
        writer.AddResource("Amount", new decimal(1234, 0x11223344, 2026, true, 28));
        writer.AddResource("NegativeZero", new decimal(0, 0, 0, true, 2));
        writer.AddResource("Maximum", decimal.MaxValue);
        writer.AddResource("Elapsed", TimeSpan.MinValue);
        writer.AddResource("Duration", TimeSpan.MaxValue);
        writer.AddResource("Start", DateTime.MinValue);
        writer.AddResource("End", DateTime.SpecifyKind(DateTime.MaxValue, DateTimeKind.Utc));
        writer.AddResource("Point", new DateTime(638724096000000001, DateTimeKind.Utc));
        writer.AddResource("Stream", new MemoryStream(new byte[] { 0, 42, 255, 10 }));
        writer.AddResource("EmptyStream", new MemoryStream());
    }
    writer.Generate();
    return stream.ToArray();
}

// Emit a cyclic pair with real method bodies and separate resource-only satellites.
// The invalid controls are written as data only; the CLR never loads them.
string Emit(string file, string name, string? culture = null, int revision = 0,
            bool invalidOffset = false, bool duplicate = false, bool overlap = false, bool external = false,
            Version? definition = null, Version? request = null, bool forward = false,
            string? peerCulture = null, byte[]? peerToken = null, string? peerName = null,
            Version? forwardedRequest = null, string? pack = null, bool neutralSatellite = false)
{
    var metadata = new MetadataBuilder();
    var id = System.Security.Cryptography.SHA256.HashData(Encoding.UTF8.GetBytes(file))[..16];
    metadata.AddModule(0, metadata.GetOrAddString(name + ".dll"), metadata.GetOrAddGuid(new Guid(id)),
        default, default);
    var assembly = metadata.AddAssembly(metadata.GetOrAddString(name), definition ?? new Version(1, 0, 0, revision),
        culture == null ? default : metadata.GetOrAddString(culture), default, 0, AssemblyHashAlgorithm.None);
    var firstField = MetadataTokens.FieldDefinitionHandle(1);
    var firstMethod = MetadataTokens.MethodDefinitionHandle(1);
    metadata.AddTypeDefinition(0, default, metadata.GetOrAddString("<Module>"), default, firstField, firstMethod);
    var bodies = new BlobBuilder();
    if (forward)
    {
        var peer = metadata.AddAssemblyReference(metadata.GetOrAddString("LoopB"), request!, default, default, 0, default);
        metadata.AddExportedType((TypeAttributes)0x00200000, metadata.GetOrAddString("Cycle"),
            metadata.GetOrAddString("LoopB"), peer, 0);
    }
    else if (culture == null)
    {
        var system = metadata.AddAssemblyReference(metadata.GetOrAddString(runtime.Name!), runtime.Version!,
            default, metadata.GetOrAddBlob(runtime.GetPublicKeyToken()!), 0, default);
        if (neutralSatellite)
        {
            var nsResources = metadata.GetOrAddString("System.Resources");
            var attribute = metadata.AddTypeReference(system, nsResources,
                metadata.GetOrAddString(nameof(NeutralResourcesLanguageAttribute)));
            var location = metadata.AddTypeReference(system, nsResources,
                metadata.GetOrAddString(nameof(UltimateResourceFallbackLocation)));
            // instance void .ctor(string, valuetype UltimateResourceFallbackLocation)
            var signatureBlob = new BlobBuilder();
            signatureBlob.WriteBytes(new byte[] { 0x20, 2, 1, 0x0e, 0x11 });
            signatureBlob.WriteCompressedInteger((MetadataTokens.GetRowNumber(location) << 2) | 1);
            var ctor = metadata.AddMemberReference(attribute, metadata.GetOrAddString(".ctor"),
                metadata.GetOrAddBlob(signatureBlob));
            var argsBlob = new BlobBuilder();
            argsBlob.WriteUInt16(1);
            argsBlob.WriteSerializedString("fr");
            argsBlob.WriteInt32((int)UltimateResourceFallbackLocation.Satellite);
            argsBlob.WriteUInt16(0);
            metadata.AddCustomAttribute(assembly, ctor, metadata.GetOrAddBlob(argsBlob));
        }
        var obj = metadata.AddTypeReference(system, metadata.GetOrAddString("System"), metadata.GetOrAddString("Object"));
        string peer = name == "LoopA" ? "LoopB" : "LoopA";
        if (forwardedRequest != null)
        {
            var forwarded = metadata.AddAssemblyReference(metadata.GetOrAddString(peer), forwardedRequest,
                default, default, 0, default);
            metadata.AddExportedType((TypeAttributes)0x00200000, metadata.GetOrAddString("Cycle"),
                metadata.GetOrAddString(peer), forwarded, 0);
        }
        var dependency = metadata.AddAssemblyReference(metadata.GetOrAddString(peerName ?? peer), request ?? version,
            peerCulture == null ? default : metadata.GetOrAddString(peerCulture),
            peerToken == null ? default : metadata.GetOrAddBlob(peerToken), 0, default);
        var ns = metadata.GetOrAddString("Cycle");
        var peerType = metadata.AddTypeReference(dependency, ns, metadata.GetOrAddString(peer));
        metadata.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed,
            ns, metadata.GetOrAddString(name), obj, firstField, firstMethod);
        var signature = metadata.GetOrAddBlob(new byte[] { 0, 1, 8, 8 });
        var call = metadata.AddMemberReference(peerType, metadata.GetOrAddString(name == "LoopA" ? "Run" : "Bump"),
            signature);
        var encoder = new MethodBodyStreamEncoder(bodies);
        void Method(string method, bool bump)
        {
            var il = new InstructionEncoder(new BlobBuilder());
            il.LoadArgument(0);
            if (bump)
            {
                il.LoadConstantI4(1);
                il.OpCode(ILOpCode.Add);
            }
            else
            {
                il.Call(call);
                if (name == "LoopB")
                {
                    il.LoadConstantI4(2);
                    il.OpCode(ILOpCode.Mul);
                }
            }
            il.OpCode(ILOpCode.Ret);
            metadata.AddMethodDefinition(methodFlags, MethodImplAttributes.IL, metadata.GetOrAddString(method),
                signature, encoder.AddMethodBody(il, 2), MetadataTokens.ParameterHandle(1));
        }
        Method("Run", false);
        if (name == "LoopA")
        {
            Method("Bump", true);
        }
    }
    var resources = new BlobBuilder();
    void Add(string key, byte[] data)
    {
        resources.Align(8);
        uint offset = invalidOffset ? uint.MaxValue : overlap ? 0 : (uint)resources.Count;
        metadata.AddManifestResource(ManifestResourceAttributes.Public, metadata.GetOrAddString(key), default, offset);
        resources.WriteInt32(data.Length);
        resources.WriteBytes(data);
    }
    if (external)
    {
        var link = metadata.AddAssemblyFile(metadata.GetOrAddString("external.bin"),
            metadata.GetOrAddBlob(new byte[20]), containsMetadata: false);
        metadata.AddManifestResource(ManifestResourceAttributes.Public, metadata.GetOrAddString("Text"), link, 0);
    }
    else
    {
        Add("Text", Encoding.UTF8.GetBytes((culture ?? name) + "\0世界"));
        Add(duplicate ? "Text" : "Empty", []);
        if (pack != null)
        {
            byte[] PackData(string label)
            {
                using var stream = new MemoryStream();
                using var writer = new ResourceWriter(stream);
                writer.AddResource("Title", label);
                writer.AddResource("MixedCase", label);
                if (culture == null) writer.AddResource("Fallback", label);
                if (culture == "sr") writer.AddResource("Language", label);
                if (culture == "sr-Cyrl") writer.AddResource("Script", label);
                writer.Generate();
                return stream.ToArray();
            }
            string suffix = culture == null ? ".resources" : $".{culture}.resources";
            string idText = pack + "-" + (culture ?? "main");
            Add("bAnNeR" + suffix.ToUpperInvariant(), PackData(idText));
            Add("Badge" + suffix, PackData(idText + "-exact"));
            if (culture == "sr-Cyrl")
                Add("BADGE" + suffix, PackData(idText + "-upper"));
        }
        else if (name == "LoopA" || name == "LoopA.resources")
        {
            var messages = WriteMessages(culture);
            Add(culture == null ? "Messages.resources" : $"Messages.{culture}.resources", messages);
            if (culture == null)
            {
                File.WriteAllBytes(Path.Combine(output, "messages.bin"), messages);
                Add("BrokenSet.resources", messages);
            }
            if (culture == "fr")
            {
                Add("BrokenSet.fr.resources", messages[..20]);
            }
        }
    }
    var builder = new ManagedPEBuilder(PEHeaderBuilder.CreateLibraryHeader(), new MetadataRootBuilder(metadata),
        bodies, managedResources: resources, deterministicIdProvider: _ => new BlobContentId(new Guid(id), 0));
    var bytes = new BlobBuilder();
    builder.Serialize(bytes);
    string path = Path.Combine(output, file + ".dll");
    Directory.CreateDirectory(Path.GetDirectoryName(path)!);
    File.WriteAllBytes(path, bytes.ToArray());
    return path;
}

// Independently load identical assembly identities with different resources.
// Loading from streams avoids probing a fixture directory for missing parents.
Assembly Pack(AssemblyLoadContext owner)
{
    Assembly Load(string file, string name, string? culture)
    {
        string path = Emit(owner.Name + "/" + file, name, culture, pack: owner.Name);
        using var stream = File.OpenRead(path);
        return owner.LoadFromStream(stream);
    }
    var main = Load("LoopA", "LoopA", null);
    foreach (var culture in new[] { "sr", "sr-Cyrl", "sr-Cyrl-RS", "sr-u-nu-latn" })
    {
        var satellite = Load(culture + "/LoopA.resources", "LoopA.resources", culture);
        if (main.GetSatelliteAssembly(CultureInfo.GetCultureInfo(culture)) != satellite ||
            satellite.GetManifestResourceStream($"Banner.{culture}.resources") != null)
            throw new InvalidDataException("raw satellite identity");
    }
    return main;
}

var leftPack = new AssemblyLoadContext("left", isCollectible: true);
var rightPack = new AssemblyLoadContext("right", isCollectible: true);
var packs = new[] { Pack(leftPack), Pack(rightPack) };
var packRows = new List<string>();
foreach (string tag in new[] { "sr-Cyrl-RS-u-ca-gregory-nu-latn", "sr-Cyrl-RS", "sr-Latn-RS",
                              "SR-U-NU-LATN", "sr-u-ca-gregory-nu-latn", "fr-u-nu-latn", "de-DE" })
{
    foreach (string key in new[] { "Title", "Script", "Language", "Fallback", "MixedCase", "mixedcase" })
    {
        foreach (var main in packs)
        {
            var manager = new ResourceManager("Banner", main);
            string? actual = manager.GetString(key, CultureInfo.GetCultureInfo(tag));
            packRows.Add($"{AssemblyLoadContext.GetLoadContext(main)!.Name} Banner {tag} {key} {actual ?? "-"}");
        }
    }
}
foreach (string baseName in new[] { "Badge", "BADGE", "badge" })
{
    foreach (var main in packs)
    {
        var manager = new ResourceManager(baseName, main);
        const string tag = "sr-Cyrl-RS-u-nu-latn";
        string? actual;
        try { actual = manager.GetString("Title", CultureInfo.GetCultureInfo(tag)); }
        catch (MissingManifestResourceException) { actual = "ambiguous"; }
        packRows.Add($"{AssemblyLoadContext.GetLoadContext(main)!.Name} {baseName} {tag} Title {actual}");
    }
}
File.WriteAllLines(Path.Combine(output, "packs.txt"), packRows);
Console.WriteLine($"ResourceManager.GetString: {packRows.Count} dual-context results");
leftPack.Unload();
rightPack.Unload();

// Only the owner publishes a satellite. Exercise both a preload and a
// resolving callback after the bytes arrive asynchronously.
async Task<List<string>> SatelliteAsync(string side, bool preload)
{
    var owner = new AssemblyLoadContext(side, isCollectible: true);
    string mainPath = Emit(side + "/LoopA", "LoopA", pack: side);
    string path = Emit(side + "/satellite", "LoopA.resources", "sR-cYrL", pack: side);
    string languagePath = Emit(side + "/language", "LoopA.resources", "sr", pack: side);
    // Native rejection controls. These two replies do not satisfy the request.
    Emit(side + "/wrong-owner", "LoopB.resources", "sR-cYrL", pack: side);
    Emit(side + "/wrong-version", "LoopA.resources", "sR-cYrL", revision: 1, pack: side);
    var main = owner.LoadFromStream(new MemoryStream(await File.ReadAllBytesAsync(mainPath)));
    owner.LoadFromStream(new MemoryStream(await File.ReadAllBytesAsync(languagePath)));
    var bytes = await File.ReadAllBytesAsync(path);
    var rows = new List<string>();
    Assembly? supplied = preload ? owner.LoadFromStream(new MemoryStream(bytes)) : null;
    owner.Resolving += (context, request) =>
    {
        if (request.Name != "LoopA.resources" || request.CultureName != "sr-Cyrl")
            return null;
        rows.Add($"{side} resolve {request.CultureName}");
        return supplied = context.LoadFromStream(new MemoryStream(bytes));
    };
    await Task.Yield();
    var found = main.GetSatelliteAssembly(CultureInfo.GetCultureInfo("SR-cYRL"));
    if (found != supplied || AssemblyLoadContext.GetLoadContext(found) != owner ||
        main.GetSatelliteAssembly(CultureInfo.GetCultureInfo("sr-Cyrl")) != found)
        throw new InvalidDataException("mixed-case satellite identity");
    using var raw = found.GetManifestResourceStream("bAnNeR.SR-CYRL.RESOURCES");
    if (raw == null || found.GetManifestResourceStream("Banner.sr-Cyrl.resources") != null)
        throw new InvalidDataException("raw manifest identity");
    rows.Add($"{side} raw {raw.Length}");
    var manager = new ResourceManager("Banner", main);
    foreach (var tag in new[] { "sr-Cyrl", "sr-Cyrl-RS", "sr-Cyrl-RS-u-ca-gregory", "sr-Latn-RS" })
    {
        await Task.Yield();
        foreach (var key in new[] { "Title", "Language", "Fallback", "mixedcase" })
        {
            var value = manager.GetString(key, CultureInfo.GetCultureInfo(tag));
            rows.Add($"{side} {tag} {key} {value ?? "-"}");
        }
    }
    owner.Unload();
    return rows;
}
var satelliteRows = await Task.WhenAll(SatelliteAsync("early", true), SatelliteAsync("late", false));
File.WriteAllLines(Path.Combine(output, "async-satellites.txt"), satelliteRows.SelectMany(rows => rows));
Console.WriteLine($"Async satellite resolution: {satelliteRows.Sum(rows => rows.Count)} rows");

var context = new AssemblyLoadContext("Cycle", isCollectible: true);
var a = context.LoadFromAssemblyPath(Emit("LoopA", "LoopA"));
var b = context.LoadFromAssemblyPath(Emit("LoopB", "LoopB"));
var run = a.GetType("Cycle.LoopA", true)!.GetMethod("Run")!.CreateDelegate<Func<int, int>>();
var expected = new List<string>();
foreach (int x in new[] { -3, 0, 17, int.MaxValue })
{
    expected.Add($"run {x} {run(x)}");
}
void Read(Assembly assembly, string language)
{
    using Stream stream = assembly.GetManifestResourceStream("Text")!;
    using var data = new MemoryStream();
    stream.CopyTo(data);
    using Stream empty = assembly.GetManifestResourceStream("Empty")!;
    if (empty.Length != 0 || assembly.GetManifestResourceStream("text") != null)
    {
        throw new InvalidDataException("resource identity");
    }
    expected.Add($"{language} {Convert.ToHexStringLower(data.ToArray())}");
}
Read(a, "LoopA");
Read(b, "LoopB");
foreach (string language in new[] { "fr", "de", "fr-CA", "zh-Hans", "zh-Hant",
                                    "fr-CA-FONIPA", "ca-ES-VALENCIA", "fr-CA-u-ca-gregory",
                                    "sl-SI-ROZAJ-BISKE-1994-u-nu-latn",
                                    "fr-CA-u-ca-gregory-nu-latn", "fr-CA-u-nu-latn-ca-gregory",
                                    "fr-CA-u-ca-islamic-civil", "sl-SI-ROZAJ-BISKE-1994-u-nu-latn-ca-islamic-civil",
                                    "sr", "sr-Cyrl", "sr-Cyrl-RS", "sr-Cyrl-RS-u-ca-gregory",
                                    "sr-Cyrl-RS-u-ca-gregory-nu-latn",
                                    "sl", "sl-SI", "sl-SI-ROZAJ", "sl-SI-ROZAJ-BISKE", "sl-SI-ROZAJ-BISKE-1994" })
{
    var satellite = context.LoadFromAssemblyPath(Emit(language + "/LoopA.resources", "LoopA.resources", language));
    var found = a.GetSatelliteAssembly(CultureInfo.GetCultureInfo(language));
    if (found != satellite)
    {
        throw new InvalidDataException("satellite identity");
    }
    if (language == "fr" || language == "de")
    {
        Read(found, language);
    }
}
var resourceManager = new ResourceManager("Messages", a);
var messagesExpected = new List<string>();
foreach (string language in new[] { "", "fr", "fr-CA", "fr-ca", "fr-FR", "de-CH", "es-MX",
                                    "zh-CN", "zh-HK", "zh-TW", "zh-SG", "zh-MO", "zh-Hant-TW",
                                    "FR-ca-FoNiPa", "fr-CA-fonxsamp", "de-CH-1901", "zh-Hant-TW-fonipa",
                                    "zh-CN-fonipa", "en-GB-oxendict", "ca-ES-valencia", "es-419-fonipa",
                                    "SL-si-RoZaJ-bIsKe-1994", "sl-SI-rozaj-biske-1994-fonipa",
                                    "sl-SI-rozaj-biske", "sl-SI-rozaj-njiva-1994", "sl-Latn-SI-rozaj-biske-1994",
                                    "de-CH-1901-fonipa", "ca-ES-valencia-fonipa", "en-GB-oxendict-fonipa",
                                    "FR-ca-U-CA-GREGORY", "fr-CA-u-nu-latn", "fr-CA-fonipa-u-ca-gregory",
                                    "zh-CN-u-nu-hanidec", "zh-Hant-TW-u-ca-chinese", "es-419-u-nu-latn",
                                    "SL-si-rozaj-biske-1994-U-NU-Latn", "sl-SI-rozaj-biske-1994-u-ca-gregory",
                                    "fr-CA-u-ca-gregory-nu-latn", "FR-ca-U-NU-lAtN-CA-Gregory",
                                    "fr-CA-u-ca-islamic-civil", "fr-CA-u-ca-islamic-civil-nu-latn",
                                    "fr-CA-u-ca-gregory-nu-arab", "fr-CA-fonipa-u-nu-arabext-ca-islamic-umalqura",
                                    "zh-Hant-TW-u-nu-hanidec-ca-chinese", "zh-TW-u-ca-chinese-nu-hanidec",
                                    "sl-SI-rozaj-biske-1994-U-NU-LATN-CA-islamic-civil",
                                    "sl-SI-rozaj-biske-1994-u-ca-islamic-civil-nu-latn",
                                    "es-419-u-ca-iso8601-nu-latn", "de-CH-1901-u-nu-latn-ca-gregory",
                                    "sr-Cyrl-RS", "sr-Cyrl-RS-u-ca-gregory",
                                    "Sr-cYRL-rS-U-Ca-GrEgOrY-NU-latn", "sr-Cyrl-RS-u-nu-latn-ca-gregory",
                                    "sr-Cyrl-RS-u-ca-islamic-civil-nu-arab", "sr-Latn-RS-u-ca-gregory-nu-latn",
                                    "zh-CN-fonipa-fonxsamp", "zh-Hant-TW-fonipa-fonxsamp", "es-419-fonipa-fonxsamp" })
{
    foreach (string key in new[] { "Title", "Parent", "Fallback", "Nullable", "Empty", "Bytes",
                                 "Long", "Flag", "Ratio", "世界🌏", "Missing", "mixedcase",
                                 "MixedCase", new string('k', 100), "Character", "Byte", "SignedByte",
                                 "Short", "UShort", "ULong", "Float", "B-", "CL" })
    {
        object? value = resourceManager.GetObject(key, CultureInfo.GetCultureInfo(language));
        string text = value switch
        {
            null => "none",
            string s => "s:" + Convert.ToHexStringLower(Encoding.UTF8.GetBytes(s)),
            byte[] bytes => "b:" + Convert.ToHexStringLower(bytes),
            bool flag => flag ? "true" : "false",
            char c => "Char:" + ((int)c).ToString(CultureInfo.InvariantCulture),
            float f => "f:" + BitConverter.SingleToInt32Bits(f).ToString(CultureInfo.InvariantCulture),
            double d => "d:" + BitConverter.DoubleToInt64Bits(d).ToString(CultureInfo.InvariantCulture),
            _ => value.GetType().Name + ":" + Convert.ToString(value, CultureInfo.InvariantCulture)
        };
        messagesExpected.Add($"{(language.Length == 0 ? "-" : language)} {Convert.ToHexStringLower(Encoding.Unicode.GetBytes(key))} {text}");
    }
}
File.WriteAllLines(Path.Combine(output, "keys.txt"), messagesExpected);
Console.WriteLine($"ResourceManager.GetObject: {messagesExpected.Count} key results");
context.LoadFromAssemblyPath(Emit("it/LoopA.resources", "LoopA.resources", "it"));
var typed = new List<string>();
foreach (var key in new[] { "Amount", "NegativeZero", "Maximum", "Elapsed", "Duration",
                            "Start", "End", "Point", "Stream", "EmptyStream" })
{
    var result = resourceManager.GetObject(key, CultureInfo.GetCultureInfo("it"));
    string text;
    if (result is Stream stream)
    {
        using var data = new MemoryStream();
        stream.CopyTo(data);
        text = "stream:" + Convert.ToHexStringLower(data.ToArray());
    }
    else
    {
        text = result switch
        {
            decimal amount => "decimal:" + string.Join(",", decimal.GetBits(amount).Select(
                x => unchecked((uint)x).ToString(CultureInfo.InvariantCulture))),
            TimeSpan span => "duration:" + span.Ticks.ToString(CultureInfo.InvariantCulture),
            DateTime time => $"date:{time.Ticks.ToString(CultureInfo.InvariantCulture)},{time.Kind}",
            _ => throw new InvalidDataException(key)
        };
    }
    typed.Add($"{key} {text}");
}
File.WriteAllLines(Path.Combine(output, "typed.txt"), typed);
Emit("WrongVersion", "LoopA.resources", "fr", revision: 1);
Emit("WrongPeerVersion", "LoopB", revision: 1);
Emit("DifferentCulture", "LoopA", peerCulture: "fr");
Emit("DifferentKey", "LoopA", peerToken: [1, 2, 3, 4, 5, 6, 7, 8]);
Emit("OtherPeer", "OtherPeer");
Emit("Orphan", "Other.resources", "fr");
Emit("Broken", "LoopA.resources", "fr", invalidOffset: true);
Emit("Duplicate", "LoopA.resources", "fr", duplicate: true);
Emit("Overlap", "LoopA.resources", "fr", overlap: true);
Emit("External", "LoopA.resources", "fr", external: true);
File.WriteAllLines(Path.Combine(output, "expected.txt"), expected);
Console.WriteLine($"Microsoft .NET {Environment.Version}: {expected.Count} cycle and manifest results");
context.Unload();

// Load from streams in fresh contexts. No assembly path is available for
// the CLR to probe for peers or satellite files before Resolving runs.
var events = new List<string>();
foreach (var mode in new[] { "supply", "missing", "preloaded", "satellite" })
{
    events.Add(mode);
    var scope = new AssemblyLoadContext(mode, isCollectible: true);
    Assembly Load(string file)
    {
        using var stream = File.OpenRead(Path.Combine(output, file + ".dll"));
        return scope.LoadFromStream(stream);
    }
    scope.Resolving += (_, name) =>
    {
        events.Add($"first {name.FullName}");
        return null;
    };
    scope.Resolving += (_, name) =>
    {
        events.Add($"second {name.FullName}");
        if (mode == "supply" && name.Name == "LoopB")
        {
            return Load("LoopB");
        }
        if (mode == "satellite" && name.Name == "LoopA.resources" && name.CultureName == "fr")
        {
            return Load("fr/LoopA.resources");
        }
        return null;
    };
    scope.Resolving += (_, _) => { events.Add("last"); return null; };
    // CLR binds lazily, so a failed bind still leaves an ALC to unload.
    // Compare unload events only for loads both runtimes can publish.
    if (mode != "missing")
    {
        scope.Unloading += _ => events.Add("unload");
    }
    var root = Load("LoopA");
    if (mode is "preloaded" or "satellite")
    {
        Load("LoopB");
    }
    try
    {
        if (mode == "satellite")
        {
            var french = CultureInfo.GetCultureInfo("fr");
            var first = root.GetSatelliteAssembly(french);
            if (first != root.GetSatelliteAssembly(french))
            {
                throw new InvalidDataException("duplicate satellite resolution");
            }
            using var stream = first.GetManifestResourceStream("Text")!;
            using var copy = new MemoryStream();
            stream.CopyTo(copy);
            events.Add(Convert.ToHexStringLower(copy.ToArray()));
            root.GetSatelliteAssembly(CultureInfo.GetCultureInfo("es"));
            throw new InvalidDataException("unexpected Spanish satellite");
        }
        var invoke = root.GetType("Cycle.LoopA", true)!.GetMethod("Run")!.CreateDelegate<Func<int, int>>();
        events.Add($"return {invoke(2)} {invoke(3)}");
    }
    catch (FileNotFoundException) when (mode is "missing" or "satellite")
    {
        events.Add("missing dependency");
    }
    scope.Unload();
    scope.Unload();
}
File.WriteAllLines(Path.Combine(output, "events.txt"), events);
Console.WriteLine($"AssemblyLoadContext: {events.Count} event and outcome lines");

var versions = new List<string>();
foreach (var (scenario, available, requested) in new[]
{
    ("same", "1.0.0.0", "1.0.0.0"),
    ("major", "2.0.0.0", "1.9.9.9"),
    ("minor", "1.10.0.0", "1.2.9.9"),
    ("build", "1.0.12.0", "1.0.9.9"),
    ("revision", "1.0.0.10", "1.0.0.2"),
    ("forward", "1.0.0.10", "1.0.0.2"),
    ("low-major", "1.9.9.9", "2.0.0.0"),
    ("low-minor", "1.2.9.9", "1.10.0.0"),
    ("low-build", "1.0.9.9", "1.0.12.0"),
    ("low-revision", "1.0.0.2", "1.0.0.10")
})
{
    var scope = new AssemblyLoadContext(scenario, isCollectible: true);
    using var peer = File.OpenRead(Emit(scenario + "/LoopB", "LoopB", definition: new Version(available)));
    var loaded = scope.LoadFromStream(peer);
    using var caller = File.OpenRead(Emit(scenario + "/LoopA", "LoopA", request: new Version(requested)));
    var root = scope.LoadFromStream(caller);
    var source = root;
    if (scenario == "forward")
    {
        using var facade = File.OpenRead(Emit("forward/LoopFacade", "LoopFacade", request: new Version(requested),
            forward: true));
        source = scope.LoadFromStream(facade);
    }
    var reference = source.GetReferencedAssemblies().Single(n => n.Name == "LoopB");
    versions.Add($"{scenario} {loaded.GetName().Version} {reference.Version}");
    scope.Resolving += (_, name) => { versions.Add($"first {name.FullName}"); return null; };
    scope.Resolving += (_, name) => { versions.Add($"second {name.FullName}"); return null; };
    try
    {
        var type = source.GetType(scenario == "forward" ? "Cycle.LoopB" : "Cycle.LoopA", true)!;
        var invoke = type.GetMethod("Run")!.CreateDelegate<Func<int, int>>();
        var result = invoke(9);
        var actual = scenario == "forward" ? type.Assembly : scope.LoadFromAssemblyName(reference);
        if (loaded != actual)
            throw new InvalidDataException("expected the cached assembly");
        versions.Add($"bound {actual.FullName} {Convert.ToHexStringLower(actual.ManifestModule.ModuleVersionId.ToByteArray())} {result}");
    }
    catch (FileLoadException)
    {
        versions.Add("FileLoadException");
    }
    catch (FileNotFoundException)
    {
        versions.Add("FileNotFoundException");
    }
    scope.Unload();
}
File.WriteAllLines(Path.Combine(output, "versions.txt"), versions);
Console.WriteLine($"AssemblyLoadContext: {versions.Count} version lines");

var supplies = new List<string>();
foreach (var scenario in new[] { "same", "major", "minor", "build", "revision", "low-major",
                                 "low-minor", "low-build", "low-revision", "wrong-name", "case", "case-cache",
                                 "shared", "shared-low", "shared-same-low" })
{
    var scope = new AssemblyLoadContext("first-" + scenario, isCollectible: true);
    Assembly Load(string file)
    {
        using var input = File.OpenRead(Path.Combine(output, file + ".dll"));
        return scope.LoadFromStream(input);
    }
    bool shared = scenario.StartsWith("shared", StringComparison.Ordinal);
    bool mixedCase = scenario is "case" or "case-cache";
    if (mixedCase)
        Emit("MixedCasePeer", "LoopA", peerName: "lOoPB", request: new Version(1, 0, 0, 2));
    string callerFile = shared ? (scenario == "shared" ? "same/LoopA" : "low-major/LoopA") :
                        mixedCase ? "MixedCasePeer" : scenario == "wrong-name" ? "LoopA" : scenario + "/LoopA";
    string suppliedFile = scenario == "shared-same-low" ? "low-major/LoopB" :
                          mixedCase || shared ? "revision/LoopB" :
                          scenario == "wrong-name" ? "OtherPeer" : scenario + "/LoopB";
    var caller = Load(callerFile);
    if (scenario == "shared-same-low")
        Emit("high/LoopFacade", "LoopFacade", request: new Version(2, 0, 0, 0), forward: true);
    var facade = shared ? Load(scenario == "shared-same-low" ? "high/LoopFacade" : "forward/LoopFacade") : null;
    Assembly? provided = scenario == "case-cache" ? Load(suppliedFile) : null;
    supplies.Add(scenario);
    scope.Resolving += (_, name) => { supplies.Add($"first {name.FullName}"); return null; };
    scope.Resolving += (_, name) =>
    {
        supplies.Add($"second {name.FullName}");
        if (provided != null)
            return null;
        provided = Load(suppliedFile);
        return provided;
    };
    scope.Resolving += (_, _) => { supplies.Add("last"); return null; };
    try
    {
        if (facade != null)
        {
            var target = facade.GetType("Cycle.LoopB", true)!;
            if (target.Assembly != provided)
                throw new InvalidDataException("unshared forwarded assembly");
            if (scenario == "shared")
            {
                var direct = target.GetMethod("Run")!.CreateDelegate<Func<int, int>>();
                supplies.Add($"forward {direct(8)}");
            }
        }
        var invoke = caller.GetType("Cycle.LoopA", true)!.GetMethod("Run")!.CreateDelegate<Func<int, int>>();
        int first = invoke(9);
        int second = invoke(10);
        supplies.Add($"bound {provided!.FullName} {Convert.ToHexStringLower(provided.ManifestModule.ModuleVersionId.ToByteArray())} {first} {second}");
    }
    catch (FileLoadException) { supplies.Add("FileLoadException"); }
    catch (FileNotFoundException) { supplies.Add("FileNotFoundException"); }
    scope.Unload();
}
File.WriteAllLines(Path.Combine(output, "supplies.txt"), supplies);
Console.WriteLine($"AssemblyLoadContext: {supplies.Count} resolver binding lines");

// Two AssemblyRefs for the same simple name but different versions. The
// forwarder and the call site must both retain the exact provider instance.
var sourceContext = new AssemblyLoadContext("provider", isCollectible: true);
var consumer = new AssemblyLoadContext("consumer", isCollectible: true);
using var providerCaller = File.OpenRead(Path.Combine(output, "LoopA.dll"));
using var providerPeer = File.OpenRead(Path.Combine(output, "LoopB.dll"));
sourceContext.LoadFromStream(providerCaller);
var original = sourceContext.LoadFromStream(providerPeer);
using var paired = File.OpenRead(Emit("paired/LoopA", "LoopA", request: new Version(2, 0, 0, 0),
    forwardedRequest: version));
var importing = consumer.LoadFromStream(paired);
var answers = new List<string>();
consumer.Resolving += (_, name) =>
{
    answers.Add(name.FullName);
    return original;
};
var viaForwarder = importing.GetType("Cycle.LoopB", true)!;
var method = importing.GetType("Cycle.LoopA", true)!.GetMethod("Run")!;
var callPeer = method.CreateDelegate<Func<int, int>>();
var firstCall = callPeer(9);
var secondCall = callPeer(10);
var callToken = BitConverter.ToInt32(method.GetMethodBody()!.GetILAsByteArray()!, 2);
var viaCall = importing.ManifestModule.ResolveMethod(callToken)!.DeclaringType;
if (viaForwarder.Assembly != original || viaCall != viaForwarder)
    throw new InvalidDataException("inconsistent shared definition");
answers.Add($"bound {Convert.ToHexStringLower(original.ManifestModule.ModuleVersionId.ToByteArray())} {firstCall} {secondCall}");
File.WriteAllLines(Path.Combine(output, "paired.txt"), answers);
consumer.Unload();
sourceContext.Unload();

// The Microsoft ResourceManager chooses the neutral satellite. Compare the
// loader boundary with explicit requests for that culture on the native side.
Emit("binding-peer", "LoopB", request: new Version(1, 0, 0, 1), pack: "peer");
var bindings = new List<string>();
foreach (var mode in new[] { "preload", "resolve" })
foreach (var nameCase in new[] { "canonical", "mixed" })
foreach (var revision in new[] { 0, 1, 2 })
{
    string id = $"{mode}-{nameCase}-{revision}";
    var alc = new AssemblyLoadContext(id, isCollectible: true);
    Assembly LoadRaw(string path) => alc.LoadFromStream(new MemoryStream(File.ReadAllBytes(path)));
    var main = LoadRaw(Emit(id + "/main", "LoopA", revision: 1, pack: id, neutralSatellite: true));
    var attribute = main.GetCustomAttribute<NeutralResourcesLanguageAttribute>();
    if (attribute?.CultureName != "fr" || attribute.Location != UltimateResourceFallbackLocation.Satellite)
        throw new InvalidDataException("neutral resource attribute");
    string simpleName = nameCase == "mixed" ? "lOoPa.ReSoUrCeS" : "LoopA.resources";
    string path = Emit(id + "/satellite", simpleName, "fr", revision: revision, pack: id);
    Assembly? supplied = mode == "preload" ? LoadRaw(path) : null;
    int calls = 0;
    alc.Resolving += (sender, request) =>
    {
        if (sender != alc || request.Name != "LoopA.resources" || request.CultureName != "fr" ||
            request.Version != main.GetName().Version)
            throw new InvalidDataException($"unexpected neutral request {request}");
        calls++;
        return mode == "preload" ? null : supplied ??= LoadRaw(path);
    };
    var manager = new ResourceManager("Banner", main);
    for (int i = 0; i < 2; i++)
    {
        try
        {
            string? title = manager.GetString("Title", CultureInfo.InvariantCulture);
            var found = main.GetSatelliteAssembly(CultureInfo.GetCultureInfo("fr"));
            if (found != supplied || AssemblyLoadContext.GetLoadContext(found) != alc ||
                found.GetName().Version?.Revision != revision || title == null)
                throw new InvalidDataException("neutral satellite identity");
            bindings.Add($"{id} {title} {calls}");
        }
        catch (MissingSatelliteAssemblyException) when (mode == "preload" && revision == 0)
        {
            bindings.Add($"{id} missing {calls}");
        }
        manager.ReleaseAllResources();
    }
    alc.Unload();
}
File.WriteAllLines(Path.Combine(output, "satellite-bindings.txt"), bindings);
Console.WriteLine($"Neutral satellite binding: {bindings.Count} rows");
