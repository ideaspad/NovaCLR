using System.Buffers.Binary;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

static class ManifestControls
{
    // As in loading/Resources.cs, write bad offsets and overlapping ranges only
    // as test data. The reference CLR loads the original SDK output exclusively.
    public static void Write(string source, string output)
    {
        byte[] image = File.ReadAllBytes(source);
        using var pe = new PEReader(new MemoryStream(image, writable: false));
        var metadata = pe.GetMetadataReader();
        if (metadata.GetAssemblyDefinition().Version != new Version(1, 9, 9, 9) ||
            metadata.ManifestResources.Count != 3)
            throw new InvalidDataException("expected the lower Catalog image with three resource rows");

        var rows = metadata.ManifestResources.ToDictionary(
            handle => metadata.GetString(metadata.GetManifestResource(handle).Name));
        var unused = rows["Unused.resources"];
        var labels = metadata.GetManifestResource(rows["Labels.resources"]);
        var extra = metadata.GetManifestResource(unused);
        if (!labels.Implementation.IsNil || !extra.Implementation.IsNil || labels.Offset == extra.Offset)
            throw new InvalidDataException("expected two separate embedded resources");

        const TableIndex table = TableIndex.ManifestResource;
        int stride = metadata.GetTableRowSize(table);
        int row = checked(pe.PEHeaders.MetadataStartOffset + metadata.GetTableMetadataOffset(table) +
                          (MetadataTokens.GetRowNumber(unused) - 1) * stride);
        if (BinaryPrimitives.ReadUInt32LittleEndian(image.AsSpan(row)) != extra.Offset ||
            BinaryPrimitives.ReadUInt32LittleEndian(image.AsSpan(row + 4)) != (uint)extra.Attributes)
            throw new InvalidDataException("resource table position mismatch");

        Directory.CreateDirectory(output);
        void Save(string label, int field, uint value)
        {
            var changed = (byte[])image.Clone();
            BinaryPrimitives.WriteUInt32LittleEndian(changed.AsSpan(field), value);
            File.WriteAllBytes(Path.Combine(output, label + ".dll"), changed);
            Console.WriteLine($"{label} field={field} value={value}");
        }

        // Only the unused row changes. Reading Labels must validate the whole manifest.
        Save("visibility", row + 4, 3);
        Save("offset", row, uint.MaxValue);
        Save("overlap", row, checked((uint)labels.Offset));

        // Both fields are mandatory when the manifest includes embedded rows.
        int directory = checked(pe.PEHeaders.CorHeaderStartOffset + 24);
        var resources = pe.PEHeaders.CorHeader!.ResourcesDirectory;
        if (resources.RelativeVirtualAddress == 0 || resources.Size == 0 ||
            BinaryPrimitives.ReadInt32LittleEndian(image.AsSpan(directory)) != resources.RelativeVirtualAddress ||
            BinaryPrimitives.ReadInt32LittleEndian(image.AsSpan(directory + 4)) != resources.Size)
            throw new InvalidDataException("expected a mapped resource directory");
        Save("rva", directory, 0);
        Save("size", directory + 4, 0);
    }
}
