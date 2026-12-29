using System;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using M = System.Reflection.Metadata.Ecma335.MetadataTokens;

public static unsafe class MetaRead32Cases
{
    private static int Mix(int h, int v) => unchecked((h * 31) ^ v);

    private static int Text(int h, string s)
    {
        for (int i = 0; i < s.Length; i++) h = Mix(h, s[i]);
        return Mix(h, s.Length);
    }

    // An ECMA-335 metadata root with one Module, an optional Assembly and four heaps.
    private static byte[] Root(bool assembly = false)
    {
        int extra = assembly ? 24 : 0;
        var b = new BlobBuilder(208 + extra);
        b.WriteUInt32(0x424a5342);
        b.WriteUInt16(1);
        b.WriteUInt16(1);
        b.WriteUInt32(0);
        b.WriteInt32(12);
        b.WriteUTF8("v4.0.30319\0\0", false);
        b.WriteUInt16(0);
        b.WriteUInt16(5);
        b.WriteInt32(108); b.WriteInt32(40 + extra); b.WriteUTF8("#~\0\0", false);
        b.WriteInt32(148 + extra); b.WriteInt32(16); b.WriteUTF8("#Strings\0\0\0\0", false);
        b.WriteInt32(164 + extra); b.WriteInt32(12); b.WriteUTF8("#US\0", false);
        b.WriteInt32(176 + extra); b.WriteInt32(16); b.WriteUTF8("#GUID\0\0\0", false);
        b.WriteInt32(192 + extra); b.WriteInt32(16); b.WriteUTF8("#Blob\0\0\0", false);
        b.WriteInt32(0);
        b.WriteInt32(0x01000002);
        b.WriteUInt64(assembly ? 0x100000001UL : 1UL);
        b.WriteUInt64(0);
        b.WriteInt32(1);
        if (assembly) b.WriteInt32(1);
        b.WriteUInt16(0);
        b.WriteUInt16(1);
        b.WriteUInt16(1);
        b.WriteInt32(0);
        if (assembly)
        {
            b.WriteInt32(0x8004);
            b.WriteUInt16(1);
            b.WriteUInt16(2);
            b.WriteUInt16(3);
            b.WriteUInt16(4);
            b.WriteInt32(0);
            b.WriteUInt16(0);
            b.WriteUInt16(6);
            b.WriteUInt16(0);
        }
        b.Align(4);
        b.WriteUTF8("\0Demo\0Name\0List\0", false);
        b.WriteByte(0);
        b.WriteUserString("ab");
        b.WriteUserString("c");
        b.Align(4);
        for (int i = 0; i < 16; i++) b.WriteByte((byte)i);
        b.WriteBytes(new byte[] { 0, 3, 1, 2, 3, 1, 5, 3, 97, 98, 99, 3, 47, 7, 5, 0 });
        return b.ToArray();
    }

    public static int Handles(int x)
    {
        byte* p = stackalloc byte[4];
        p[1] = (byte)x;
        p[2] = 0x11;
        p[3] = (byte)(x & 3);
        int h = x;
        for (int i = 0; i < 256; i++)
        {
            p[0] = (byte)i;
            var r = new BlobReader(p, 4);
            var header = r.ReadSignatureHeader();
            h = Mix(Mix(h, header.RawValue), (int)header.Kind);
            r.Reset();
            var type = r.ReadTypeHandle();
            h = Mix(Mix(h, type.GetHashCode()), r.Offset);
            r.Reset();
            try { h = Mix(h, M.GetHeapOffset(r.ReadBlobHandle())); }
            catch (BadImageFormatException) { h ^= 37; }
        }
        return h;
    }

    public static int EncodeGeneric(int x)
    {
        var b = new BlobBuilder(16);
        var s = new SignatureTypeEncoder(b);
        s.CustomModifiers().AddModifier(M.TypeSpecificationHandle(2), true)
            .AddModifier(M.TypeDefinitionHandle(1), false);
        s.Type(M.TypeReferenceHandle(x & 0x7f), false);
        var g = s.GenericInstantiation(M.TypeDefinitionHandle(x & 0x3fff), 2, true);
        g.AddArgument().Byte();
        g.AddArgument().String();
        int n = x;
        try { s.Type(M.MethodDefinitionHandle(1), true); }
        catch (ArgumentException) { n ^= 7; }
        try { s.GenericInstantiation(M.TypeDefinitionHandle(1), 0, false); }
        catch (ArgumentOutOfRangeException) { n ^= 11; }
        var bytes = b.ToArray();
        for (int i = 0; i < bytes.Length; i++) n = Mix(n, bytes[i]);
        return n;
    }

    public static int Module(int x)
    {
        var data = Root();
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        var m = r.GetModuleDefinition();
        var n = Mix(x, r.MetadataLength);
        n = Text(n, r.MetadataVersion);
        n = Mix(n, (int)r.Options);
        n = Mix(n, (int)r.MetadataKind);
        n = Mix(n, r.IsAssembly ? 1 : 0);
        n = Mix(n, m.Generation);
        n = Text(n, r.GetString(m.Name));
        if (r.GetGuid(m.Mvid) == new Guid("03020100-0504-0706-0809-0a0b0c0d0e0f")) n ^= 13;
        if (m.GenerationId.IsNil && m.BaseGenerationId.IsNil) n ^= 17;
        return n;
    }

    public static int Heaps(int x)
    {
        var data = Root();
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length, MetadataReaderOptions.None);
        int n = Mix(x, (int)r.Options);
        for (int i = 0; i < 4; i++)
        {
            n = Mix(n, r.GetHeapSize((HeapIndex)i));
            n = Mix(n, r.GetHeapMetadataOffset((HeapIndex)i));
        }
        n = Mix(n, r.GetTableRowCount(TableIndex.Module));
        n = Mix(n, r.GetTableRowCount(TableIndex.TypeDef));
        n = Text(n, r.GetString(M.StringHandle(6)));
        n = Text(n, r.GetUserString(M.UserStringHandle(1)));
        n = Text(n, r.GetString(M.DocumentNameBlobHandle(11)));
        var blob = r.GetBlobBytes(M.BlobHandle(1));
        return Mix(Mix(n, blob.Length), blob[1]);
    }

    public static int Next(int x)
    {
        var data = Root();
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        var str = r.GetNextHandle(M.StringHandle(1));
        var blob = r.GetNextHandle(M.BlobHandle(1));
        var user = r.GetNextHandle(M.UserStringHandle(1));
        var a = r.GetBlobReader(str);
        var b = r.GetBlobReader(blob);
        var n = Text(x, a.ReadUTF8(a.Length));
        n = Mix(n, b.ReadByte());
        n = Text(n, r.GetUserString(user));
        n = Mix(n, M.GetHeapOffset(r, (Handle)blob));
        n = Mix(n, (int)r.ResolveSignatureTypeKind(M.TypeReferenceHandle(1), 0x11));
        return n;
    }

    public static int ReaderTokens(int x)
    {
        var data = Root();
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        EntityHandle e = M.MethodDefinitionHandle(x);
        Handle h = e;
        var n = Mix(M.GetToken(r, e), M.GetRowNumber(r, e));
        n = Mix(n, M.GetToken(r, h));
        var projected = M.EntityHandle(unchecked((int)0xa3000001));
        n = Mix(n, M.GetToken(r, projected));
        n = Mix(n, M.GetRowNumber(r, projected));
        return n;
    }

    public static int InvalidMetadata(int x)
    {
        var data = Root();
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        try { r.GetString(M.StringHandle(27)); }
        catch (BadImageFormatException) { n ^= 7; }
        try { r.GetBlobBytes(M.BlobHandle(14)); }
        catch (BadImageFormatException) { n ^= 13; }
        try { r.GetGuid(M.GuidHandle(3)); }
        catch (BadImageFormatException) { n ^= 17; }
        try { r.GetHeapSize((HeapIndex)9); }
        catch (ArgumentOutOfRangeException) { n ^= 23; }
        p[0] = 0;
        try { new MetadataReader(p, data.Length); }
        catch (BadImageFormatException) { n ^= 29; }
        return n;
    }

    public static int Compare(int x)
    {
        var data = Root();
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        var cmp = r.StringComparer;
        var str = M.StringHandle(1);
        var doc = M.DocumentNameBlobHandle(11);
        var ns = default(NamespaceDefinitionHandle);
        int n = x;
        if (cmp.Equals(str, "Demo")) n ^= 1;
        if (cmp.Equals(str, "demo", true)) n ^= 2;
        if (cmp.StartsWith(str, "De")) n ^= 4;
        if (cmp.StartsWith(str, "dem", true)) n ^= 8;
        if (cmp.Equals(doc, "abc/\u0005")) n ^= 16;
        if (cmp.Equals(doc, "ABC/\u0005", true)) n ^= 32;
        if (cmp.Equals(ns, "")) n ^= 64;
        if (cmp.Equals(ns, "", true)) n ^= 128;
        try { cmp.Equals(str, null!); }
        catch (ArgumentNullException) { n ^= 256; }
        return Text(n, r.GetString(ns));
    }

    public static int Assembly(int x)
    {
        var data = Root(x > 0);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = Mix(x, r.IsAssembly ? 1 : 0);
        try
        {
            var a = r.GetAssemblyDefinition();
            n = Text(n, r.GetString(a.Name));
            n = Text(n, r.GetString(a.Culture));
            n = Mix(n, (int)a.HashAlgorithm);
            n = Mix(n, (int)a.Flags);
            n = Mix(n, r.GetBlobBytes(a.PublicKey).Length);
        }
        catch (InvalidOperationException) { n ^= 17; }
        return n;
    }
}
