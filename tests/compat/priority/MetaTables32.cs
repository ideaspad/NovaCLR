using System;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using M = System.Reflection.Metadata.Ecma335.MetadataTokens;

public static unsafe class MetaTables32Cases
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

    // A standalone ECMA-335 root. The fixture includes a nested type, two
    // method rows, a P/Invoke map, generic constraints and linked resources.
    private static byte[] Image(int x)
    {
        var s = new BlobBuilder();
        s.WriteByte(0);
        int module = Name(s, "Sample.dll");
        int global = Name(s, "<Module>");
        int space = Name(s, "Demo");
        int widget = Name(s, "Widget");
        int inner = Name(s, "Inner");
        int objectName = Name(s, "Object");
        int system = Name(s, "System");
        int iface = Name(s, "IFace");
        int field = Name(s, "Value");
        int method = Name(s, "Invoke");
        int param = Name(s, "arg");
        int property = Name(s, "Prop");
        int eventName = Name(s, "Changed");
        int assembly = Name(s, "Sample");
        int dependency = Name(s, "Library");
        int external = Name(s, "native");
        int member = Name(s, ".ctor");
        int generic = Name(s, "T");
        int file = Name(s, "extra.netmodule");
        int resource = Name(s, "readme");
        s.Align(4);

        var h = new BlobBuilder();
        h.WriteByte(0);
        int fld = BlobAt(h, new byte[] { 6, 8 });
        int meth = BlobAt(h, new byte[] { 0, 1, 1, 8 });
        int ctor = BlobAt(h, new byte[] { 0x20, 0, 1 });
        int attr = BlobAt(h, new byte[] { 1, 0, 0, 0 });
        int native = BlobAt(h, new byte[] { 7 });
        int local = BlobAt(h, new byte[] { 7, 1, 8 });
        int prop = BlobAt(h, new byte[] { 8, 0, 8 });
        int type = BlobAt(h, new byte[] { 0x1d, 8 });
        int inst = BlobAt(h, new byte[] { 10, 1, 8 });
        int key = BlobAt(h, new byte[] { 2, 3, 5, 7 });
        int constant = h.Count;
        h.WriteByte(4);
        h.WriteInt32(x);
        h.Align(4);

        var t = new BlobBuilder();
        t.WriteInt32(0);
        t.WriteInt32(0x01000002);
        const ulong valid = 0x1fc93fb7ff57UL;
        t.WriteUInt64(valid);
        t.WriteUInt64(valid);
        for (int i = 0; i < 45; i++)
        {
            if ((valid & (1UL << i)) == 0) continue;
            int count = i == 2 || i == 11 || i == 12 ? 3 :
                i == 1 || i == 4 || i == 6 || i == 8 || i == 10 || i == 17 || i == 42 ? 2 : 1;
            t.WriteInt32(count);
        }
        Triple(t, 0, module, 1); Pair(t, 0, 0);            // Module
        Triple(t, 6, objectName, system);                  // TypeRef to AssemblyRef #1
        Triple(t, 4, iface, space);                        // TypeRef to Module #1
        t.WriteInt32(0); Triple(t, global, 0, 0); Pair(t, 1, 1);
        t.WriteInt32(1); Triple(t, widget, space, 5); Pair(t, 1, 1);
        t.WriteInt32(2); Triple(t, inner, 0, 5); Pair(t, 2, 2);
        Triple(t, 0x8056, field, fld); Triple(t, 6, field, fld);
        t.WriteInt32(0); Triple(t, 0x80, 0x2016, method); Pair(t, meth, 1);
        t.WriteInt32(0x1234); Triple(t, 0, 6, method); Pair(t, meth, 2);
        Triple(t, 0x1010, 1, param); Triple(t, 0, 1, param);
        Pair(t, 2, 9);                                     // InterfaceImpl
        Triple(t, 9, member, ctor); Triple(t, 16, field, fld);
        Triple(t, 8, 4, constant); Triple(t, 8, 5, constant); Triple(t, 8, 6, constant);
        Triple(t, 32, 11, attr); Triple(t, 46, 11, attr); Triple(t, 67, 11, attr);
        Pair(t, 2, native);                                // FieldMarshal
        Triple(t, 2, 8, attr);                             // DeclSecurity on TypeDef #2
        Word(t, 4); t.WriteInt32(24); Word(t, 2);          // ClassLayout
        t.WriteInt32(12); Word(t, 2);                       // FieldLayout
        Pair(t, local, meth);                              // StandAloneSig
        Pair(t, 2, 1); Triple(t, 0x200, eventName, 9);
        Pair(t, 2, 1); Triple(t, 0x1200, property, prop);
        Triple(t, 2, 2, 3);                                // MethodSemantics
        Triple(t, 2, 2, 3);                                // MethodImpl
        Word(t, external); Word(t, type);                  // ModuleRef and TypeSpec
        Pair(t, 0x100, 3); Pair(t, method, 1);             // ImplMap
        t.WriteInt32(0x5432); Word(t, 1);                  // FieldRVA
        t.WriteInt32(0x8004); Pair(t, 1, 0); Pair(t, 0, 0);
        t.WriteInt32(0); Triple(t, 0, assembly, 0);
        Pair(t, 2, 0); Pair(t, 0, 0); t.WriteInt32(0x100);
        Pair(t, key, dependency); Pair(t, 0, key);
        t.WriteInt32(0); Pair(t, file, key);
        t.WriteInt32(0x200000); t.WriteInt32(0); Triple(t, widget, space, 5);
        t.WriteInt32(99); t.WriteInt32(1); Pair(t, resource, 4);
        Pair(t, 3, 2);                                     // NestedClass
        Pair(t, 0, 0); Pair(t, 3, generic);
        Pair(t, 0, 4); Pair(t, 4, generic);
        Pair(t, 2, inst); Pair(t, 2, 9);                   // MethodSpec and GenericParamConstraint
        t.Align(4);

        var b = new BlobBuilder();
        b.WriteUInt32(0x424a5342);
        Pair(b, 1, 1);
        b.WriteInt32(0);
        b.WriteInt32(12);
        b.WriteUTF8("v4.0.30319\0\0", false);
        Pair(b, 0, 5);
        int at = 108;
        b.WriteInt32(at); b.WriteInt32(t.Count); b.WriteUTF8("#~\0\0", false);
        at += t.Count;
        b.WriteInt32(at); b.WriteInt32(s.Count); b.WriteUTF8("#Strings\0\0\0\0", false);
        at += s.Count;
        b.WriteInt32(at); b.WriteInt32(4); b.WriteUTF8("#US\0", false);
        b.WriteInt32(at + 4); b.WriteInt32(16); b.WriteUTF8("#GUID\0\0\0", false);
        b.WriteInt32(at + 20); b.WriteInt32(h.Count); b.WriteUTF8("#Blob\0\0\0", false);
        t.WriteContentTo(b);
        s.WriteContentTo(b);
        b.WriteInt32(0);
        for (int i = 0; i < 16; i++) b.WriteByte((byte)i);
        h.WriteContentTo(b);
        return b.ToArray();
    }

    public static int TypeRows(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        var v1 = r.GetTypeReference(M.TypeReferenceHandle(1));
        n = Mix(n, v1.ResolutionScope.GetHashCode());
        n = Mix(n, v1.Name.GetHashCode());
        n = Mix(n, v1.Namespace.GetHashCode());

        var v2 = r.GetTypeDefinition(M.TypeDefinitionHandle(2));
        n = Mix(n, (int)v2.Attributes);
        n = Mix(n, v2.Name.GetHashCode());
        n = Mix(n, v2.Namespace.GetHashCode());
        n = Mix(n, v2.BaseType.GetHashCode());
        n = Mix(n, v2.NamespaceDefinition.GetHashCode());
        n = Mix(n, v2.IsNested ? 1 : 0);
        n = Mix(n, v2.GetCustomAttributes().Count);

        var v9 = r.GetInterfaceImplementation(M.InterfaceImplementationHandle(1));
        n = Mix(n, v9.Interface.GetHashCode());
        n = Mix(n, v9.GetCustomAttributes().Count);
        return n;
    }

    public static int MethodRows(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        var v4 = r.GetFieldDefinition(M.FieldDefinitionHandle(1));
        n = Mix(n, (int)v4.Attributes);
        n = Mix(n, v4.Name.GetHashCode());
        n = Mix(n, v4.Signature.GetHashCode());
        n = Mix(n, v4.GetCustomAttributes().Count);

        var v6 = r.GetMethodDefinition(M.MethodDefinitionHandle(1));
        n = Mix(n, v6.RelativeVirtualAddress);
        n = Mix(n, (int)v6.ImplAttributes);
        n = Mix(n, (int)v6.Attributes);
        n = Mix(n, v6.Name.GetHashCode());
        n = Mix(n, v6.Signature.GetHashCode());
        n = Mix(n, v6.GetCustomAttributes().Count);

        var v8 = r.GetParameter(M.ParameterHandle(1));
        n = Mix(n, (int)v8.Attributes);
        n = Mix(n, v8.SequenceNumber);
        n = Mix(n, v8.Name.GetHashCode());
        n = Mix(n, v8.GetCustomAttributes().Count);
        return n;
    }

    public static int ReferenceRows(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        var v10 = r.GetMemberReference(M.MemberReferenceHandle(1));
        n = Mix(n, v10.Parent.GetHashCode());
        n = Mix(n, v10.Name.GetHashCode());
        n = Mix(n, v10.Signature.GetHashCode());
        n = Mix(n, v10.GetCustomAttributes().Count);

        var v11 = r.GetConstant(M.ConstantHandle(1));
        n = Mix(n, (int)v11.TypeCode);
        n = Mix(n, v11.Parent.GetHashCode());
        n = Mix(n, v11.Value.GetHashCode());

        var v12 = r.GetCustomAttribute(M.CustomAttributeHandle(1));
        n = Mix(n, v12.Parent.GetHashCode());
        n = Mix(n, v12.Constructor.GetHashCode());
        n = Mix(n, v12.Value.GetHashCode());
        return n;
    }

    public static int PermissionAndSignature(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        var v14 = r.GetDeclarativeSecurityAttribute(M.DeclarativeSecurityAttributeHandle(1));
        n = Mix(n, (int)v14.Action);
        n = Mix(n, v14.Parent.GetHashCode());
        n = Mix(n, v14.PermissionSet.GetHashCode());

        var v17 = r.GetStandaloneSignature(M.StandaloneSignatureHandle(1));
        n = Mix(n, v17.Signature.GetHashCode());
        n = Mix(n, v17.GetCustomAttributes().Count);
        return n;
    }

    public static int SemanticRows(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        var v20 = r.GetEventDefinition(M.EventDefinitionHandle(1));
        n = Mix(n, (int)v20.Attributes);
        n = Mix(n, v20.Name.GetHashCode());
        n = Mix(n, v20.Type.GetHashCode());
        n = Mix(n, v20.GetCustomAttributes().Count);

        var v23 = r.GetPropertyDefinition(M.PropertyDefinitionHandle(1));
        n = Mix(n, (int)v23.Attributes);
        n = Mix(n, v23.Name.GetHashCode());
        n = Mix(n, v23.Signature.GetHashCode());
        n = Mix(n, v23.GetCustomAttributes().Count);

        var v25 = r.GetMethodImplementation(M.MethodImplementationHandle(1));
        n = Mix(n, v25.Type.GetHashCode());
        n = Mix(n, v25.MethodBody.GetHashCode());
        n = Mix(n, v25.MethodDeclaration.GetHashCode());
        n = Mix(n, v25.GetCustomAttributes().Count);
        return n;
    }

    public static int ImportRows(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        var v26 = r.GetModuleReference(M.ModuleReferenceHandle(1));
        n = Mix(n, v26.Name.GetHashCode());
        n = Mix(n, v26.GetCustomAttributes().Count);

        var v27 = r.GetTypeSpecification(M.TypeSpecificationHandle(1));
        n = Mix(n, v27.Signature.GetHashCode());
        n = Mix(n, v27.GetCustomAttributes().Count);

        var import = r.GetMethodDefinition(M.MethodDefinitionHandle(1)).GetImport();
        n = Mix(n, (int)import.Attributes);
        n = Mix(n, import.Name.GetHashCode());
        n = Mix(n, import.Module.GetHashCode());
        return n;
    }

    public static int ManifestRows(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        var v35 = r.GetAssemblyReference(M.AssemblyReferenceHandle(1));
        n = Mix(n, (int)v35.Flags);
        n = Mix(n, v35.PublicKeyOrToken.GetHashCode());
        n = Mix(n, v35.Name.GetHashCode());
        n = Mix(n, v35.Culture.GetHashCode());
        n = Mix(n, v35.HashValue.GetHashCode());
        n = Mix(n, v35.GetCustomAttributes().Count);

        var v38 = r.GetAssemblyFile(M.AssemblyFileHandle(1));
        n = Mix(n, v38.ContainsMetadata ? 1 : 0);
        n = Mix(n, v38.Name.GetHashCode());
        n = Mix(n, v38.HashValue.GetHashCode());
        n = Mix(n, v38.GetCustomAttributes().Count);

        var v39 = r.GetExportedType(M.ExportedTypeHandle(1));
        n = Mix(n, (int)v39.Attributes);
        n = Mix(n, v39.Name.GetHashCode());
        n = Mix(n, v39.Namespace.GetHashCode());
        n = Mix(n, v39.Implementation.GetHashCode());
        n = Mix(n, v39.NamespaceDefinition.GetHashCode());
        n = Mix(n, v39.IsForwarder ? 1 : 0);
        n = Mix(n, v39.GetCustomAttributes().Count);

        var v40 = r.GetManifestResource(M.ManifestResourceHandle(1));
        n = Mix(n, (int)v40.Offset);
        n = Mix(n, (int)v40.Attributes);
        n = Mix(n, v40.Name.GetHashCode());
        n = Mix(n, v40.Implementation.GetHashCode());
        n = Mix(n, v40.GetCustomAttributes().Count);
        return n;
    }

    public static int GenericRows(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        var v42 = r.GetGenericParameter(M.GenericParameterHandle(2));
        n = Mix(n, v42.Index);
        n = Mix(n, (int)v42.Attributes);
        n = Mix(n, v42.Parent.GetHashCode());
        n = Mix(n, v42.Name.GetHashCode());
        n = Mix(n, v42.GetCustomAttributes().Count);

        var v43 = r.GetMethodSpecification(M.MethodSpecificationHandle(1));
        n = Mix(n, v43.Method.GetHashCode());
        n = Mix(n, v43.Signature.GetHashCode());
        n = Mix(n, v43.GetCustomAttributes().Count);

        var v44 = r.GetGenericParameterConstraint(M.GenericParameterConstraintHandle(1));
        n = Mix(n, v44.Parameter.GetHashCode());
        n = Mix(n, v44.Type.GetHashCode());
        n = Mix(n, v44.GetCustomAttributes().Count);
        return n;
    }

    public static int EnumerateDefinitions(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        var c0 = r.TypeReferences;
        n = Mix(n, c0.Count);
        var e0 = c0.GetEnumerator();
        while (e0.MoveNext()) n = Mix(n, e0.Current.GetHashCode());

        var c1 = r.TypeDefinitions;
        n = Mix(n, c1.Count);
        var e1 = c1.GetEnumerator();
        while (e1.MoveNext()) n = Mix(n, e1.Current.GetHashCode());

        var c2 = r.FieldDefinitions;
        n = Mix(n, c2.Count);
        var e2 = c2.GetEnumerator();
        while (e2.MoveNext()) n = Mix(n, e2.Current.GetHashCode());

        var c3 = r.MethodDefinitions;
        n = Mix(n, c3.Count);
        var e3 = c3.GetEnumerator();
        while (e3.MoveNext()) n = Mix(n, e3.Current.GetHashCode());
        return n;
    }

    public static int EnumerateRelations(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        var c0 = r.GetMethodDefinition(M.MethodDefinitionHandle(1)).GetParameters();
        n = Mix(n, c0.Count);
        var e0 = c0.GetEnumerator();
        while (e0.MoveNext()) n = Mix(n, e0.Current.GetHashCode());

        var c1 = r.GetTypeDefinition(M.TypeDefinitionHandle(2)).GetInterfaceImplementations();
        n = Mix(n, c1.Count);
        var e1 = c1.GetEnumerator();
        while (e1.MoveNext()) n = Mix(n, e1.Current.GetHashCode());

        var c2 = r.MemberReferences;
        n = Mix(n, c2.Count);
        var e2 = c2.GetEnumerator();
        while (e2.MoveNext()) n = Mix(n, e2.Current.GetHashCode());

        var c3 = r.CustomAttributes;
        n = Mix(n, c3.Count);
        var e3 = c3.GetEnumerator();
        while (e3.MoveNext()) n = Mix(n, e3.Current.GetHashCode());
        return n;
    }

    public static int EnumerateAnnotations(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        var c0 = r.DeclarativeSecurityAttributes;
        n = Mix(n, c0.Count);
        var e0 = c0.GetEnumerator();
        while (e0.MoveNext()) n = Mix(n, e0.Current.GetHashCode());

        var c1 = r.EventDefinitions;
        n = Mix(n, c1.Count);
        var e1 = c1.GetEnumerator();
        while (e1.MoveNext()) n = Mix(n, e1.Current.GetHashCode());

        var c2 = r.PropertyDefinitions;
        n = Mix(n, c2.Count);
        var e2 = c2.GetEnumerator();
        while (e2.MoveNext()) n = Mix(n, e2.Current.GetHashCode());

        var c3 = r.GetTypeDefinition(M.TypeDefinitionHandle(2)).GetMethodImplementations();
        n = Mix(n, c3.Count);
        var e3 = c3.GetEnumerator();
        while (e3.MoveNext()) n = Mix(n, e3.Current.GetHashCode());
        return n;
    }

    public static int EnumerateManifest(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        var c0 = r.AssemblyReferences;
        n = Mix(n, c0.Count);
        var e0 = c0.GetEnumerator();
        while (e0.MoveNext()) n = Mix(n, e0.Current.GetHashCode());

        var c1 = r.AssemblyFiles;
        n = Mix(n, c1.Count);
        var e1 = c1.GetEnumerator();
        while (e1.MoveNext()) n = Mix(n, e1.Current.GetHashCode());

        var c2 = r.ExportedTypes;
        n = Mix(n, c2.Count);
        var e2 = c2.GetEnumerator();
        while (e2.MoveNext()) n = Mix(n, e2.Current.GetHashCode());

        var c3 = r.ManifestResources;
        n = Mix(n, c3.Count);
        var e3 = c3.GetEnumerator();
        while (e3.MoveNext()) n = Mix(n, e3.Current.GetHashCode());
        return n;
    }

    public static int EnumerateChildren(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        var c0 = r.GetTypeDefinition(M.TypeDefinitionHandle(2)).GetGenericParameters();
        n = Mix(n, c0.Count);
        var e0 = c0.GetEnumerator();
        while (e0.MoveNext()) n = Mix(n, e0.Current.GetHashCode());

        var c1 = r.GetGenericParameter(M.GenericParameterHandle(2)).GetConstraints();
        n = Mix(n, c1.Count);
        var e1 = c1.GetEnumerator();
        while (e1.MoveNext()) n = Mix(n, e1.Current.GetHashCode());

        var c2 = r.GetTypeDefinition(M.TypeDefinitionHandle(2)).GetMethods();
        n = Mix(n, c2.Count);
        var e2 = c2.GetEnumerator();
        while (e2.MoveNext()) n = Mix(n, e2.Current.GetHashCode());

        var c3 = r.GetTypeDefinition(M.TypeDefinitionHandle(2)).GetFields();
        n = Mix(n, c3.Count);
        var e3 = c3.GetEnumerator();
        while (e3.MoveNext()) n = Mix(n, e3.Current.GetHashCode());
        return n;
    }

    public static int EnumerateTypeMembers(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        var c0 = r.GetTypeDefinition(M.TypeDefinitionHandle(2)).GetEvents();
        n = Mix(n, c0.Count);
        var e0 = c0.GetEnumerator();
        while (e0.MoveNext()) n = Mix(n, e0.Current.GetHashCode());

        var c1 = r.GetTypeDefinition(M.TypeDefinitionHandle(2)).GetProperties();
        n = Mix(n, c1.Count);
        var e1 = c1.GetEnumerator();
        while (e1.MoveNext()) n = Mix(n, e1.Current.GetHashCode());

        var c2 = r.GetMethodDefinition(M.MethodDefinitionHandle(1)).GetGenericParameters();
        n = Mix(n, c2.Count);
        var e2 = c2.GetEnumerator();
        while (e2.MoveNext()) n = Mix(n, e2.Current.GetHashCode());
        return n;
    }

    public static int TableLocations(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        for (int i = 0; i < 56; i++)
        {
            if (i >= 45 && i < 48) continue;
            n = Mix(n, r.GetTableRowSize((TableIndex)i));
            n = Mix(n, r.GetTableMetadataOffset((TableIndex)i));
        }
        return n;
    }

    public static int Associations(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        var type = r.GetTypeDefinition(M.TypeDefinitionHandle(2));
        var field = r.GetFieldDefinition(M.FieldDefinitionHandle(1));
        var parameter = r.GetParameter(M.ParameterHandle(1));
        var method = r.GetMethodDefinition(M.MethodDefinitionHandle(1));
        var assembly = r.GetAssemblyDefinition();
        n = Mix(n, type.GetDeclarativeSecurityAttributes().Count);
        n = Mix(n, method.GetDeclarativeSecurityAttributes().Count);
        n = Mix(n, assembly.GetDeclarativeSecurityAttributes().Count);
        n = Mix(n, assembly.GetCustomAttributes().Count);
        n = Mix(n, r.GetModuleDefinition().GetCustomAttributes().Count);
        n = Mix(n, r.GetCustomAttributes(M.TypeDefinitionHandle(2)).Count);
        n = Mix(n, field.GetDefaultValue().GetHashCode());
        n = Mix(n, parameter.GetDefaultValue().GetHashCode());
        n = Mix(n, field.GetMarshallingDescriptor().GetHashCode());
        n = Mix(n, parameter.GetMarshallingDescriptor().GetHashCode());
        n = Mix(n, field.GetOffset());
        n = Mix(n, r.GetFieldDefinition(M.FieldDefinitionHandle(2)).GetOffset());
        n = Mix(n, field.GetRelativeVirtualAddress());
        n = Mix(n, r.GetBlobReader(r.GetConstant(field.GetDefaultValue()).Value).ReadInt32());
        return n;
    }

    public static int PropertyAndEvent(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        var prop = r.GetPropertyDefinition(M.PropertyDefinitionHandle(1));
        var ev = r.GetEventDefinition(M.EventDefinitionHandle(1));
        n = Mix(n, prop.GetDefaultValue().GetHashCode());
        var methods = prop.GetAccessors();
        var callbacks = ev.GetAccessors();
        n = Mix(n, methods.Getter.GetHashCode());
        n = Mix(n, methods.Setter.GetHashCode());
        n = Mix(n, callbacks.Adder.GetHashCode());
        n = Mix(n, callbacks.Remover.GetHashCode());
        n = Mix(n, callbacks.Raiser.GetHashCode());
        return n;
    }

    public static int OwnerLookup(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        n = Mix(n, r.GetTypeDefinition(M.TypeDefinitionHandle(3)).GetDeclaringType().GetHashCode());
        n = Mix(n, r.GetFieldDefinition(M.FieldDefinitionHandle(2)).GetDeclaringType().GetHashCode());
        n = Mix(n, r.GetMethodDefinition(M.MethodDefinitionHandle(2)).GetDeclaringType().GetHashCode());
        n = Mix(n, r.GetEventDefinition(M.EventDefinitionHandle(1)).GetDeclaringType().GetHashCode());
        n = Mix(n, r.GetPropertyDefinition(M.PropertyDefinitionHandle(1)).GetDeclaringType().GetHashCode());
        return n;
    }

    public static int LayoutValues(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        var layout = r.GetTypeDefinition(M.TypeDefinitionHandle(2)).GetLayout();
        var absent = r.GetTypeDefinition(M.TypeDefinitionHandle(3)).GetLayout();
        var custom = new TypeLayout(x, x & 7);
        n = Mix(n, layout.Size);
        n = Mix(n, layout.PackingSize);
        n = Mix(n, absent.IsDefault ? 1 : 0);
        n = Mix(n, custom.Size);
        n = Mix(n, custom.PackingSize);
        n = Mix(n, custom.IsDefault ? 1 : 0);
        return n;
    }

    public static int SignatureKinds(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        for (int i = 1; i <= 2; i++)
        {
            n = Mix(n, (int)r.GetMemberReference(M.MemberReferenceHandle(i)).GetKind());
            n = Mix(n, (int)r.GetStandaloneSignature(M.StandaloneSignatureHandle(i)).GetKind());
        }
        return n;
    }

    public static int EnumeratorState(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        var e = r.TypeDefinitions.GetEnumerator();
        if (e.MoveNext()) n = Mix(n, e.Current.GetHashCode());
        var copy = e;
        while (e.MoveNext()) n = Mix(n, e.Current.GetHashCode());
        n = Mix(n, e.Current.GetHashCode());
        n = Mix(n, copy.Current.GetHashCode());
        if (copy.MoveNext()) n = Mix(n, copy.Current.GetHashCode());
        var list = r.GetTypeDefinition(M.TypeDefinitionHandle(2)).GetGenericParameters();
        n = Mix(n, list[0].GetHashCode());
        n = Mix(n, r.GetGenericParameter(list[0]).GetConstraints()[0].GetHashCode());
        return n;
    }

    public static int BadRows(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        var missing = r.GetTypeDefinition(M.TypeDefinitionHandle(4 + (x & 7)));
        n = Mix(n, missing.GetDeclaringType().GetHashCode());
        try { n = Mix(n, missing.Name.GetHashCode()); }
        catch (BadImageFormatException) { n = Mix(n, 1); }
        try { n = Mix(n, r.GetTypeDefinition(M.TypeDefinitionHandle(2)).GetGenericParameters()[1].GetHashCode()); }
        catch (ArgumentOutOfRangeException) { n = Mix(n, 2); }
        try { n = Mix(n, r.GetTableMetadataOffset((TableIndex)45)); }
        catch (ArgumentOutOfRangeException) { n = Mix(n, 3); }
        return n;
    }


    public static int LiveColumns(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        var field = r.GetFieldDefinition(M.FieldDefinitionHandle(1));
        var type = r.GetTypeDefinition(M.TypeDefinitionHandle(2));
        int fieldOffset = r.GetTableMetadataOffset(TableIndex.Field);
        int typeOffset = r.GetTableMetadataOffset(TableIndex.TypeDef);
        int n = (int)field.Attributes;
        p[fieldOffset] = (byte)x;
        n = Mix(n, (int)field.Attributes);
        int thirdType = typeOffset + 2 * r.GetTableRowSize(TableIndex.TypeDef);
        p[thirdType] = (byte)(x & 7);
        n = Mix(n, r.GetTypeDefinition(M.TypeDefinitionHandle(3)).IsNested ? 1 : 0);
        int codedIndex = typeOffset + r.GetTableRowSize(TableIndex.TypeDef) + 8;
        p[codedIndex] = 3;
        try { n = Mix(n, type.BaseType.GetHashCode()); }
        catch (BadImageFormatException) { n = Mix(n, 42); }
        return n;
    }

    public static int SignatureContents(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        var method = r.GetMethodDefinition(M.MethodDefinitionHandle(2));
        var m = r.GetBlobReader(method.Signature);
        int n = Mix(x, (int)m.ReadSignatureHeader().Kind);
        n = Mix(n, m.ReadCompressedInteger());
        n = Mix(n, (int)m.ReadSignatureTypeCode());
        n = Mix(n, (int)m.ReadSignatureTypeCode());
        var signature = r.GetStandaloneSignature(M.StandaloneSignatureHandle(1));
        var locals = r.GetBlobReader(signature.Signature);
        n = Mix(n, (int)locals.ReadSignatureHeader().Kind);
        n = Mix(n, locals.ReadCompressedInteger());
        n = Mix(n, (int)locals.ReadSignatureTypeCode());
        var field = r.GetFieldDefinition(M.FieldDefinitionHandle(1));
        var constant = r.GetConstant(field.GetDefaultValue());
        var value = r.GetBlobReader(constant.Value);
        return Mix(n, (int)value.ReadConstant(constant.TypeCode)!);
    }

    public static int OffsetImage(int x)
    {
        var data = Image(x);
        int start = (x & 31) + 1;
        byte* buffer = stackalloc byte[data.Length + start];
        for (int i = 0; i < data.Length; i++) buffer[i + start] = data[i];
        var r = new MetadataReader(buffer + start, data.Length);
        var type = r.GetTypeDefinition(M.TypeDefinitionHandle(2));
        int n = Mix(x, r.GetString(type.Name).Length);
        n = Mix(n, r.GetString(type.NamespaceDefinition).Length);
        n = Mix(n, r.GetString(type.Namespace).Length);
        n = Mix(n, type.GetFields().Count);
        n = Mix(n, r.GetTypeDefinition(type.GetDeclaringType()).GetDeclaringType().GetHashCode());
        return n;
    }


    public static int AttributeRanges(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = Mix(x, r.GetCustomAttributes(M.MethodImplementationHandle(1)).Count);
        n = Mix(n, r.GetCustomAttributes(M.ConstantHandle(1)).Count);
        n = Mix(n, r.GetCustomAttributes(M.CustomAttributeHandle(1)).Count);
        n = Mix(n, r.GetCustomAttributes(M.TypeReferenceHandle(1)).Count);
        n = Mix(n, r.GetCustomAttributes(M.DeclarativeSecurityAttributeHandle(1)).Count);
        var a = r.GetAssemblyDefinition();
        var m = r.GetModuleDefinition();
        n = Mix(n, (int)a.Flags);
        p[r.GetTableMetadataOffset(TableIndex.Assembly) + 12] = (byte)x;
        p[r.GetTableMetadataOffset(TableIndex.Module)] = (byte)(x >> 8);
        n = Mix(n, (int)a.Flags);
        n = Mix(n, m.Generation);
        return n;
    }

    public static int WalkTypes(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        foreach (var typeHandle in r.TypeDefinitions)
        {
            var type = r.GetTypeDefinition(typeHandle);
            n = Mix(n, r.GetString(type.Name).Length);
            foreach (var method in type.GetMethods())
            {
                var row = r.GetMethodDefinition(method);
                n = Mix(n, row.RelativeVirtualAddress);
                foreach (var parameter in row.GetParameters())
                    n = Mix(n, r.GetParameter(parameter).SequenceNumber);
            }
        }
        foreach (var attr in r.GetAssemblyDefinition().GetCustomAttributes())
            n = Mix(n, r.GetCustomAttribute(attr).Constructor.GetHashCode());
        return n;
    }

    public static int BreakLoop(int x)
    {
        var data = Image(x);
        byte* p = stackalloc byte[data.Length];
        for (int i = 0; i < data.Length; i++) p[i] = data[i];
        var r = new MetadataReader(p, data.Length);
        int n = x;
        foreach (var handle in r.TypeReferences)
        {
            n = Mix(n, r.GetTypeReference(handle).ResolutionScope.GetHashCode());
            if (x < 0) break;
        }
        return n;
    }
}
