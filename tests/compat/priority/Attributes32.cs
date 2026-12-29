#nullable disable
#pragma warning disable CS0618 // Verify the legacy component model descriptors.
using System;
using System.ComponentModel;
using System.ComponentModel.Design;
using System.Windows.Markup;

public static class Attributes32Cases
{
    private static int Hash(string value)
    {
        if (value == null) return -1;
        int hash = 17;
        for (int i = 0; i < value.Length; i++) hash = hash * 31 + value[i];
        return hash;
    }

    public static int Bindable(int x)
    {
        var yes = BindableAttribute.Yes;
        var no = BindableAttribute.No;
        var selected = x < 0 ? yes : no;
        GC.Collect();
        return x ^ ((yes.Bindable ? 1 : 0) | (no.Bindable ? 2 : 0)
            | (yes == BindableAttribute.Yes ? 4 : 0) | (no == BindableAttribute.No ? 8 : 0)
            | (selected.Bindable ? 16 : 0)
            | (selected == BindableAttribute.Default ? 32 : 0) | (BindableAttribute.Default.Bindable ? 64 : 0));
    }

    public static int Browsable(int x)
    {
        var yes = BrowsableAttribute.Yes;
        var no = BrowsableAttribute.No;
        var selected = x < 0 ? yes : no;
        GC.Collect();
        return x ^ ((yes.Browsable ? 1 : 0) | (no.Browsable ? 2 : 0)
            | (yes == BrowsableAttribute.Yes ? 4 : 0) | (no == BrowsableAttribute.No ? 8 : 0)
            | (selected.Browsable ? 16 : 0)
            | (selected == BrowsableAttribute.Default ? 32 : 0) | (BrowsableAttribute.Default.Browsable ? 64 : 0));
    }

    public static int DesignOnly(int x)
    {
        var yes = DesignOnlyAttribute.Yes;
        var no = DesignOnlyAttribute.No;
        var selected = x < 0 ? yes : no;
        GC.Collect();
        return x ^ ((yes.IsDesignOnly ? 1 : 0) | (no.IsDesignOnly ? 2 : 0)
            | (yes == DesignOnlyAttribute.Yes ? 4 : 0) | (no == DesignOnlyAttribute.No ? 8 : 0)
            | (selected.IsDesignOnly ? 16 : 0)
            | (selected == DesignOnlyAttribute.Default ? 32 : 0) | (DesignOnlyAttribute.Default.IsDesignOnly ? 64 : 0));
    }

    public static int DesignTimeVisible(int x)
    {
        var yes = DesignTimeVisibleAttribute.Yes;
        var no = DesignTimeVisibleAttribute.No;
        var selected = x < 0 ? yes : no;
        GC.Collect();
        return x ^ ((yes.Visible ? 1 : 0) | (no.Visible ? 2 : 0)
            | (yes == DesignTimeVisibleAttribute.Yes ? 4 : 0) | (no == DesignTimeVisibleAttribute.No ? 8 : 0)
            | (selected.Visible ? 16 : 0)
            | (selected == DesignTimeVisibleAttribute.Default ? 32 : 0) | (DesignTimeVisibleAttribute.Default.Visible ? 64 : 0));
    }

    public static int ImmutableObject(int x)
    {
        var yes = ImmutableObjectAttribute.Yes;
        var no = ImmutableObjectAttribute.No;
        var selected = x < 0 ? yes : no;
        GC.Collect();
        return x ^ ((yes.Immutable ? 1 : 0) | (no.Immutable ? 2 : 0)
            | (yes == ImmutableObjectAttribute.Yes ? 4 : 0) | (no == ImmutableObjectAttribute.No ? 8 : 0)
            | (selected.Immutable ? 16 : 0)
            | (selected == ImmutableObjectAttribute.Default ? 32 : 0) | (ImmutableObjectAttribute.Default.Immutable ? 64 : 0));
    }

    public static int ListBindable(int x)
    {
        var yes = ListBindableAttribute.Yes;
        var no = ListBindableAttribute.No;
        var selected = x < 0 ? yes : no;
        GC.Collect();
        return x ^ ((yes.ListBindable ? 1 : 0) | (no.ListBindable ? 2 : 0)
            | (yes == ListBindableAttribute.Yes ? 4 : 0) | (no == ListBindableAttribute.No ? 8 : 0)
            | (selected.ListBindable ? 16 : 0)
            | (selected == ListBindableAttribute.Default ? 32 : 0) | (ListBindableAttribute.Default.ListBindable ? 64 : 0));
    }

    public static int Localizable(int x)
    {
        var yes = LocalizableAttribute.Yes;
        var no = LocalizableAttribute.No;
        var selected = x < 0 ? yes : no;
        GC.Collect();
        return x ^ ((yes.IsLocalizable ? 1 : 0) | (no.IsLocalizable ? 2 : 0)
            | (yes == LocalizableAttribute.Yes ? 4 : 0) | (no == LocalizableAttribute.No ? 8 : 0)
            | (selected.IsLocalizable ? 16 : 0)
            | (selected == LocalizableAttribute.Default ? 32 : 0) | (LocalizableAttribute.Default.IsLocalizable ? 64 : 0));
    }

    public static int MergableProperty(int x)
    {
        var yes = MergablePropertyAttribute.Yes;
        var no = MergablePropertyAttribute.No;
        var selected = x < 0 ? yes : no;
        GC.Collect();
        return x ^ ((yes.AllowMerge ? 1 : 0) | (no.AllowMerge ? 2 : 0)
            | (yes == MergablePropertyAttribute.Yes ? 4 : 0) | (no == MergablePropertyAttribute.No ? 8 : 0)
            | (selected.AllowMerge ? 16 : 0)
            | (selected == MergablePropertyAttribute.Default ? 32 : 0) | (MergablePropertyAttribute.Default.AllowMerge ? 64 : 0));
    }

    public static int NotifyParentProperty(int x)
    {
        var yes = NotifyParentPropertyAttribute.Yes;
        var no = NotifyParentPropertyAttribute.No;
        var selected = x < 0 ? yes : no;
        GC.Collect();
        return x ^ ((yes.NotifyParent ? 1 : 0) | (no.NotifyParent ? 2 : 0)
            | (yes == NotifyParentPropertyAttribute.Yes ? 4 : 0) | (no == NotifyParentPropertyAttribute.No ? 8 : 0)
            | (selected.NotifyParent ? 16 : 0)
            | (selected == NotifyParentPropertyAttribute.Default ? 32 : 0) | (NotifyParentPropertyAttribute.Default.NotifyParent ? 64 : 0));
    }

    public static int PasswordPropertyText(int x)
    {
        var yes = PasswordPropertyTextAttribute.Yes;
        var no = PasswordPropertyTextAttribute.No;
        var selected = x < 0 ? yes : no;
        GC.Collect();
        return x ^ ((yes.Password ? 1 : 0) | (no.Password ? 2 : 0)
            | (yes == PasswordPropertyTextAttribute.Yes ? 4 : 0) | (no == PasswordPropertyTextAttribute.No ? 8 : 0)
            | (selected.Password ? 16 : 0)
            | (selected == PasswordPropertyTextAttribute.Default ? 32 : 0) | (PasswordPropertyTextAttribute.Default.Password ? 64 : 0));
    }

    public static int ReadOnly(int x)
    {
        var yes = ReadOnlyAttribute.Yes;
        var no = ReadOnlyAttribute.No;
        var selected = x < 0 ? yes : no;
        GC.Collect();
        return x ^ ((yes.IsReadOnly ? 1 : 0) | (no.IsReadOnly ? 2 : 0)
            | (yes == ReadOnlyAttribute.Yes ? 4 : 0) | (no == ReadOnlyAttribute.No ? 8 : 0)
            | (selected.IsReadOnly ? 16 : 0)
            | (selected == ReadOnlyAttribute.Default ? 32 : 0) | (ReadOnlyAttribute.Default.IsReadOnly ? 64 : 0));
    }

    public static int RecommendedAsConfigurable(int x)
    {
        var yes = RecommendedAsConfigurableAttribute.Yes;
        var no = RecommendedAsConfigurableAttribute.No;
        var selected = x < 0 ? yes : no;
        GC.Collect();
        return x ^ ((yes.RecommendedAsConfigurable ? 1 : 0) | (no.RecommendedAsConfigurable ? 2 : 0)
            | (yes == RecommendedAsConfigurableAttribute.Yes ? 4 : 0) | (no == RecommendedAsConfigurableAttribute.No ? 8 : 0)
            | (selected.RecommendedAsConfigurable ? 16 : 0)
            | (selected == RecommendedAsConfigurableAttribute.Default ? 32 : 0) | (RecommendedAsConfigurableAttribute.Default.RecommendedAsConfigurable ? 64 : 0));
    }

    public static int RunInstaller(int x)
    {
        var yes = RunInstallerAttribute.Yes;
        var no = RunInstallerAttribute.No;
        var selected = x < 0 ? yes : no;
        GC.Collect();
        return x ^ ((yes.RunInstaller ? 1 : 0) | (no.RunInstaller ? 2 : 0)
            | (yes == RunInstallerAttribute.Yes ? 4 : 0) | (no == RunInstallerAttribute.No ? 8 : 0)
            | (selected.RunInstaller ? 16 : 0)
            | (selected == RunInstallerAttribute.Default ? 32 : 0) | (RunInstallerAttribute.Default.RunInstaller ? 64 : 0));
    }

    public static int SettingsBindable(int x)
    {
        var yes = SettingsBindableAttribute.Yes;
        var no = SettingsBindableAttribute.No;
        var selected = x < 0 ? yes : no;
        GC.Collect();
        return x ^ ((yes.Bindable ? 1 : 0) | (no.Bindable ? 2 : 0)
            | (yes == SettingsBindableAttribute.Yes ? 4 : 0) | (no == SettingsBindableAttribute.No ? 8 : 0)
            | (selected.Bindable ? 16 : 0));
    }

    public static int EnumValues(int x)
    {
        var all = RefreshPropertiesAttribute.All;
        var repaint = RefreshPropertiesAttribute.Repaint;
        var none = RefreshPropertiesAttribute.Default;
        var hidden = DesignerSerializationVisibilityAttribute.Hidden;
        var visible = DesignerSerializationVisibilityAttribute.Visible;
        var content = DesignerSerializationVisibilityAttribute.Content;
        var inherited = InheritanceAttribute.Inherited;
        var readOnly = InheritanceAttribute.InheritedReadOnly;
        var notInherited = InheritanceAttribute.NotInherited;
        if (DesignerSerializationVisibilityAttribute.Default != visible ||
            InheritanceAttribute.Default != notInherited || repaint != RefreshPropertiesAttribute.Repaint) return -1;
        return x + (int)all.RefreshProperties + (int)repaint.RefreshProperties * 3 + (int)none.RefreshProperties * 5
            + (int)hidden.Visibility * 7 + (int)visible.Visibility * 11 + (int)content.Visibility * 13
            + (int)inherited.InheritanceLevel * 17 + (int)readOnly.InheritanceLevel * 19
            + (int)notInherited.InheritanceLevel * 23;
    }

    public static int DefaultValues(int x)
    {
        var data = DataObjectAttribute.DataObject;
        var other = DataObjectAttribute.NonDataObject;
        var lookup = LookupBindingPropertiesAttribute.Default;
        if (!data.IsDataObject || other.IsDataObject || other != DataObjectAttribute.Default) return -1;
        if (ParenthesizePropertyNameAttribute.Default.NeedParenthesis || lookup != LookupBindingPropertiesAttribute.Default)
            return -2;
        return x + Hash(lookup.DataSource) + Hash(lookup.DisplayMember) + Hash(lookup.ValueMember) + Hash(lookup.LookupMember)
            + Hash(DefaultBindingPropertyAttribute.Default.Name) + Hash(DefaultPropertyAttribute.Default.Name)
            + Hash(ComplexBindingPropertiesAttribute.Default.DataSource) + Hash(ComplexBindingPropertiesAttribute.Default.DataMember)
            + Hash(HelpKeywordAttribute.Default.HelpKeyword);
    }

    public static int Labels(int x)
    {
        if (DescriptionAttribute.Default == new DescriptionAttribute() ||
            DisplayNameAttribute.Default == new DisplayNameAttribute()) return -1;
        return Hash(DescriptionAttribute.Default.Description) + Hash(new DescriptionAttribute().Description)
            + Hash(DisplayNameAttribute.Default.DisplayName) + Hash(new DisplayNameAttribute().DisplayName)
            + Hash(DesignerCategoryAttribute.Default.Category) + Hash(new DesignerCategoryAttribute().Category)
            + Hash(DesignerCategoryAttribute.Generic.Category) * 3 + Hash(DesignerCategoryAttribute.Component.Category) * 5
            + Hash(DesignerCategoryAttribute.Form.Category) * 7 + Hash(new DesignerCategoryAttribute(null).Category) + x;
    }

    public static int CategoryStatics(int x)
    {
        var first = CategoryAttribute.Default;
        GC.Collect();
        if (first != CategoryAttribute.Default || first == new CategoryAttribute()) return -1;
        return x + Hash(first.Category) + Hash(CategoryAttribute.Action.Category) * 3
            + Hash(CategoryAttribute.Appearance.Category) * 5 + Hash(CategoryAttribute.Asynchronous.Category) * 7
            + Hash(CategoryAttribute.Behavior.Category) * 11 + Hash(CategoryAttribute.Data.Category) * 13
            + Hash(CategoryAttribute.Design.Category) * 17 + Hash(CategoryAttribute.DragDrop.Category) * 19
            + Hash(CategoryAttribute.Focus.Category) * 23 + Hash(CategoryAttribute.Format.Category) * 29
            + Hash(CategoryAttribute.Key.Category) * 31 + Hash(CategoryAttribute.Layout.Category) * 37
            + Hash(CategoryAttribute.Mouse.Category) * 41 + Hash(CategoryAttribute.WindowStyle.Category) * 43;
    }

    public static int CategoryNames(int x)
    {
        string text = x == 0 ? null : x < 0 ? "Default" : "Config";
        var custom = new CategoryAttribute(text);
        return Hash(new CategoryAttribute().Category) + Hash(custom.Category) * 3 + Hash(custom.Category) * 5
            + Hash(new CategoryAttribute("DragDrop").Category) * 7 + Hash(new CategoryAttribute("WindowStyle").Category)
            + Hash(new CategoryAttribute("windowStyle").Category) * 11 + x;
    }

    public static int ComponentTypes(int x)
    {
        string text = x > 0 ? "Tools.Service, Lib" : "";
        var designer = new DesignerAttribute(text);
        var manual = new DesignerAttribute(text, x < 0 ? (string)null : "Tools.IDesign");
        var editor = new EditorAttribute(text, x < 0 ? (string)null : "Tools.IEditor");
        var provider = new AttributeProviderAttribute(text, "Key");
        return x + Hash(designer.DesignerTypeName) + Hash(designer.DesignerBaseTypeName) * 3
            + Hash(manual.DesignerBaseTypeName) * 5 + Hash(editor.EditorTypeName) + Hash(editor.EditorBaseTypeName) * 7
            + Hash(new EditorAttribute().EditorTypeName) + Hash(new EditorAttribute().EditorBaseTypeName)
            + Hash(provider.TypeName) + Hash(provider.PropertyName) + Hash(new AttributeProviderAttribute(text).PropertyName);
    }

    public static int CrossAssembly(int x)
    {
        string text = x < 0 ? "" : "Tools.Text, Lib";
        var converter = new TypeConverterAttribute(text);
        return x + Hash(converter.ConverterTypeName) + Hash(TypeConverterAttribute.Default.ConverterTypeName)
            + Hash(new TypeConverterAttribute().ConverterTypeName) + Hash(new TypeDescriptionProviderAttribute(text).TypeName)
            + Hash(new ValueSerializerAttribute(text).ValueSerializerTypeName)
            + Hash(new HelpKeywordAttribute(text).HelpKeyword) + Hash(new HelpKeywordAttribute().HelpKeyword);
    }

    public static int Toolbox(int x)
    {
        string name = x > 0 ? "UI.Tool" : "";
        var item = new ToolboxItemAttribute(x != 0);
        var filter = new ToolboxItemFilterAttribute(x < 0 ? null : name, (ToolboxItemFilterType)x);
        return x + Hash(item.ToolboxItemTypeName) + Hash(new ToolboxItemAttribute(name).ToolboxItemTypeName)
            + Hash(ToolboxItemAttribute.None.ToolboxItemTypeName) + Hash(ToolboxItemAttribute.Default.ToolboxItemTypeName)
            + Hash(filter.FilterString) + (int)filter.FilterType + (int)new ToolboxItemFilterAttribute(name).FilterType;
    }

    public static int RejectNames(int x)
    {
        try
        {
            if (x == 0) return Hash(new AttributeProviderAttribute("name", null).TypeName);
            if (x == 1) return Hash(new DesignerAttribute((string)null).DesignerTypeName);
            if (x == -1) return Hash(new EditorAttribute((string)null, "x").EditorTypeName);
            if (x < 0) return Hash(new ToolboxItemAttribute((string)null).ToolboxItemTypeName);
            return Hash(new HelpKeywordAttribute((string)null).HelpKeyword);
        }
        catch (ArgumentNullException e) { return Hash(e.ParamName) ^ x; }
    }
}
