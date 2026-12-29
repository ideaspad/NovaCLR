using System;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using M = System.Reflection.Metadata.Ecma335.MetadataTokens;

public static class Metadata32Cases
{
    private static int Mix(int h, int value) => unchecked((h * 31) ^ value);

    public static int ModuleDefinitionRows(int x)
    {
        var a = (ModuleDefinitionHandle)M.EntityHandle(0x00000000 | ((x) & 0xffffff));
        var b = (ModuleDefinitionHandle)M.EntityHandle(0x00000000 | ((x & 7) & 0xffffff));
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((ModuleDefinitionHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((ModuleDefinitionHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int TypeReferenceRows(int x)
    {
        var a = M.TypeReferenceHandle(x);
        var b = M.TypeReferenceHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((TypeReferenceHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((TypeReferenceHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int TypeDefinitionRows(int x)
    {
        var a = M.TypeDefinitionHandle(x);
        var b = M.TypeDefinitionHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((TypeDefinitionHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((TypeDefinitionHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int FieldDefinitionRows(int x)
    {
        var a = M.FieldDefinitionHandle(x);
        var b = M.FieldDefinitionHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((FieldDefinitionHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((FieldDefinitionHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int MethodDefinitionRows(int x)
    {
        var a = M.MethodDefinitionHandle(x);
        var b = M.MethodDefinitionHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((MethodDefinitionHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((MethodDefinitionHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int ParameterRows(int x)
    {
        var a = M.ParameterHandle(x);
        var b = M.ParameterHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((ParameterHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((ParameterHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int InterfaceImplementationRows(int x)
    {
        var a = M.InterfaceImplementationHandle(x);
        var b = M.InterfaceImplementationHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((InterfaceImplementationHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((InterfaceImplementationHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int MemberReferenceRows(int x)
    {
        var a = M.MemberReferenceHandle(x);
        var b = M.MemberReferenceHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((MemberReferenceHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((MemberReferenceHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int ConstantRows(int x)
    {
        var a = M.ConstantHandle(x);
        var b = M.ConstantHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((ConstantHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((ConstantHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int CustomAttributeRows(int x)
    {
        var a = M.CustomAttributeHandle(x);
        var b = M.CustomAttributeHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((CustomAttributeHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((CustomAttributeHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int DeclarativeSecurityAttributeRows(int x)
    {
        var a = M.DeclarativeSecurityAttributeHandle(x);
        var b = M.DeclarativeSecurityAttributeHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((DeclarativeSecurityAttributeHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((DeclarativeSecurityAttributeHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int StandaloneSignatureRows(int x)
    {
        var a = M.StandaloneSignatureHandle(x);
        var b = M.StandaloneSignatureHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((StandaloneSignatureHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((StandaloneSignatureHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int EventDefinitionRows(int x)
    {
        var a = M.EventDefinitionHandle(x);
        var b = M.EventDefinitionHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((EventDefinitionHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((EventDefinitionHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int PropertyDefinitionRows(int x)
    {
        var a = M.PropertyDefinitionHandle(x);
        var b = M.PropertyDefinitionHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((PropertyDefinitionHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((PropertyDefinitionHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int MethodImplementationRows(int x)
    {
        var a = M.MethodImplementationHandle(x);
        var b = M.MethodImplementationHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((MethodImplementationHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((MethodImplementationHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int ModuleReferenceRows(int x)
    {
        var a = M.ModuleReferenceHandle(x);
        var b = M.ModuleReferenceHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((ModuleReferenceHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((ModuleReferenceHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int TypeSpecificationRows(int x)
    {
        var a = M.TypeSpecificationHandle(x);
        var b = M.TypeSpecificationHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((TypeSpecificationHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((TypeSpecificationHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int AssemblyDefinitionRows(int x)
    {
        var a = (AssemblyDefinitionHandle)M.EntityHandle(0x20000000 | ((x) & 0xffffff));
        var b = (AssemblyDefinitionHandle)M.EntityHandle(0x20000000 | ((x & 7) & 0xffffff));
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((AssemblyDefinitionHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((AssemblyDefinitionHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int AssemblyReferenceRows(int x)
    {
        var a = M.AssemblyReferenceHandle(x);
        var b = M.AssemblyReferenceHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((AssemblyReferenceHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((AssemblyReferenceHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int AssemblyFileRows(int x)
    {
        var a = M.AssemblyFileHandle(x);
        var b = M.AssemblyFileHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((AssemblyFileHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((AssemblyFileHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int ExportedTypeRows(int x)
    {
        var a = M.ExportedTypeHandle(x);
        var b = M.ExportedTypeHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((ExportedTypeHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((ExportedTypeHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int ManifestResourceRows(int x)
    {
        var a = M.ManifestResourceHandle(x);
        var b = M.ManifestResourceHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((ManifestResourceHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((ManifestResourceHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int GenericParameterRows(int x)
    {
        var a = M.GenericParameterHandle(x);
        var b = M.GenericParameterHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((GenericParameterHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((GenericParameterHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int MethodSpecificationRows(int x)
    {
        var a = M.MethodSpecificationHandle(x);
        var b = M.MethodSpecificationHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((MethodSpecificationHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((MethodSpecificationHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int GenericParameterConstraintRows(int x)
    {
        var a = M.GenericParameterConstraintHandle(x);
        var b = M.GenericParameterConstraintHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((GenericParameterConstraintHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((GenericParameterConstraintHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int DocumentRows(int x)
    {
        var a = M.DocumentHandle(x);
        var b = M.DocumentHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((DocumentHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((DocumentHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int MethodDebugInformationRows(int x)
    {
        var a = M.MethodDebugInformationHandle(x);
        var b = M.MethodDebugInformationHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((MethodDebugInformationHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((MethodDebugInformationHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int LocalScopeRows(int x)
    {
        var a = M.LocalScopeHandle(x);
        var b = M.LocalScopeHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((LocalScopeHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((LocalScopeHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int LocalVariableRows(int x)
    {
        var a = M.LocalVariableHandle(x);
        var b = M.LocalVariableHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((LocalVariableHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((LocalVariableHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int LocalConstantRows(int x)
    {
        var a = M.LocalConstantHandle(x);
        var b = M.LocalConstantHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((LocalConstantHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((LocalConstantHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int ImportScopeRows(int x)
    {
        var a = M.ImportScopeHandle(x);
        var b = M.ImportScopeHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((ImportScopeHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((ImportScopeHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int CustomDebugInformationRows(int x)
    {
        var a = M.CustomDebugInformationHandle(x);
        var b = M.CustomDebugInformationHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((CustomDebugInformationHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        EntityHandle e = a;
        result = Mix(result, e.GetHashCode());
        result = Mix(result, M.GetRowNumber(e));
        result = Mix(result, M.GetToken(e));
        result = Mix(result, ((CustomDebugInformationHandle)e).GetHashCode());
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int UserStringRows(int x)
    {
        var a = M.UserStringHandle(x);
        var b = M.UserStringHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((UserStringHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        result = Mix(result, M.GetHeapOffset(h));
        result = Mix(result, M.GetHeapOffset(a));
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int BlobRows(int x)
    {
        var a = M.BlobHandle(x);
        var b = M.BlobHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((BlobHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        result = Mix(result, M.GetHeapOffset(h));
        result = Mix(result, M.GetHeapOffset(a));
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int GuidRows(int x)
    {
        var a = M.GuidHandle(x);
        var b = M.GuidHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((GuidHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        result = Mix(result, M.GetHeapOffset(h));
        result = Mix(result, M.GetHeapOffset(a));
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int StringRows(int x)
    {
        var a = M.StringHandle(x);
        var b = M.StringHandle(x & 7);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((StringHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        result = Mix(result, M.GetHeapOffset(h));
        result = Mix(result, M.GetHeapOffset(a));
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int NamespaceDefinitionRows(int x)
    {
        var a = default(NamespaceDefinitionHandle);
        var b = default(NamespaceDefinitionHandle);
        Handle h = a;
        int flags = (a.IsNil ? 1 : 0) | (a == b ? 2 : 0) | (a != b ? 4 : 0)
            | (a.Equals(b) ? 8 : 0) | (a.Equals((object)b) ? 16 : 0)
            | (a.Equals((NamespaceDefinitionHandle)h) ? 32 : 0);
        int result = Mix(Mix(flags, a.GetHashCode()), h.GetHashCode());
        result = Mix(result, M.GetHeapOffset(h));
        return Mix(Mix(result, (int)h.Kind), h.IsNil ? 1 : 0);
    }

    public static int GeneralRows(int x)
    {
        Handle left = M.MethodDefinitionHandle(x);
        Handle right = M.MethodDefinitionHandle(x & 7);
        int flags = (left == right ? 1 : 0) | (left != right ? 2 : 0)
            | (left.Equals(right) ? 4 : 0) | (left.Equals((object)right) ? 8 : 0);
        EntityHandle a = (EntityHandle)left;
        EntityHandle b = (EntityHandle)right;
        flags |= (a == b ? 16 : 0) | (a != b ? 32 : 0)
            | (a.Equals(b) ? 64 : 0) | (a.Equals((object)b) ? 128 : 0);
        Handle restored = a;
        return Mix(Mix(Mix(flags, (int)a.Kind), a.IsNil ? 1 : 0), M.GetToken(restored));
    }

    public static int Discovery(int x)
    {
        if (Handle.AssemblyDefinition.IsNil || EntityHandle.ModuleDefinition.IsNil) return x;
        EntityHandle assembly = Handle.AssemblyDefinition;
        EntityHandle module = Handle.ModuleDefinition;
        var a = EntityHandle.AssemblyDefinition;
        var b = EntityHandle.ModuleDefinition;
        return Mix(Mix(Mix(Mix(M.TableCount, M.HeapCount), M.GetToken(assembly)), M.GetToken(module)),
            a.GetHashCode() ^ b.GetHashCode() ^ x);
    }

    public static int AsToken(int x)
    {
        try
        {
            Handle h = M.Handle(x);
            EntityHandle e = M.EntityHandle(x);
            return Mix(Mix(M.GetToken(h), M.GetToken(e)), M.GetRowNumber(e));
        }
        catch (ArgumentException) { return x ^ 37; }
    }

    public static int KindRows(int x)
    {
        try
        {
            var a = M.EntityHandle(TableIndex.TypeDef, x);
            var b = M.Handle(TableIndex.TypeDef, x);
            return Mix(M.GetToken(a), M.GetToken(b));
        }
        catch (ArgumentOutOfRangeException) { return x ^ 53; }
    }

    public static int InvalidConversion(int x)
    {
        Handle h = M.GenericParameterHandle(x);
        int value = 0;
        try { value ^= ((ParameterHandle)h).GetHashCode(); }
        catch (InvalidCastException) { value ^= 17; }
        try { value ^= M.GetHeapOffset(h); }
        catch (ArgumentException) { value ^= 31; }
        try { value ^= M.GetToken((Handle)M.StringHandle(x)); }
        catch (ArgumentException) { value ^= 43; }
        return x ^ value;
    }

    public static int DebugMappings(int x)
    {
        var entry = M.MethodDefinitionHandle(x);
        var record = entry.ToDebugInformationHandle();
        var name = M.DocumentNameBlobHandle(x);
        BlobHandle blob = name;
        DocumentNameBlobHandle other;
        try { other = (DocumentNameBlobHandle)blob; }
        catch (InvalidCastException) { return x ^ 73; }
        int flags = (other == name ? 1 : 0) | (name != other ? 2 : 0)
            | (name.Equals(other) ? 4 : 0) | (name.Equals((object)other) ? 8 : 0)
            | (name.IsNil ? 16 : 0);
        return Mix(Mix(name.GetHashCode(), flags), record.ToDefinitionHandle().GetHashCode());
    }

    public static int Labels(int x)
    {
        LabelHandle left = default;
        LabelHandle right = default;
        var flags = (left == right ? 1 : 0) | (left != right ? 2 : 0)
            | (left.Equals(right) ? 4 : 0) | (left.Equals((object)right) ? 8 : 0)
            | (left.IsNil ? 16 : 0);
        return Mix(Mix(left.Id, flags), left.GetHashCode() ^ x);
    }

    public static int Compared(int x)
    {
        EntityHandle a = M.PropertyDefinitionHandle(x);
        EntityHandle b = x > 0 ? M.EventDefinitionHandle(1) : M.PropertyDefinitionHandle(0);
        Handle h = a;
        Handle k = b;
        int value = Mix(HandleComparer.Default.Compare(a, b), HandleComparer.Default.Compare(h, k));
        value = Mix(value, HandleComparer.Default.Equals(a, b) ? 1 : 0);
        value = Mix(value, HandleComparer.Default.Equals(h, k) ? 2 : 0);
        return Mix(Mix(value, HandleComparer.Default.GetHashCode(a)), HandleComparer.Default.GetHashCode(h));
    }

    public static int EncodeHasCustomAttribute(int x)
    {
        EntityHandle value = x < 0 ? M.CustomDebugInformationHandle(x) : M.MethodSpecificationHandle(x);
        try { return CodedIndex.HasCustomAttribute(value); }
        catch (ArgumentException) { return x ^ 5; }
    }

    public static int EncodeHasCustomDebugInformation(int x)
    {
        EntityHandle value = x < 0 ? M.CustomDebugInformationHandle(x) : M.ImportScopeHandle(x);
        try { return CodedIndex.HasCustomDebugInformation(value); }
        catch (ArgumentException) { return x ^ 5; }
    }

    public static int EncodeHasConstant(int x)
    {
        EntityHandle value = x < 0 ? M.CustomDebugInformationHandle(x) : M.PropertyDefinitionHandle(x);
        try { return CodedIndex.HasConstant(value); }
        catch (ArgumentException) { return x ^ 2; }
    }

    public static int EncodeCustomAttributeType(int x)
    {
        EntityHandle value = x < 0 ? M.CustomDebugInformationHandle(x) : M.MemberReferenceHandle(x);
        try { return CodedIndex.CustomAttributeType(value); }
        catch (ArgumentException) { return x ^ 3; }
    }

    public static int EncodeHasDeclSecurity(int x)
    {
        EntityHandle value = x < 0 ? M.CustomDebugInformationHandle(x) : (AssemblyDefinitionHandle)M.EntityHandle(0x20000000 | (x & 0xffffff));
        try { return CodedIndex.HasDeclSecurity(value); }
        catch (ArgumentException) { return x ^ 2; }
    }

    public static int EncodeHasFieldMarshal(int x)
    {
        EntityHandle value = x < 0 ? M.CustomDebugInformationHandle(x) : M.ParameterHandle(x);
        try { return CodedIndex.HasFieldMarshal(value); }
        catch (ArgumentException) { return x ^ 1; }
    }

    public static int EncodeHasSemantics(int x)
    {
        EntityHandle value = x < 0 ? M.CustomDebugInformationHandle(x) : M.PropertyDefinitionHandle(x);
        try { return CodedIndex.HasSemantics(value); }
        catch (ArgumentException) { return x ^ 1; }
    }

    public static int EncodeImplementation(int x)
    {
        EntityHandle value = x < 0 ? M.CustomDebugInformationHandle(x) : M.ExportedTypeHandle(x);
        try { return CodedIndex.Implementation(value); }
        catch (ArgumentException) { return x ^ 2; }
    }

    public static int EncodeMemberForwarded(int x)
    {
        EntityHandle value = x < 0 ? M.CustomDebugInformationHandle(x) : M.MethodDefinitionHandle(x);
        try { return CodedIndex.MemberForwarded(value); }
        catch (ArgumentException) { return x ^ 1; }
    }

    public static int EncodeMemberRefParent(int x)
    {
        EntityHandle value = x < 0 ? M.CustomDebugInformationHandle(x) : M.TypeSpecificationHandle(x);
        try { return CodedIndex.MemberRefParent(value); }
        catch (ArgumentException) { return x ^ 3; }
    }

    public static int EncodeMethodDefOrRef(int x)
    {
        EntityHandle value = x < 0 ? M.CustomDebugInformationHandle(x) : M.MemberReferenceHandle(x);
        try { return CodedIndex.MethodDefOrRef(value); }
        catch (ArgumentException) { return x ^ 1; }
    }

    public static int EncodeResolutionScope(int x)
    {
        EntityHandle value = x < 0 ? M.CustomDebugInformationHandle(x) : M.TypeReferenceHandle(x);
        try { return CodedIndex.ResolutionScope(value); }
        catch (ArgumentException) { return x ^ 2; }
    }

    public static int EncodeTypeDefOrRef(int x)
    {
        EntityHandle value = x < 0 ? M.CustomDebugInformationHandle(x) : M.TypeReferenceHandle(x);
        try { return CodedIndex.TypeDefOrRef(value); }
        catch (ArgumentException) { return x ^ 2; }
    }

    public static int EncodeTypeDefOrRefOrSpec(int x)
    {
        EntityHandle value = x < 0 ? M.CustomDebugInformationHandle(x) : M.TypeSpecificationHandle(x);
        try { return CodedIndex.TypeDefOrRefOrSpec(value); }
        catch (ArgumentException) { return x ^ 2; }
    }

    public static int EncodeTypeOrMethodDef(int x)
    {
        EntityHandle value = x < 0 ? M.CustomDebugInformationHandle(x) : M.MethodDefinitionHandle(x);
        try { return CodedIndex.TypeOrMethodDef(value); }
        catch (ArgumentException) { return x ^ 1; }
    }

    public static int IndexLookup(int x)
    {
        int result = x;
        for (int i = 0; i < 256; i++)
        {
            var kind = (HandleKind)(byte)(i + x);
            var t = M.TryGetTableIndex(kind, out var table);
            var h = M.TryGetHeapIndex(kind, out var heap);
            result = Mix(result, (t ? 1 : 0) | (h ? 2 : 0) | ((int)table << 8) | ((int)heap << 16));
        }
        return result;
    }

    public static int VirtualRows(int x)
    {
        var id = x & 0xffffff;
        var e = M.EntityHandle(unchecked((int)0xa3000000) | id);
        Handle h = e;
        var a = (AssemblyReferenceHandle)e;
        var b = (AssemblyReferenceHandle)h;
        var result = Mix(Mix(M.GetToken(e), M.GetRowNumber(e)), a.GetHashCode());
        result = Mix(result, CodedIndex.HasCustomAttribute(e));
        result = Mix(result, b.GetHashCode());
        var invalid = M.EntityHandle(unchecked((int)0x82000000) | id);
        try { result ^= ((TypeDefinitionHandle)invalid).GetHashCode(); }
        catch (InvalidCastException) { result ^= 41; }
        var user = M.Handle(unchecked((int)0xf0000000) | id);
        try { result ^= ((UserStringHandle)user).GetHashCode(); }
        catch (InvalidCastException) { result ^= 67; }
        return Mix(Mix(result, M.GetHeapOffset(user)), M.GetToken(user));
    }

    public static int UserTokens(int x)
    {
        var token = 0x70000000 | (x & 0xffffff);
        var h = M.Handle(token);
        int result = Mix(M.GetToken(h), M.GetHeapOffset(h));
        try { result ^= M.EntityHandle(token).GetHashCode(); }
        catch (ArgumentException) { result ^= 73; }
        try { result ^= ((EntityHandle)h).GetHashCode(); }
        catch (InvalidCastException) { result ^= 89; }
        return Mix(result, ((UserStringHandle)h).GetHashCode());
    }

    private static Handle Roundtrip(MethodDefinitionHandle method) => method;

    public static int BoxedRows(int x)
    {
        var method = M.MethodDefinitionHandle(x);
        Handle h = method;
        object boxed = h;
        int result = M.GetToken((Handle)boxed);
        if (method.Equals(boxed)) result ^= 23;
        if (((EntityHandle)h).Equals(boxed)) result ^= 37;
        if (h.Equals(boxed)) result ^= 41;
        if (h.Equals(null)) result ^= 47;
        if (h.Equals("plain text")) result ^= 53;
        if (boxed is Handle) result ^= 59;
        if (boxed is MethodDefinitionHandle) result ^= 61;
        if (object.Equals(boxed, (object)h)) result ^= 67;
        try { result ^= ((EntityHandle)boxed).GetHashCode(); }
        catch (InvalidCastException) { result ^= 43; }
        return result;
    }

    public static int MixedHeapOrder(int x)
    {
        var comparer = HandleComparer.Default;
        var st = M.StringHandle(x);
        var blob = M.BlobHandle(x);
        var guid = M.GuidHandle(x);
        int value = Mix(comparer.Compare(st, M.StringHandle(1)), comparer.Compare(blob, M.BlobHandle(1)));
        value = Mix(value, comparer.Compare(guid, M.GuidHandle(1)));
        value = Mix(value, comparer.Compare(guid, M.StringHandle(1)));
        return Mix(value, comparer.Compare(blob, M.StringHandle(1)));
    }

    public static int PassedRows(int x)
    {
        return M.GetToken(Roundtrip(M.MethodDefinitionHandle(x)));
    }

    public static int Headers(int x)
    {
        int result = x;
        for (int i = 0; i < 256; i++)
        {
            var h = new SignatureHeader((byte)(i + x));
            var other = new SignatureHeader(h.Kind, h.CallingConvention, h.Attributes);
            int flags = (h == other ? 1 : 0) | (h != other ? 2 : 0) | (h.Equals(other) ? 4 : 0)
                | (h.Equals((object)other) ? 8 : 0) | (h.IsGeneric ? 16 : 0)
                | (h.IsInstance ? 32 : 0) | (h.HasExplicitThis ? 64 : 0);
            result = Mix(result, flags);
            result = Mix(result, (int)h.Kind);
            result = Mix(result, (int)h.CallingConvention);
            result = Mix(result, (int)h.Attributes);
            result = Mix(Mix(result, h.GetHashCode()), other.RawValue);
        }
        return result;
    }

    public static int HeaderText(int x)
    {
        int result = x;
        for (int i = 0; i < 256; i++)
        {
            var value = new SignatureHeader((byte)i).ToString();
            for (int j = 0; j < value.Length; j++) result = Mix(result, value[j]);
        }
        return result;
    }
}
