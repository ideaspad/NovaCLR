using System;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using M = System.Reflection.Metadata.Ecma335.MetadataTokens;

public static unsafe class Portable32Cases
{
    private static int Mix(int a, int b) => unchecked((a * 31) ^ b);

    private static void Word(BlobBuilder b, int value) => b.WriteUInt16((ushort)value);

    private static void Pair(BlobBuilder b, int first, int second)
    {
        Word(b, first);
        Word(b, second);
    }

    private static void Triple(BlobBuilder b, int first, int second, int third)
    {
        Pair(b, first, second);
        Word(b, third);
    }

    private static int Name(BlobBuilder heap, string value)
    {
        int index = heap.Count;
        heap.WriteUTF8(value, false);
        heap.WriteByte(0);
        return index;
    }

    private static int BlobAt(BlobBuilder heap, byte[] value)
    {
        int offset = heap.Count;
        heap.WriteCompressedInteger(value.Length);
        heap.WriteBytes(value);
        return offset;
    }

    private static void Index(BlobBuilder b, int index, bool wide)
    {
        if (wide) b.WriteInt32(index);
        else Word(b, index);
    }

    // Portable PDB with two methods, one nested local scope, a document
    // name with two path segments and a hidden sequence point.
    private static byte[] Image(int x, int methods = 2)
    {
        var s = new BlobBuilder();
        s.WriteByte(0);
        int temporary = Name(s, "tmp");
        int index = Name(s, "index");
        int value = Name(s, "value");
        s.Align(4);
        var h = new BlobBuilder();
        h.WriteByte(0);
        int dir = BlobAt(h, new byte[] { 115, 114, 99 });
        int file = BlobAt(h, new byte[] { 70, 46, 99, 115 });
        int path = BlobAt(h, new byte[] { 47, (byte)dir, (byte)file });
        int hash = BlobAt(h, new byte[] { 7, 2, (byte)x, 6 });
        int points = BlobAt(h, new byte[] { 1, 0, 0, 5, 12, 3, 4, 0, 0, 3, 1, 0, 2, 2 });
        int sig = BlobAt(h, new byte[] { 8, 2, 0, 0, 0 });
        int ns = BlobAt(h, new byte[] { 68, 101, 109, 111 });
        int imports = BlobAt(h, new byte[] {
            1, (byte)ns, 2, 1, (byte)ns, 3, 5,
            4, (byte)dir, (byte)ns, 5, (byte)dir, 6, (byte)dir, 1,
            7, (byte)dir, (byte)ns, 8, (byte)dir, 1, (byte)ns, 9, (byte)dir, 4
        });
        h.Align(4);
        var t = new BlobBuilder();
        t.WriteInt32(0);
        t.WriteInt32(0x01000002);
        t.WriteUInt64(0x00ff000000000000UL);
        t.WriteUInt64(0x00c4000000000000UL);
        t.WriteInt32(1); t.WriteInt32(2); t.WriteInt32(3); t.WriteInt32(2);
        t.WriteInt32(1); t.WriteInt32(2); t.WriteInt32(1); t.WriteInt32(2);
        Pair(t, path, 1); Pair(t, hash, 2);
        Pair(t, 1, points); Pair(t, 0, 0);
        bool wideMethods = methods >= 65536;
        Index(t, 1, wideMethods); Triple(t, 1, 1, 1); t.WriteInt32(0); t.WriteInt32(12);
        Index(t, 1, wideMethods); Triple(t, 2, 2, 2); t.WriteInt32(3); t.WriteInt32(4);
        Index(t, methods, wideMethods); Triple(t, 1, 3, 2); t.WriteInt32(0); t.WriteInt32(10);
        Triple(t, 0, 0, temporary); Triple(t, 1, 1, index);
        Pair(t, value, sig);
        Pair(t, 0, imports); Pair(t, 1, 0);
        Index(t, 2, wideMethods); Index(t, 1, wideMethods);
        Index(t, 32, methods >= 2048); Pair(t, 1, hash);
        Index(t, 54, methods >= 2048); Pair(t, 2, sig);
        t.Align(4);

        var b = new BlobBuilder();
        b.WriteUInt32(0x424a5342);
        Pair(b, 1, 1);
        b.WriteInt32(0);
        b.WriteInt32(12);
        b.WriteUTF8("PDB v1.0\0\0\0\0", false);
        Pair(b, 0, 5);
        int at = 112;
        b.WriteInt32(at); b.WriteInt32(44); b.WriteUTF8("#Pdb\0\0\0\0", false);
        at += 44;
        b.WriteInt32(at); b.WriteInt32(t.Count); b.WriteUTF8("#~\0\0", false);
        at += t.Count;
        b.WriteInt32(at); b.WriteInt32(s.Count); b.WriteUTF8("#Strings\0\0\0\0", false);
        at += s.Count;
        b.WriteInt32(at); b.WriteInt32(32); b.WriteUTF8("#GUID\0\0\0", false);
        b.WriteInt32(at + 32); b.WriteInt32(h.Count); b.WriteUTF8("#Blob\0\0\0", false);
        for (int i = 0; i < 20; i++) b.WriteByte((byte)i);
        b.WriteInt32(0x06000001);
        b.WriteUInt64(0x20044);
        b.WriteInt32(1); b.WriteInt32(methods); b.WriteInt32(1);
        t.WriteContentTo(b);
        s.WriteContentTo(b);
        for (int i = 0; i < 32; i++) b.WriteByte((byte)i);
        h.WriteContentTo(b);
        return b.ToArray();
    }

    public static int ReadDocuments(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        n = Mix(n, r.Documents.Count);
        foreach (var handle in r.Documents)
        {
            var row = r.GetDocument(handle);
            n = Mix(n, row.Name.GetHashCode());
            n = Mix(n, row.HashAlgorithm.GetHashCode());
            n = Mix(n, row.Hash.GetHashCode());
            n = Mix(n, row.Language.GetHashCode());
            n = Mix(n, r.GetString(row.Name).Length);
            n = Mix(n, r.GetBlobReader(row.Hash).ReadInt32());
            n = Mix(n, r.GetCustomDebugInformation(handle).Count);
        }
        return n;
    }

    public static int ReadMethodDebugInformation(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        n = Mix(n, r.MethodDebugInformation.Count);
        foreach (var handle in r.MethodDebugInformation)
        {
            var row = r.GetMethodDebugInformation(handle);
            n = Mix(n, row.Document.GetHashCode());
            n = Mix(n, row.SequencePointsBlob.GetHashCode());
            n = Mix(n, r.GetLocalScopes(handle).Count);
            n = Mix(n, row.GetStateMachineKickoffMethod().GetHashCode());
            n = Mix(n, row.LocalSignature.GetHashCode());
        }
        return n;
    }

    public static int ReadLocalScopes(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        n = Mix(n, r.LocalScopes.Count);
        foreach (var handle in r.LocalScopes)
        {
            var row = r.GetLocalScope(handle);
            n = Mix(n, row.Method.GetHashCode());
            n = Mix(n, row.ImportScope.GetHashCode());
            n = Mix(n, row.StartOffset);
            n = Mix(n, row.Length);
            n = Mix(n, row.EndOffset);
            n = Mix(n, row.GetLocalVariables().Count);
            n = Mix(n, row.GetLocalConstants().Count);
        }
        return n;
    }

    public static int ReadLocalVariables(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        n = Mix(n, r.LocalVariables.Count);
        foreach (var handle in r.LocalVariables)
        {
            var row = r.GetLocalVariable(handle);
            n = Mix(n, (int)row.Attributes);
            n = Mix(n, row.Index);
            n = Mix(n, row.Name.GetHashCode());
            n = Mix(n, r.GetString(row.Name).Length);
        }
        return n;
    }

    public static int ReadLocalConstants(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        n = Mix(n, r.LocalConstants.Count);
        foreach (var handle in r.LocalConstants)
        {
            var row = r.GetLocalConstant(handle);
            n = Mix(n, row.Name.GetHashCode());
            n = Mix(n, row.Signature.GetHashCode());
            n = Mix(n, r.GetString(row.Name).Length);
        }
        return n;
    }

    public static int ReadImportScopes(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        n = Mix(n, r.ImportScopes.Count);
        foreach (var handle in r.ImportScopes)
        {
            var row = r.GetImportScope(handle);
            n = Mix(n, row.Parent.GetHashCode());
            n = Mix(n, row.ImportsBlob.GetHashCode());
        }
        return n;
    }

    public static int ReadCustomDebugInformation(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        n = Mix(n, r.CustomDebugInformation.Count);
        foreach (var handle in r.CustomDebugInformation)
        {
            var row = r.GetCustomDebugInformation(handle);
            n = Mix(n, row.Parent.GetHashCode());
            n = Mix(n, row.Kind.GetHashCode());
            n = Mix(n, row.Value.GetHashCode());
        }
        return n;
    }

    public static int ExternalMethods(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        for (int i = 1; i <= 2; i++)
        {
            var method = M.MethodDefinitionHandle(i);
            var info = r.GetMethodDebugInformation(method);
            n = Mix(n, info.Document.GetHashCode());
            n = Mix(n, r.GetCustomDebugInformation(method).Count);
            foreach (var scope in r.GetLocalScopes(method))
            {
                var row = r.GetLocalScope(scope);
                foreach (var local in row.GetLocalVariables()) n = Mix(n, local.GetHashCode());
                foreach (var constant in row.GetLocalConstants()) n = Mix(n, constant.GetHashCode());
            }
        }
        return n;
    }

    public static int ChildScopes(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        foreach (var h in r.LocalScopes)
        {
            var children = r.GetLocalScope(h).GetChildren();
            while (children.MoveNext()) n = Mix(n, children.Current.GetHashCode());
        }
        return n;
    }

    public static int DebugLayout(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        for (int i = 0; i < 56; i++)
        {
            if (i >= 45 && i < 48) continue;
            n = Mix(n, r.GetTableRowCount((TableIndex)i));
            n = Mix(n, r.GetTableRowSize((TableIndex)i));
            n = Mix(n, r.GetTableMetadataOffset((TableIndex)i));
        }
        n = Mix(n, r.IsAssembly ? 1 : 0);
        n = Mix(n, r.MetadataVersion.Length);
        return n;
    }

    public static int AbsentTables(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        try { n = Mix(n, r.GetModuleDefinition().Generation); }
        catch (InvalidOperationException) { n = Mix(n, 1); }
        try { n = Mix(n, r.GetAssemblyDefinition().Name.GetHashCode()); }
        catch (InvalidOperationException) { n = Mix(n, 2); }
        try { n = Mix(n, r.GetMethodDefinition(M.MethodDefinitionHandle(1)).RelativeVirtualAddress); }
        catch (BadImageFormatException) { n = Mix(n, 3); }
        return n;
    }


    public static int InvalidDebugStreams(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        int n = x;
        // Short #Pdb header, truncated #~, invalid external-table mask,
        // and truncated document rows are four independent bad images.
        p[36] = 16;
        try { n = Mix(n, new MetadataReader(p, data.Length).Documents.Count); }
        catch (BadImageFormatException) { n = Mix(n, 1); }
        p[36] = data[36];
        p[52] = 56;
        try { n = Mix(n, new MetadataReader(p, data.Length).Documents.Count); }
        catch (BadImageFormatException) { n = Mix(n, 2); }
        p[52] = data[52];
        p[136] = 255;
        try { n = Mix(n, new MetadataReader(p, data.Length).Documents.Count); }
        catch (BadImageFormatException) { n = Mix(n, 3); }
        p[136] = data[136];
        p[180] = 255;
        try { n = Mix(n, new MetadataReader(p, data.Length).Documents.Count); }
        catch (BadImageFormatException) { n = Mix(n, 4); }
        return n;
    }

    public static int ChildCursor(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        var e = r.GetLocalScope(M.LocalScopeHandle(1)).GetChildren();
        int n = Mix(x, e.Current.GetHashCode());
        if (e.MoveNext()) n = Mix(n, e.Current.GetHashCode());
        n = Mix(n, e.MoveNext() ? 1 : 0);
        return Mix(n, e.Current.GetHashCode());
    }


    public static int SequencePoints(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        foreach (var method in r.MethodDebugInformation)
        {
            var points = r.GetMethodDebugInformation(method).GetSequencePoints();
            foreach (var point in points)
            {
                n = Mix(n, point.Offset);
                n = Mix(n, point.Document.GetHashCode());
                n = Mix(n, point.StartLine);
                n = Mix(n, point.StartColumn);
                n = Mix(n, point.EndLine);
                n = Mix(n, point.EndColumn);
                n = Mix(n, point.IsHidden ? 1 : 0);
            }
        }
        return n;
    }

    public static int SequenceCopies(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        var m = r.GetMethodDebugInformation(M.MethodDefinitionHandle(1));
        var first = m.GetSequencePoints().GetEnumerator();
        int n = Mix(x, first.Current.Offset);
        n = Mix(n, first.Current.Document.GetHashCode());
        if (!first.MoveNext()) return n;
        var saved = first.Current;
        var copy = first;
        while (first.MoveNext()) n = Mix(n, first.Current.Offset);
        n = Mix(n, saved.Equals(copy.Current) ? 1 : 0);
        n = Mix(n, saved.Equals(first.Current) ? 1 : 0);
        if (copy.MoveNext()) n = Mix(n, copy.Current.IsHidden ? 1 : 0);
        first.Reset();
        return Mix(n, first.Current.Offset);
    }

    public static int ImportRecords(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        foreach (var scope in r.ImportScopes)
        {
            foreach (var entry in r.GetImportScope(scope).GetImports())
            {
                int kind = (int)entry.Kind;
                n = Mix(n, kind);
                n = Mix(n, entry.Alias.GetHashCode());
                n = Mix(n, entry.TargetAssembly.GetHashCode());
                if (kind == 1 || kind == 2 || kind == 4 || kind == 7 || kind == 8)
                    n = Mix(n, entry.TargetNamespace.GetHashCode());
                else n = Mix(n, entry.TargetType.GetHashCode());
            }
        }
        return n;
    }

    public static int ImportCopies(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        var scope = r.GetImportScope(M.ImportScopeHandle(1));
        var e = scope.GetImports().GetEnumerator();
        int n = Mix(x, (int)e.Current.Kind);
        if (!e.MoveNext()) return n;
        try { n = Mix(n, e.Current.TargetType.GetHashCode()); }
        catch (InvalidCastException) { n = Mix(n, 1); }
        var copy = e;
        if (e.MoveNext()) n = Mix(n, (int)e.Current.Kind);
        n = Mix(n, (int)copy.Current.Kind);
        e.Reset();
        if (e.MoveNext()) n = Mix(n, (int)e.Current.Kind);
        return n;
    }

    public static int TruncatedPoints(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        var m = r.GetMethodDebugInformation(M.MethodDefinitionHandle(1));
        int at = r.GetHeapMetadataOffset(HeapIndex.Blob) + M.GetHeapOffset(m.SequencePointsBlob);
        p[at] = 3;
        var e = m.GetSequencePoints().GetEnumerator();
        try { return Mix(x, e.MoveNext() ? 1 : 0); }
        catch (BadImageFormatException) { return Mix(x, 3); }
    }

    public static int MalformedImport(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        var scope = r.GetImportScope(M.ImportScopeHandle(1));
        int at = r.GetHeapMetadataOffset(HeapIndex.Blob) + M.GetHeapOffset(scope.ImportsBlob);
        p[at + 1] = 255;
        var e = scope.GetImports().GetEnumerator();
        try { return Mix(x, e.MoveNext() ? 1 : 0); }
        catch (BadImageFormatException) { return Mix(x, 9); }
    }


    public static int WideReferences(int x)
    {
        int rows = x == 0 ? 2047 : x == 1 ? 2048 : x < 0 ? 65535 : 65536;
        var data = Image(x, rows);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = Mix(x, r.GetTableRowSize(TableIndex.LocalScope));
        n = Mix(n, r.GetTableRowSize(TableIndex.CustomDebugInformation));
        n = Mix(n, r.GetTableRowSize(TableIndex.StateMachineMethod));
        n = Mix(n, r.GetTableRowSize(TableIndex.TypeDef));
        n = Mix(n, r.GetTableRowCount(TableIndex.MethodDef));
        n = Mix(n, r.GetLocalScopes(M.MethodDefinitionHandle(rows)).Count);
        n = Mix(n, r.GetLocalScope(M.LocalScopeHandle(3)).Method.GetHashCode());
        n = Mix(n, r.GetCustomDebugInformation(M.DocumentHandle(1)).Count);
        n = Mix(n, r.GetMethodDebugInformation(M.MethodDefinitionHandle(2)).GetStateMachineKickoffMethod().GetHashCode());
        return n;
    }

    public static int MultiDocument(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        // Switch documents between two ordinary sequence points.
        var method = r.GetMethodDebugInformation(M.MethodDefinitionHandle(1));
        int at = r.GetHeapMetadataOffset(HeapIndex.Blob) + M.GetHeapOffset(method.SequencePointsBlob);
        p[at] = 13;
        p[at + 7] = 0;
        p[at + 8] = 2;
        p[at + 9] = 4;
        p[at + 10] = 0;
        p[at + 11] = 5;
        p[at + 12] = 2;
        p[at + 13] = 127;
        int n = x;
        foreach (var pt in method.GetSequencePoints())
        {
            n = Mix(n, pt.Document.GetHashCode());
            n = Mix(n, pt.StartColumn);
            n = Mix(n, pt.EndColumn);
            n = Mix(n, pt.StartLine);
            n = Mix(n, pt.Offset);
        }
        return n;
    }
}
