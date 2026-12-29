#pragma warning disable CS0618, SYSLIB0003, SYSLIB0004, SYSLIB0050, CA1416

public static class Attributes24Cases
{
    public static int ParamArrayCase(int x)
    {
        new System.ParamArrayAttribute();
        return x;
    }

    public static int InCase(int x)
    {
        new System.Runtime.InteropServices.InAttribute();
        return x;
    }

    public static int ContiguousCollectionMarshallerCase(int x)
    {
        new System.Runtime.InteropServices.Marshalling.ContiguousCollectionMarshallerAttribute();
        return x;
    }

    public static int OutCase(int x)
    {
        new System.Runtime.InteropServices.OutAttribute();
        return x;
    }

    public static int SuppressGCTransitionCase(int x)
    {
        new System.Runtime.InteropServices.SuppressGCTransitionAttribute();
        return x;
    }

    public static int AllowReversePInvokeCallsCase(int x)
    {
        new System.Runtime.InteropServices.AllowReversePInvokeCallsAttribute();
        return x;
    }

    public static int ComConversionLossCase(int x)
    {
        new System.Runtime.InteropServices.ComConversionLossAttribute();
        return x;
    }

    public static int ComImportCase(int x)
    {
        new System.Runtime.InteropServices.ComImportAttribute();
        return x;
    }

    public static int ComRegisterFunctionCase(int x)
    {
        new System.Runtime.InteropServices.ComRegisterFunctionAttribute();
        return x;
    }

    public static int ComUnregisterFunctionCase(int x)
    {
        new System.Runtime.InteropServices.ComUnregisterFunctionAttribute();
        return x;
    }

    public static int DynamicInterfaceCastableImplementationCase(int x)
    {
        new System.Runtime.InteropServices.DynamicInterfaceCastableImplementationAttribute();
        return x;
    }

    public static int GeneratedComClassCase(int x)
    {
        new System.Runtime.InteropServices.Marshalling.GeneratedComClassAttribute();
        return x;
    }

    public static int ObjectiveCTrackedTypeCase(int x)
    {
        new System.Runtime.InteropServices.ObjectiveC.ObjectiveCTrackedTypeAttribute();
        return x;
    }

    public static int OptionalCase(int x)
    {
        new System.Runtime.InteropServices.OptionalAttribute();
        return x;
    }

    public static int PreserveSigCase(int x)
    {
        new System.Runtime.InteropServices.PreserveSigAttribute();
        return x;
    }

    public static int WasmImportLinkageCase(int x)
    {
        new System.Runtime.InteropServices.WasmImportLinkageAttribute();
        return x;
    }

    public static int MTAThreadCase(int x)
    {
        new System.MTAThreadAttribute();
        return x;
    }

    public static int STAThreadCase(int x)
    {
        new System.STAThreadAttribute();
        return x;
    }

    public static int HasCopySemanticsCase(int x)
    {
        new System.Runtime.CompilerServices.HasCopySemanticsAttribute();
        return x;
    }

    public static int NativeCppClassCase(int x)
    {
        new System.Runtime.CompilerServices.NativeCppClassAttribute();
        return x;
    }

    public static int ScopelessEnumCase(int x)
    {
        new System.Runtime.CompilerServices.ScopelessEnumAttribute();
        return x;
    }

    public static int CreateNewOnMetadataUpdateCase(int x)
    {
        new System.Runtime.CompilerServices.CreateNewOnMetadataUpdateAttribute();
        return x;
    }

    public static int MetadataUpdateDeletedCase(int x)
    {
        new System.Runtime.CompilerServices.MetadataUpdateDeletedAttribute();
        return x;
    }

    public static int ConcurrencyCheckCase(int x)
    {
        new System.ComponentModel.DataAnnotations.ConcurrencyCheckAttribute();
        return x;
    }

    public static int KeyCase(int x)
    {
        new System.ComponentModel.DataAnnotations.KeyAttribute();
        return x;
    }

    public static int TimestampCase(int x)
    {
        new System.ComponentModel.DataAnnotations.TimestampAttribute();
        return x;
    }

    public static int PrePrepareMethodCase(int x)
    {
        new System.Runtime.ConstrainedExecution.PrePrepareMethodAttribute();
        return x;
    }

    public static int DesignerGeneratedCase(int x)
    {
        new Microsoft.VisualBasic.CompilerServices.DesignerGeneratedAttribute();
        return x;
    }

    public static int OptionCompareCase(int x)
    {
        new Microsoft.VisualBasic.CompilerServices.OptionCompareAttribute();
        return x;
    }

    public static int OptionTextCase(int x)
    {
        new Microsoft.VisualBasic.CompilerServices.OptionTextAttribute();
        return x;
    }

    public static int StandardModuleCase(int x)
    {
        new Microsoft.VisualBasic.CompilerServices.StandardModuleAttribute();
        return x;
    }

    public static int HideModuleNameCase(int x)
    {
        new Microsoft.VisualBasic.HideModuleNameAttribute();
        return x;
    }

    public static int AssemblyKeyFileCase(int x)
    {
        var a = new System.Reflection.AssemblyKeyFileAttribute(x < 0 ? null : "item");
        return a.KeyFile == null ? 1 : a.KeyFile.Length;
    }

    public static int AssemblyKeyNameCase(int x)
    {
        var a = new System.Reflection.AssemblyKeyNameAttribute(x < 0 ? null : "item");
        return a.KeyName == null ? 1 : a.KeyName.Length;
    }

    public static int DefaultMemberCase(int x)
    {
        var a = new System.Reflection.DefaultMemberAttribute(x < 0 ? null : "item");
        return a.MemberName == null ? 1 : a.MemberName.Length;
    }

    public static int ComAliasNameCase(int x)
    {
        var a = new System.Runtime.InteropServices.ComAliasNameAttribute(x < 0 ? null : "item");
        return a.Value == null ? 1 : a.Value.Length;
    }

    public static int ComSourceInterfacesCase(int x)
    {
        var a = new System.Runtime.InteropServices.ComSourceInterfacesAttribute(x < 0 ? null : "item");
        return a.Value == null ? 1 : a.Value.Length;
    }

    public static int DllImportCase(int x)
    {
        var a = new System.Runtime.InteropServices.DllImportAttribute(x < 0 ? null : "item");
        return a.Value == null ? 1 : a.Value.Length;
    }

    public static int GuidCase(int x)
    {
        var a = new System.Runtime.InteropServices.GuidAttribute(x < 0 ? null : "item");
        return a.Value == null ? 1 : a.Value.Length;
    }

    public static int ImportedFromTypeLibCase(int x)
    {
        var a = new System.Runtime.InteropServices.ImportedFromTypeLibAttribute(x < 0 ? null : "item");
        return a.Value == null ? 1 : a.Value.Length;
    }

    public static int ProgIdCase(int x)
    {
        var a = new System.Runtime.InteropServices.ProgIdAttribute(x < 0 ? null : "item");
        return a.Value == null ? 1 : a.Value.Length;
    }

    public static int DefaultPropertyCase(int x)
    {
        var a = new System.ComponentModel.DefaultPropertyAttribute(x < 0 ? null : "item");
        return a.Name == null ? 1 : a.Name.Length;
    }

    public static int DescriptionCase(int x)
    {
        var a = new System.ComponentModel.DescriptionAttribute(x < 0 ? null : "item");
        return a.Description == null ? 1 : a.Description.Length;
    }

    public static int DisplayNameCase(int x)
    {
        var a = new System.ComponentModel.DisplayNameAttribute(x < 0 ? null : "item");
        return a.DisplayName == null ? 1 : a.DisplayName.Length;
    }

    public static int DesignerCategoryCase(int x)
    {
        var a = new System.ComponentModel.DesignerCategoryAttribute(x < 0 ? null : "item");
        return a.Category == null ? 1 : a.Category.Length;
    }

    public static int AssemblyTargetedPatchBandCase(int x)
    {
        var a = new System.Runtime.AssemblyTargetedPatchBandAttribute(x < 0 ? null : "item");
        return a.TargetedPatchBand == null ? 1 : a.TargetedPatchBand.Length;
    }

    public static int TargetedPatchingOptOutCase(int x)
    {
        var a = new System.Runtime.TargetedPatchingOptOutAttribute(x < 0 ? null : "item");
        return a.Reason == null ? 1 : a.Reason.Length;
    }

    public static int DefaultSerializationProviderCase(int x)
    {
        try { return new System.ComponentModel.Design.Serialization.DefaultSerializationProviderAttribute(x < 0 ? (string)null : "item").ProviderTypeName.Length; }
        catch (System.ArgumentNullException) { return 11; }
    }

    public static int CLSCompliantCase(int x)
    {
        return new System.CLSCompliantAttribute(x < 0).IsCompliant ? 5 : 7;
    }

    public static int ComVisibleCase(int x)
    {
        return new System.Runtime.InteropServices.ComVisibleAttribute(x < 0).Value ? 5 : 7;
    }

    public static int AutomationProxyCase(int x)
    {
        return new System.Runtime.InteropServices.AutomationProxyAttribute(x < 0).Value ? 5 : 7;
    }

    public static int BestFitMappingCase(int x)
    {
        return new System.Runtime.InteropServices.BestFitMappingAttribute(x < 0).BestFitMapping ? 5 : 7;
    }

    public static int BindableCase(int x)
    {
        return new System.ComponentModel.BindableAttribute(x < 0).Bindable ? 5 : 7;
    }

    public static int ListBindableCase(int x)
    {
        return new System.ComponentModel.ListBindableAttribute(x < 0).ListBindable ? 5 : 7;
    }

    public static int BrowsableCase(int x)
    {
        return new System.ComponentModel.BrowsableAttribute(x < 0).Browsable ? 5 : 7;
    }

    public static int DesignOnlyCase(int x)
    {
        return new System.ComponentModel.DesignOnlyAttribute(x < 0).IsDesignOnly ? 5 : 7;
    }

    public static int ImmutableObjectCase(int x)
    {
        return new System.ComponentModel.ImmutableObjectAttribute(x < 0).Immutable ? 5 : 7;
    }

    public static int LocalizableCase(int x)
    {
        return new System.ComponentModel.LocalizableAttribute(x < 0).IsLocalizable ? 5 : 7;
    }

    public static int MergablePropertyCase(int x)
    {
        return new System.ComponentModel.MergablePropertyAttribute(x < 0).AllowMerge ? 5 : 7;
    }

    public static int NotifyParentPropertyCase(int x)
    {
        return new System.ComponentModel.NotifyParentPropertyAttribute(x < 0).NotifyParent ? 5 : 7;
    }

    public static int ReadOnlyCase(int x)
    {
        return new System.ComponentModel.ReadOnlyAttribute(x < 0).IsReadOnly ? 5 : 7;
    }

    public static int RecommendedAsConfigurableCase(int x)
    {
        return new System.ComponentModel.RecommendedAsConfigurableAttribute(x < 0).RecommendedAsConfigurable ? 5 : 7;
    }

    public static int RunInstallerCase(int x)
    {
        return new System.ComponentModel.RunInstallerAttribute(x < 0).RunInstaller ? 5 : 7;
    }

    public static int SettingsBindableCase(int x)
    {
        return new System.ComponentModel.SettingsBindableAttribute(x < 0).Bindable ? 5 : 7;
    }

    public static int ScaffoldColumnCase(int x)
    {
        return new System.ComponentModel.DataAnnotations.ScaffoldColumnAttribute(x < 0).Scaffold ? 5 : 7;
    }

    public static int DesignTimeVisibleCase(int x)
    {
        if (x == 1) return new System.ComponentModel.DesignTimeVisibleAttribute().Visible ? 2 : 3;
        return new System.ComponentModel.DesignTimeVisibleAttribute(x < 0).Visible ? 5 : 7;
    }

    public static int PasswordPropertyTextCase(int x)
    {
        if (x == 1) return new System.ComponentModel.PasswordPropertyTextAttribute().Password ? 2 : 3;
        return new System.ComponentModel.PasswordPropertyTextAttribute(x < 0).Password ? 5 : 7;
    }

    public static int ParenthesizePropertyNameCase(int x)
    {
        if (x == 1) return new System.ComponentModel.ParenthesizePropertyNameAttribute().NeedParenthesis ? 2 : 3;
        return new System.ComponentModel.ParenthesizePropertyNameAttribute(x < 0).NeedParenthesis ? 5 : 7;
    }

    public static int DataObjectCase(int x)
    {
        if (x == 1) return new System.ComponentModel.DataObjectAttribute().IsDataObject ? 2 : 3;
        return new System.ComponentModel.DataObjectAttribute(x < 0).IsDataObject ? 5 : 7;
    }

    public static int DefaultBindingPropertyCase(int x)
    {
        if (x == 1) return new System.ComponentModel.DefaultBindingPropertyAttribute().Name == null ? 2 : 3;
        var a = new System.ComponentModel.DefaultBindingPropertyAttribute(x < 0 ? null : "item");
        return a.Name == null ? 1 : a.Name.Length;
    }

    public static int FieldOffsetCase(int x)
    {
        return new System.Runtime.InteropServices.FieldOffsetAttribute(x).Value;
    }

    public static int DispIdCase(int x)
    {
        return new System.Runtime.InteropServices.DispIdAttribute(x).Value;
    }

    public static int LCIDConversionCase(int x)
    {
        return new System.Runtime.InteropServices.LCIDConversionAttribute(x).Value;
    }

    public static int MinLengthCase(int x)
    {
        return new System.ComponentModel.DataAnnotations.MinLengthAttribute(x).Length;
    }

    public static int MaxLengthCase(int x)
    {
        return new System.ComponentModel.DataAnnotations.MaxLengthAttribute(x).Length ^ new System.ComponentModel.DataAnnotations.MaxLengthAttribute().Length;
    }

    public static int MetadataUpdateHandlerCase(int x)
    {
        return new System.Reflection.Metadata.MetadataUpdateHandlerAttribute(typeof(int)).HandlerType == typeof(int) ? x : 42;
    }

    public static int NativeMarshallingCase(int x)
    {
        return new System.Runtime.InteropServices.Marshalling.NativeMarshallingAttribute(typeof(int)).NativeType == typeof(int) ? x : 42;
    }

    public static int CoClassCase(int x)
    {
        return new System.Runtime.InteropServices.CoClassAttribute(typeof(int)).CoClass == typeof(int) ? x : 42;
    }

    public static int ComDefaultInterfaceCase(int x)
    {
        return new System.Runtime.InteropServices.ComDefaultInterfaceAttribute(typeof(int)).Value == typeof(int) ? x : 42;
    }

    public static int MetadataUpdateOriginalTypeCase(int x)
    {
        return new System.Runtime.CompilerServices.MetadataUpdateOriginalTypeAttribute(typeof(int)).OriginalType == typeof(int) ? x : 42;
    }

    public static int MetadataTypeCase(int x)
    {
        return new System.ComponentModel.DataAnnotations.MetadataTypeAttribute(typeof(int)).MetadataClassType == typeof(int) ? x : 42;
    }

    public static int AssemblySignatureKeyCase(int x)
    {
        var a = new System.Reflection.AssemblySignatureKeyAttribute("tag", x < 0 ? "b" : "bb");
        return a.PublicKey.Length * 10 + a.Countersignature.Length;
    }

    public static int GeneratedCodeCase(int x)
    {
        var a = new System.CodeDom.Compiler.GeneratedCodeAttribute("tag", x < 0 ? "b" : "bb");
        return a.Tool.Length * 10 + a.Version.Length;
    }

    public static int ProvidePropertyCase(int x)
    {
        var a = new System.ComponentModel.ProvidePropertyAttribute("tag", x < 0 ? "b" : "bb");
        return a.PropertyName.Length * 10 + a.ReceiverTypeName.Length;
    }

    public static int TypeIdentifierCase(int x)
    {
        if (x == 0) return new System.Runtime.InteropServices.TypeIdentifierAttribute().Scope == null ? 1 : 0;
        var a = new System.Runtime.InteropServices.TypeIdentifierAttribute("tag", x < 0 ? "b" : "bb");
        return a.Scope.Length * 10 + a.Identifier.Length;
    }

    public static int UIHintCase(int x)
    {
        if (x == 1) return new System.ComponentModel.DataAnnotations.UIHintAttribute("a").PresentationLayer == null ? 2 : 0;
        var a = new System.ComponentModel.DataAnnotations.UIHintAttribute("tag", x < 0 ? "b" : "bb");
        return a.UIHint.Length * 10 + a.PresentationLayer.Length;
    }

    public static int FilterUIHintCase(int x)
    {
        if (x == 1) return new System.ComponentModel.DataAnnotations.FilterUIHintAttribute("a").PresentationLayer == null ? 2 : 0;
        var a = new System.ComponentModel.DataAnnotations.FilterUIHintAttribute("tag", x < 0 ? "b" : "bb");
        return a.FilterUIHint.Length * 10 + a.PresentationLayer.Length;
    }

    public static int ComplexBindingPropertiesCase(int x)
    {
        if (x == 1) return new System.ComponentModel.ComplexBindingPropertiesAttribute("a").DataMember == null ? 2 : 0;
        if (x == 0) return new System.ComponentModel.ComplexBindingPropertiesAttribute().DataSource == null ? 1 : 0;
        var a = new System.ComponentModel.ComplexBindingPropertiesAttribute("tag", x < 0 ? "b" : "bb");
        return a.DataSource.Length * 10 + a.DataMember.Length;
    }

    public static int PrimaryInteropAssemblyCase(int x)
    {
        var a = new System.Runtime.InteropServices.PrimaryInteropAssemblyAttribute(x, 900);
        return a.MajorVersion ^ a.MinorVersion;
    }

    public static int TypeLibVersionCase(int x)
    {
        var a = new System.Runtime.InteropServices.TypeLibVersionAttribute(x, 900);
        return a.MajorVersion ^ a.MinorVersion;
    }

    public static int LengthCase(int x)
    {
        var a = new System.ComponentModel.DataAnnotations.LengthAttribute(x, 900);
        return a.MinimumLength ^ a.MaximumLength;
    }

    public static int StringLengthCase(int x)
    {
        var a = new System.ComponentModel.DataAnnotations.StringLengthAttribute(x);
        var b = new System.ComponentModel.DataAnnotations.StringLengthAttribute(1);
        a.MinimumLength = x ^ 1024;
        return a.MaximumLength + a.MinimumLength + b.MinimumLength;
    }

    public static int EditableCase(int x)
    {
        var a = new System.ComponentModel.DataAnnotations.EditableAttribute(x < 0);
        int initial = a.AllowInitialValue ? 1 : 0;
        a.AllowInitialValue = x == 1;
        return initial + (a.AllowInitialValue ? 4 : 0) + (a.AllowEdit ? 8 : 0);
    }

    public static int ObsoleteCase(int x)
    {
        var a = new System.ObsoleteAttribute("item", x < 0);
        var b = new System.ObsoleteAttribute("b");
        a.DiagnosticId = x == 0 ? null : "code";
        a.UrlFormat = "url";
        return (a.IsError ? 1 : 0) + a.Message.Length + (a.DiagnosticId == null ? 2 : 0)
            + a.UrlFormat.Length + (b.IsError ? 4 : 0) + (new System.ObsoleteAttribute().Message == null ? 16 : 0);
    }

    public static int ObfuscateAssemblyCase(int x)
    {
        var a = new System.Reflection.ObfuscateAssemblyAttribute(x < 0);
        int initial = a.StripAfterObfuscation ? 1 : 0;
        a.StripAfterObfuscation = x == 1;
        return initial + (a.StripAfterObfuscation ? 4 : 0) + (a.AssemblyIsPrivate ? 8 : 0);
    }

    public static int RequiredCase(int x)
    {
        var a = new System.ComponentModel.DataAnnotations.RequiredAttribute();
        if (x < 0) a.AllowEmptyStrings = true;
        return a.AllowEmptyStrings ? 1 : 0;
    }
}
