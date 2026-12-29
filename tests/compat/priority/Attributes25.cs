#pragma warning disable CS0618, SYSLIB0003, SYSLIB0004, SYSLIB0050, CA1416
public static class Attributes25Cases
{
    public static int AttributeUsage_1(int x)
    {
        var a = new System.AttributeUsageAttribute((System.AttributeTargets)x);
        if (x != 1) a.AllowMultiple = x == 0;
        if (x != 1) a.Inherited = x > 0;
        return (int)a.ValidOn
            + (a.AllowMultiple ? 4 : 0)
            + (a.Inherited ? 7 : 0);
    }

    public static int AssemblyAlgorithmId_1(int x)
    {
        var a = new System.Reflection.AssemblyAlgorithmIdAttribute((uint)x);
        return (int)a.AlgorithmId;
    }

    public static int AssemblyAlgorithmId_alt(int x)
    {
        var a = new System.Reflection.AssemblyAlgorithmIdAttribute((System.Configuration.Assemblies.AssemblyHashAlgorithm)x);
        return (int)a.AlgorithmId;
    }

    public static int AssemblyFlags_1(int x)
    {
        var a = new System.Reflection.AssemblyFlagsAttribute(x);
        return a.AssemblyFlags
            + (int)a.Flags;
    }

    public static int AssemblyFlags_alt(int x)
    {
        var a = new System.Reflection.AssemblyFlagsAttribute((System.Reflection.AssemblyNameFlags)x);
        return a.AssemblyFlags
            + (int)a.Flags;
    }

    public static int AssemblyFlags_uint(int x)
    {
        var a = new System.Reflection.AssemblyFlagsAttribute((uint)x);
        return a.AssemblyFlags
            + (int)a.Flags;
    }

    public static int Obfuscation_0(int x)
    {
        var a = new System.Reflection.ObfuscationAttribute();
        if (x != 1) a.ApplyToMembers = x < 0;
        if (x != 1) a.Exclude = x == 0;
        if (x != 1) a.Feature = "abc";
        if (x != 1) a.StripAfterObfuscation = x == 1;
        return (a.ApplyToMembers ? 1 : 0)
            + (a.Exclude ? 4 : 0)
            + (a.Feature == null ? -1 : a.Feature.Length)
            + (a.StripAfterObfuscation ? 10 : 0);
    }

    public static int UnsafeAccessor_1(int x)
    {
        var a = new System.Runtime.CompilerServices.UnsafeAccessorAttribute((System.Runtime.CompilerServices.UnsafeAccessorKind)x);
        if (x != 1) a.Name = "ab";
        return (int)a.Kind
            + (a.Name == null ? -1 : a.Name.Length);
    }

    public static int StructLayout_1(int x)
    {
        var a = new System.Runtime.InteropServices.StructLayoutAttribute((System.Runtime.InteropServices.LayoutKind)x);
        if (x != 1) a.CharSet = (System.Runtime.InteropServices.CharSet)x;
        if (x != 1) a.Pack = x ^ 1400;
        if (x != 1) a.Size = x ^ 2100;
        return (int)a.Value
            + (int)a.CharSet
            + a.Pack
            + a.Size;
    }

    public static int StructLayout_alt(int x)
    {
        var a = new System.Runtime.InteropServices.StructLayoutAttribute((short)x);
        if (x != 1) a.CharSet = (System.Runtime.InteropServices.CharSet)x;
        if (x != 1) a.Pack = x ^ 1400;
        if (x != 1) a.Size = x ^ 2100;
        return (int)a.Value
            + (int)a.CharSet
            + a.Pack
            + a.Size;
    }

    public static int BestFitMapping_1(int x)
    {
        var a = new System.Runtime.InteropServices.BestFitMappingAttribute(x < 0);
        if (x != 1) a.ThrowOnUnmappableChar = x == 0;
        return (a.BestFitMapping ? 1 : 0)
            + (a.ThrowOnUnmappableChar ? 4 : 0);
    }

    public static int ClassInterface_1(int x)
    {
        var a = new System.Runtime.InteropServices.ClassInterfaceAttribute((System.Runtime.InteropServices.ClassInterfaceType)x);
        return (int)a.Value;
    }

    public static int ClassInterface_alt(int x)
    {
        var a = new System.Runtime.InteropServices.ClassInterfaceAttribute((short)x);
        return (int)a.Value;
    }

    public static int ComCompatibleVersion_4(int x)
    {
        var a = new System.Runtime.InteropServices.ComCompatibleVersionAttribute(x, x ^ 700, x ^ 1400, x ^ 2100);
        return a.MajorVersion
            + a.MinorVersion
            + a.BuildNumber
            + a.RevisionNumber;
    }

    public static int ComEventInterface_2(int x)
    {
        var a = new System.Runtime.InteropServices.ComEventInterfaceAttribute(typeof(int), typeof(string));
        return (a.SourceInterface == typeof(int) ? 17 : 29)
            + (a.EventProvider == typeof(int) ? 17 : 29);
    }

    public static int DefaultCharSet_1(int x)
    {
        var a = new System.Runtime.InteropServices.DefaultCharSetAttribute((System.Runtime.InteropServices.CharSet)x);
        return (int)a.CharSet;
    }

    public static int DefaultDllImportSearchPaths_1(int x)
    {
        var a = new System.Runtime.InteropServices.DefaultDllImportSearchPathsAttribute((System.Runtime.InteropServices.DllImportSearchPath)x);
        return (int)a.Paths;
    }

    public static int DllImport_1(int x)
    {
        var a = new System.Runtime.InteropServices.DllImportAttribute("a");
        if (x != 1) a.BestFitMapping = x == 0;
        if (x != 1) a.CallingConvention = (System.Runtime.InteropServices.CallingConvention)x;
        if (x != 1) a.CharSet = (System.Runtime.InteropServices.CharSet)x;
        if (x != 1) a.EntryPoint = "abcdx";
        if (x != 1) a.ExactSpelling = x == 0;
        if (x != 1) a.PreserveSig = x > 0;
        if (x != 1) a.SetLastError = x == 1;
        if (x != 1) a.ThrowOnUnmappableChar = x < 0;
        return (a.Value == null ? -1 : a.Value.Length)
            + (a.BestFitMapping ? 4 : 0)
            + (int)a.CallingConvention
            + (int)a.CharSet
            + (a.EntryPoint == null ? -1 : a.EntryPoint.Length)
            + (a.ExactSpelling ? 16 : 0)
            + (a.PreserveSig ? 19 : 0)
            + (a.SetLastError ? 22 : 0)
            + (a.ThrowOnUnmappableChar ? 25 : 0);
    }

    public static int InterfaceType_1(int x)
    {
        var a = new System.Runtime.InteropServices.InterfaceTypeAttribute((System.Runtime.InteropServices.ComInterfaceType)x);
        return (int)a.Value;
    }

    public static int InterfaceType_alt(int x)
    {
        var a = new System.Runtime.InteropServices.InterfaceTypeAttribute((short)x);
        return (int)a.Value;
    }

    public static int LibraryImport_1(int x)
    {
        var a = new System.Runtime.InteropServices.LibraryImportAttribute("a");
        if (x != 1) a.EntryPoint = "ab";
        if (x != 1) a.SetLastError = x > 0;
        if (x != 1) a.StringMarshalling = (System.Runtime.InteropServices.StringMarshalling)x;
        return (a.LibraryName == null ? -1 : a.LibraryName.Length)
            + (a.EntryPoint == null ? -1 : a.EntryPoint.Length)
            + (a.SetLastError ? 7 : 0)
            + (int)a.StringMarshalling;
    }

    public static int ManagedToNativeComInteropStub_2(int x)
    {
        var a = new System.Runtime.InteropServices.ManagedToNativeComInteropStubAttribute(typeof(int), "ab");
        return (a.ClassType == typeof(int) ? 17 : 29)
            + (a.MethodName == null ? -1 : a.MethodName.Length);
    }

    public static int MarshalAs_1(int x)
    {
        var a = new System.Runtime.InteropServices.MarshalAsAttribute((System.Runtime.InteropServices.UnmanagedType)x);
        if (x != 1) a.ArraySubType = (System.Runtime.InteropServices.UnmanagedType)x;
        if (x != 1) a.IidParameterIndex = x ^ 1400;
        if (x != 1) a.MarshalCookie = "abcd";
        if (x != 1) a.MarshalType = "abcdx";
        if (x != 1) a.SafeArraySubType = (System.Runtime.InteropServices.VarEnum)x;
        if (x != 1) a.SizeConst = x ^ 4200;
        if (x != 1) a.SizeParamIndex = (short)x;
        return (int)a.Value
            + (int)a.ArraySubType
            + a.IidParameterIndex
            + (a.MarshalCookie == null ? -1 : a.MarshalCookie.Length)
            + (a.MarshalType == null ? -1 : a.MarshalType.Length)
            + (int)a.SafeArraySubType
            + a.SizeConst
            + (int)a.SizeParamIndex;
    }

    public static int MarshalAs_alt(int x)
    {
        var a = new System.Runtime.InteropServices.MarshalAsAttribute((short)x);
        if (x != 1) a.ArraySubType = (System.Runtime.InteropServices.UnmanagedType)x;
        if (x != 1) a.IidParameterIndex = x ^ 1400;
        if (x != 1) a.MarshalCookie = "abcd";
        if (x != 1) a.MarshalType = "abcdx";
        if (x != 1) a.SafeArraySubType = (System.Runtime.InteropServices.VarEnum)x;
        if (x != 1) a.SizeConst = x ^ 4200;
        if (x != 1) a.SizeParamIndex = (short)x;
        return (int)a.Value
            + (int)a.ArraySubType
            + a.IidParameterIndex
            + (a.MarshalCookie == null ? -1 : a.MarshalCookie.Length)
            + (a.MarshalType == null ? -1 : a.MarshalType.Length)
            + (int)a.SafeArraySubType
            + a.SizeConst
            + (int)a.SizeParamIndex;
    }

    public static int MarshalUsing_0(int x)
    {
        var a = new System.Runtime.InteropServices.Marshalling.MarshalUsingAttribute();
        if (x != 1) a.ConstantElementCount = x ^ 700;
        if (x != 1) a.CountElementName = "abc";
        if (x != 1) a.ElementIndirectionDepth = x ^ 2100;
        return (a.NativeType == typeof(int) ? 17 : 29)
            + a.ConstantElementCount
            + (a.CountElementName == null ? -1 : a.CountElementName.Length)
            + a.ElementIndirectionDepth;
    }

    public static int MarshalUsing_1(int x)
    {
        var a = new System.Runtime.InteropServices.Marshalling.MarshalUsingAttribute(typeof(int));
        if (x != 1) a.ConstantElementCount = x ^ 700;
        if (x != 1) a.CountElementName = "abc";
        if (x != 1) a.ElementIndirectionDepth = x ^ 2100;
        return (a.NativeType == typeof(int) ? 17 : 29)
            + a.ConstantElementCount
            + (a.CountElementName == null ? -1 : a.CountElementName.Length)
            + a.ElementIndirectionDepth;
    }

    public static int TypeLibFunc_1(int x)
    {
        var a = new System.Runtime.InteropServices.TypeLibFuncAttribute((System.Runtime.InteropServices.TypeLibFuncFlags)x);
        return (int)a.Value;
    }

    public static int TypeLibFunc_alt(int x)
    {
        var a = new System.Runtime.InteropServices.TypeLibFuncAttribute((short)x);
        return (int)a.Value;
    }

    public static int TypeLibType_1(int x)
    {
        var a = new System.Runtime.InteropServices.TypeLibTypeAttribute((System.Runtime.InteropServices.TypeLibTypeFlags)x);
        return (int)a.Value;
    }

    public static int TypeLibType_alt(int x)
    {
        var a = new System.Runtime.InteropServices.TypeLibTypeAttribute((short)x);
        return (int)a.Value;
    }

    public static int TypeLibVar_1(int x)
    {
        var a = new System.Runtime.InteropServices.TypeLibVarAttribute((System.Runtime.InteropServices.TypeLibVarFlags)x);
        return (int)a.Value;
    }

    public static int TypeLibVar_alt(int x)
    {
        var a = new System.Runtime.InteropServices.TypeLibVarAttribute((short)x);
        return (int)a.Value;
    }

    public static int UnmanagedFunctionPointer_1(int x)
    {
        var a = new System.Runtime.InteropServices.UnmanagedFunctionPointerAttribute((System.Runtime.InteropServices.CallingConvention)x);
        if (x != 1) a.BestFitMapping = x == 0;
        if (x != 1) a.CharSet = (System.Runtime.InteropServices.CharSet)x;
        if (x != 1) a.SetLastError = x == 1;
        if (x != 1) a.ThrowOnUnmappableChar = x < 0;
        return (int)a.CallingConvention
            + (a.BestFitMapping ? 4 : 0)
            + (int)a.CharSet
            + (a.SetLastError ? 10 : 0)
            + (a.ThrowOnUnmappableChar ? 13 : 0);
    }

    public static int ComClass_0(int x)
    {
        var a = new Microsoft.VisualBasic.ComClassAttribute();
        if (x != 1) a.InterfaceShadows = x == 1;
        return (a.ClassID == null ? -1 : a.ClassID.Length)
            + (a.InterfaceID == null ? -1 : a.InterfaceID.Length)
            + (a.EventID == null ? -1 : a.EventID.Length)
            + (a.InterfaceShadows ? 10 : 0);
    }

    public static int ComClass_1(int x)
    {
        var a = new Microsoft.VisualBasic.ComClassAttribute("a");
        if (x != 1) a.InterfaceShadows = x == 1;
        return (a.ClassID == null ? -1 : a.ClassID.Length)
            + (a.InterfaceID == null ? -1 : a.InterfaceID.Length)
            + (a.EventID == null ? -1 : a.EventID.Length)
            + (a.InterfaceShadows ? 10 : 0);
    }

    public static int ComClass_2(int x)
    {
        var a = new Microsoft.VisualBasic.ComClassAttribute("a", "ab");
        if (x != 1) a.InterfaceShadows = x == 1;
        return (a.ClassID == null ? -1 : a.ClassID.Length)
            + (a.InterfaceID == null ? -1 : a.InterfaceID.Length)
            + (a.EventID == null ? -1 : a.EventID.Length)
            + (a.InterfaceShadows ? 10 : 0);
    }

    public static int ComClass_3(int x)
    {
        var a = new Microsoft.VisualBasic.ComClassAttribute("a", "ab", "abc");
        if (x != 1) a.InterfaceShadows = x == 1;
        return (a.ClassID == null ? -1 : a.ClassID.Length)
            + (a.InterfaceID == null ? -1 : a.InterfaceID.Length)
            + (a.EventID == null ? -1 : a.EventID.Length)
            + (a.InterfaceShadows ? 10 : 0);
    }

    public static int DataObjectField_1(int x)
    {
        var a = new System.ComponentModel.DataObjectFieldAttribute(x < 0);
        return (a.PrimaryKey ? 1 : 0)
            + (a.IsIdentity ? 4 : 0)
            + (a.IsNullable ? 7 : 0)
            + a.Length;
    }

    public static int DataObjectField_2(int x)
    {
        var a = new System.ComponentModel.DataObjectFieldAttribute(x < 0, x == 0);
        return (a.PrimaryKey ? 1 : 0)
            + (a.IsIdentity ? 4 : 0)
            + (a.IsNullable ? 7 : 0)
            + a.Length;
    }

    public static int DataObjectField_3(int x)
    {
        var a = new System.ComponentModel.DataObjectFieldAttribute(x < 0, x == 0, x > 0);
        return (a.PrimaryKey ? 1 : 0)
            + (a.IsIdentity ? 4 : 0)
            + (a.IsNullable ? 7 : 0)
            + a.Length;
    }

    public static int DataObjectField_4(int x)
    {
        var a = new System.ComponentModel.DataObjectFieldAttribute(x < 0, x == 0, x > 0, x ^ 2100);
        return (a.PrimaryKey ? 1 : 0)
            + (a.IsIdentity ? 4 : 0)
            + (a.IsNullable ? 7 : 0)
            + a.Length;
    }

    public static int DataObjectMethod_1(int x)
    {
        var a = new System.ComponentModel.DataObjectMethodAttribute((System.ComponentModel.DataObjectMethodType)x);
        return (int)a.MethodType
            + (a.IsDefault ? 4 : 0);
    }

    public static int DataObjectMethod_2(int x)
    {
        var a = new System.ComponentModel.DataObjectMethodAttribute((System.ComponentModel.DataObjectMethodType)x, x == 0);
        return (int)a.MethodType
            + (a.IsDefault ? 4 : 0);
    }

    public static int LookupBindingProperties_0(int x)
    {
        var a = new System.ComponentModel.LookupBindingPropertiesAttribute();
        return (a.DataSource == null ? -1 : a.DataSource.Length)
            + (a.DisplayMember == null ? -1 : a.DisplayMember.Length)
            + (a.ValueMember == null ? -1 : a.ValueMember.Length)
            + (a.LookupMember == null ? -1 : a.LookupMember.Length);
    }

    public static int LookupBindingProperties_4(int x)
    {
        var a = new System.ComponentModel.LookupBindingPropertiesAttribute("a", "ab", "abc", "abcd");
        return (a.DataSource == null ? -1 : a.DataSource.Length)
            + (a.DisplayMember == null ? -1 : a.DisplayMember.Length)
            + (a.ValueMember == null ? -1 : a.ValueMember.Length)
            + (a.LookupMember == null ? -1 : a.LookupMember.Length);
    }

    public static int DesignerSerializationVisibility_1(int x)
    {
        var a = new System.ComponentModel.DesignerSerializationVisibilityAttribute((System.ComponentModel.DesignerSerializationVisibility)x);
        return (int)a.Visibility;
    }

    public static int RefreshProperties_1(int x)
    {
        var a = new System.ComponentModel.RefreshPropertiesAttribute((System.ComponentModel.RefreshProperties)x);
        return (int)a.RefreshProperties;
    }

    public static int Inheritance_0(int x)
    {
        var a = new System.ComponentModel.InheritanceAttribute();
        return (int)a.InheritanceLevel;
    }

    public static int Inheritance_1(int x)
    {
        var a = new System.ComponentModel.InheritanceAttribute((System.ComponentModel.InheritanceLevel)x);
        return (int)a.InheritanceLevel;
    }

    public static int EditorBrowsable_0(int x)
    {
        var a = new System.ComponentModel.EditorBrowsableAttribute();
        return (int)a.State;
    }

    public static int EditorBrowsable_1(int x)
    {
        var a = new System.ComponentModel.EditorBrowsableAttribute((System.ComponentModel.EditorBrowsableState)x);
        return (int)a.State;
    }

    public static int DesignerSerializer_2(int x)
    {
        var a = new System.ComponentModel.Design.Serialization.DesignerSerializerAttribute("a", "ab");
        return (a.SerializerTypeName == null ? -1 : a.SerializerTypeName.Length)
            + (a.SerializerBaseTypeName == null ? -1 : a.SerializerBaseTypeName.Length);
    }

    public static int RootDesignerSerializer_3(int x)
    {
        var a = new System.ComponentModel.Design.Serialization.RootDesignerSerializerAttribute("a", "ab", x > 0);
        return (a.SerializerTypeName == null ? -1 : a.SerializerTypeName.Length)
            + (a.SerializerBaseTypeName == null ? -1 : a.SerializerBaseTypeName.Length)
            + (a.Reloadable ? 7 : 0);
    }

    public static int Association_3(int x)
    {
        var a = new System.ComponentModel.DataAnnotations.AssociationAttribute("a", "ab", "abc");
        if (x != 1) a.IsForeignKey = x == 1;
        return (a.Name == null ? -1 : a.Name.Length)
            + (a.ThisKey == null ? -1 : a.ThisKey.Length)
            + (a.OtherKey == null ? -1 : a.OtherKey.Length)
            + (a.IsForeignKey ? 10 : 0);
    }

    public static int Display_0(int x)
    {
        var a = new System.ComponentModel.DataAnnotations.DisplayAttribute();
        if (x != 1) a.Description = "a";
        if (x != 1) a.GroupName = "ab";
        if (x != 1) a.Name = "abc";
        if (x != 1) a.Prompt = "abcd";
        if (x != 1) a.ShortName = "abcdx";
        a.Order = x ^ 3500;
        a.AutoGenerateField = x > 0;
        a.AutoGenerateFilter = x == 1;
        return (a.Description == null ? -1 : a.Description.Length)
            + (a.GroupName == null ? -1 : a.GroupName.Length)
            + (a.Name == null ? -1 : a.Name.Length)
            + (a.Prompt == null ? -1 : a.Prompt.Length)
            + (a.ShortName == null ? -1 : a.ShortName.Length)
            + a.Order
            + (a.AutoGenerateField ? 19 : 0)
            + (a.AutoGenerateFilter ? 22 : 0);
    }

    public static int DisplayColumn_1(int x)
    {
        var a = new System.ComponentModel.DataAnnotations.DisplayColumnAttribute("a");
        return (a.DisplayColumn == null ? -1 : a.DisplayColumn.Length)
            + (a.SortColumn == null ? -1 : a.SortColumn.Length)
            + (a.SortDescending ? 7 : 0);
    }

    public static int DisplayColumn_2(int x)
    {
        var a = new System.ComponentModel.DataAnnotations.DisplayColumnAttribute("a", "ab");
        return (a.DisplayColumn == null ? -1 : a.DisplayColumn.Length)
            + (a.SortColumn == null ? -1 : a.SortColumn.Length)
            + (a.SortDescending ? 7 : 0);
    }

    public static int DisplayColumn_3(int x)
    {
        var a = new System.ComponentModel.DataAnnotations.DisplayColumnAttribute("a", "ab", x > 0);
        return (a.DisplayColumn == null ? -1 : a.DisplayColumn.Length)
            + (a.SortColumn == null ? -1 : a.SortColumn.Length)
            + (a.SortDescending ? 7 : 0);
    }

    public static int DisplayFormat_0(int x)
    {
        var a = new System.ComponentModel.DataAnnotations.DisplayFormatAttribute();
        if (x != 1) a.ApplyFormatInEditMode = x < 0;
        if (x != 1) a.ConvertEmptyStringToNull = x == 0;
        if (x != 1) a.DataFormatString = "abc";
        if (x != 1) a.HtmlEncode = x == 1;
        if (x != 1) a.NullDisplayText = "abcdx";
        return (a.ApplyFormatInEditMode ? 1 : 0)
            + (a.ConvertEmptyStringToNull ? 4 : 0)
            + (a.DataFormatString == null ? -1 : a.DataFormatString.Length)
            + (a.HtmlEncode ? 10 : 0)
            + (a.NullDisplayText == null ? -1 : a.NullDisplayText.Length);
    }

    public static int Compare_1(int x)
    {
        var a = new System.ComponentModel.DataAnnotations.CompareAttribute("a");
        return (a.OtherProperty == null ? -1 : a.OtherProperty.Length)
            + (a.OtherPropertyDisplayName == null ? -1 : a.OtherPropertyDisplayName.Length)
            + (a.RequiresValidationContext ? 7 : 0);
    }

    public static int CustomValidation_2(int x)
    {
        var a = new System.ComponentModel.DataAnnotations.CustomValidationAttribute(typeof(int), "ab");
        return (a.ValidatorType == typeof(int) ? 17 : 29)
            + (a.Method == null ? -1 : a.Method.Length);
    }

    public static int EnumDataType_1(int x)
    {
        var a = new System.ComponentModel.DataAnnotations.EnumDataTypeAttribute(typeof(int));
        return (a.EnumType == typeof(int) ? 17 : 29);
    }

    public static int RegularExpression_1(int x)
    {
        var a = new System.ComponentModel.DataAnnotations.RegularExpressionAttribute("a");
        if (x != 1) a.MatchTimeoutInMilliseconds = x ^ 700;
        return (a.Pattern == null ? -1 : a.Pattern.Length)
            + a.MatchTimeoutInMilliseconds;
    }

    public static int ReliabilityContract_2(int x)
    {
        var a = new System.Runtime.ConstrainedExecution.ReliabilityContractAttribute((System.Runtime.ConstrainedExecution.Consistency)x, (System.Runtime.ConstrainedExecution.Cer)x);
        return (int)a.ConsistencyGuarantee
            + (int)a.Cer;
    }

    public static int MyGroupCollection_4(int x)
    {
        var a = new Microsoft.VisualBasic.MyGroupCollectionAttribute("a", "ab", "abc", "abcd");
        return (a.MyGroupName == null ? -1 : a.MyGroupName.Length)
            + (a.CreateMethod == null ? -1 : a.CreateMethod.Length)
            + (a.DisposeMethod == null ? -1 : a.DisposeMethod.Length)
            + (a.DefaultInstanceAlias == null ? -1 : a.DefaultInstanceAlias.Length);
    }
}
