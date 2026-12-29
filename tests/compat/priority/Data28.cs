using System;
using System.Data.Common;
using System.Xml.Schema;

public static class Data28Cases
{
    private static int Score(string value)
    {
        if (value == null) return -7;
        int n = 17;
        for (int i = 0; i < value.Length; ++i) n = unchecked(n * 37 + value[i]);
        return n;
    }

    public static int MappedColumn(int x)
    {
        var a = new DataColumnMapping(x < 0 ? null : "src", "target");
        var b = new DataColumnMapping("second", null);
        var same = x == 0 ? a : b;
        same.DataSetColumn = "changed";
        return unchecked(Score(a.SourceColumn) * 19 + Score(a.DataSetColumn) +
            Score(b.SourceColumn) * 31 + Score(b.DataSetColumn));
    }

    public static int MappedTable(int x)
    {
        var a = new DataTableMapping(x < 0 ? null : "table", x > 0 ? null : "result");
        int n = unchecked(Score(a.SourceTable) * 13 + Score(a.DataSetTable));
        a.SourceTable = null;
        a.DataSetTable = null;
        return unchecked(n + a.SourceTable.Length + a.DataSetTable.Length);
    }

    public static int ColumnDefaults(int x)
    {
        var a = new DataColumnMapping();
        int h = 17;
        h = unchecked(h * 31 + Score(a.SourceColumn));
        h = unchecked(h * 31 + Score(a.DataSetColumn));
        a.SourceColumn = x < 0 ? null : "SourceColumn";
        a.DataSetColumn = x == 0 ? null : "DataSetColumn";
        h = unchecked(h * 31 + Score(a.SourceColumn));
        h = unchecked(h * 31 + Score(a.DataSetColumn));
        return h;
    }

    public static int TableDefaults(int x)
    {
        var a = new DataTableMapping();
        int h = 17;
        h = unchecked(h * 31 + Score(a.SourceTable));
        h = unchecked(h * 31 + Score(a.DataSetTable));
        a.SourceTable = x < 0 ? null : "SourceTable";
        a.DataSetTable = x == 0 ? null : "DataSetTable";
        h = unchecked(h * 31 + Score(a.SourceTable));
        h = unchecked(h * 31 + Score(a.DataSetTable));
        return h;
    }

    public static int CheckSchema(int x)
    {
        var a = new XmlSchema();
        int h = 17;
        h = unchecked(h * 31 + (int)a.AttributeFormDefault);
        h = unchecked(h * 31 + (int)a.BlockDefault);
        h = unchecked(h * 31 + (int)a.FinalDefault);
        h = unchecked(h * 31 + (int)a.ElementFormDefault);
        h = unchecked(h * 31 + Score(a.TargetNamespace));
        h = unchecked(h * 31 + Score(a.Version));
        h = unchecked(h * 31 + Score(a.Id));
        h = unchecked(h * 31 + (a.IsCompiled ? 1 : 0));
        a.AttributeFormDefault = (XmlSchemaForm)unchecked(x + 1);
        a.BlockDefault = (XmlSchemaDerivationMethod)unchecked(x + 2);
        a.FinalDefault = (XmlSchemaDerivationMethod)unchecked(x + 3);
        a.ElementFormDefault = (XmlSchemaForm)unchecked(x + 4);
        a.TargetNamespace = x < 0 ? null : "TargetNamespace";
        a.Version = x == 0 ? null : "Version";
        a.Id = x < 0 ? null : "Id";
        h = unchecked(h * 31 + (int)a.AttributeFormDefault);
        h = unchecked(h * 31 + (int)a.BlockDefault);
        h = unchecked(h * 31 + (int)a.FinalDefault);
        h = unchecked(h * 31 + (int)a.ElementFormDefault);
        h = unchecked(h * 31 + Score(a.TargetNamespace));
        h = unchecked(h * 31 + Score(a.Version));
        h = unchecked(h * 31 + Score(a.Id));
        h = unchecked(h * 31 + (a.IsCompiled ? 1 : 0));
        return h;
    }

    public static int CheckSchemaAnnotated(int x)
    {
        var a = new XmlSchemaAnnotated();
        int h = 17;
        h = unchecked(h * 31 + Score(a.Id));
        a.Id = x < 0 ? null : "Id";
        h = unchecked(h * 31 + Score(a.Id));
        return h;
    }

    public static int CheckSchemaAnnotation(int x)
    {
        var a = new XmlSchemaAnnotation();
        int h = 17;
        h = unchecked(h * 31 + Score(a.Id));
        a.Id = x < 0 ? null : "Id";
        h = unchecked(h * 31 + Score(a.Id));
        return h;
    }

    public static int CheckSchemaAny(int x)
    {
        var a = new XmlSchemaAny();
        int h = 17;
        h = unchecked(h * 31 + Score(a.Namespace));
        h = unchecked(h * 31 + (int)a.ProcessContents);
        a.Namespace = x < 0 ? null : "Namespace";
        a.ProcessContents = (XmlSchemaContentProcessing)unchecked(x + 2);
        h = unchecked(h * 31 + Score(a.Namespace));
        h = unchecked(h * 31 + (int)a.ProcessContents);
        return h;
    }

    public static int CheckSchemaAnyAttribute(int x)
    {
        var a = new XmlSchemaAnyAttribute();
        int h = 17;
        h = unchecked(h * 31 + Score(a.Namespace));
        h = unchecked(h * 31 + (int)a.ProcessContents);
        a.Namespace = x < 0 ? null : "Namespace";
        a.ProcessContents = (XmlSchemaContentProcessing)unchecked(x + 2);
        h = unchecked(h * 31 + Score(a.Namespace));
        h = unchecked(h * 31 + (int)a.ProcessContents);
        return h;
    }

    public static int CheckSchemaAppInfo(int x)
    {
        var a = new XmlSchemaAppInfo();
        int h = 17;
        h = unchecked(h * 31 + Score(a.Source));
        a.Source = x < 0 ? null : "Source";
        h = unchecked(h * 31 + Score(a.Source));
        return h;
    }

    public static int CheckSchemaAttribute(int x)
    {
        var a = new XmlSchemaAttribute();
        int h = 17;
        h = unchecked(h * 31 + Score(a.DefaultValue));
        h = unchecked(h * 31 + Score(a.FixedValue));
        h = unchecked(h * 31 + (int)a.Form);
        h = unchecked(h * 31 + Score(a.Name));
        h = unchecked(h * 31 + (int)a.Use);
        a.DefaultValue = x < 0 ? null : "DefaultValue";
        a.FixedValue = x == 0 ? null : "FixedValue";
        a.Form = (XmlSchemaForm)unchecked(x + 3);
        a.Name = x == 0 ? null : "Name";
        a.Use = (XmlSchemaUse)unchecked(x + 5);
        h = unchecked(h * 31 + Score(a.DefaultValue));
        h = unchecked(h * 31 + Score(a.FixedValue));
        h = unchecked(h * 31 + (int)a.Form);
        h = unchecked(h * 31 + Score(a.Name));
        h = unchecked(h * 31 + (int)a.Use);
        return h;
    }

    public static int CheckSchemaAttributeGroup(int x)
    {
        var a = new XmlSchemaAttributeGroup();
        int h = 17;
        h = unchecked(h * 31 + Score(a.Name));
        a.Name = x < 0 ? null : "Name";
        h = unchecked(h * 31 + Score(a.Name));
        return h;
    }

    public static int CheckSchemaComplexContent(int x)
    {
        var a = new XmlSchemaComplexContent();
        int h = 17;
        h = unchecked(h * 31 + (a.IsMixed ? 1 : 0));
        a.IsMixed = (x & 1) == 0;
        h = unchecked(h * 31 + (a.IsMixed ? 1 : 0));
        return h;
    }

    public static int CheckSchemaComplexType(int x)
    {
        var a = new XmlSchemaComplexType();
        int h = 17;
        h = unchecked(h * 31 + (a.IsAbstract ? 1 : 0));
        h = unchecked(h * 31 + (int)a.Block);
        h = unchecked(h * 31 + (int)a.ContentType);
        h = unchecked(h * 31 + (int)a.BlockResolved);
        a.IsAbstract = (x & 1) == 0;
        a.Block = (XmlSchemaDerivationMethod)unchecked(x + 2);
        h = unchecked(h * 31 + (a.IsAbstract ? 1 : 0));
        h = unchecked(h * 31 + (int)a.Block);
        h = unchecked(h * 31 + (int)a.ContentType);
        h = unchecked(h * 31 + (int)a.BlockResolved);
        return h;
    }

    public static int CheckSchemaDocumentation(int x)
    {
        var a = new XmlSchemaDocumentation();
        int h = 17;
        h = unchecked(h * 31 + Score(a.Source));
        a.Source = x < 0 ? null : "Source";
        h = unchecked(h * 31 + Score(a.Source));
        return h;
    }

    public static int CheckSchemaElement(int x)
    {
        var a = new XmlSchemaElement();
        int h = 17;
        h = unchecked(h * 31 + (a.IsAbstract ? 1 : 0));
        h = unchecked(h * 31 + (int)a.Block);
        h = unchecked(h * 31 + Score(a.DefaultValue));
        h = unchecked(h * 31 + (int)a.Final);
        h = unchecked(h * 31 + Score(a.FixedValue));
        h = unchecked(h * 31 + (int)a.Form);
        h = unchecked(h * 31 + Score(a.Name));
        h = unchecked(h * 31 + (a.IsNillable ? 1 : 0));
        h = unchecked(h * 31 + (int)a.BlockResolved);
        h = unchecked(h * 31 + (int)a.FinalResolved);
        a.IsAbstract = (x & 1) == 0;
        a.Block = (XmlSchemaDerivationMethod)unchecked(x + 2);
        a.DefaultValue = x < 0 ? null : "DefaultValue";
        a.Final = (XmlSchemaDerivationMethod)unchecked(x + 4);
        a.FixedValue = x < 0 ? null : "FixedValue";
        a.Form = (XmlSchemaForm)unchecked(x + 6);
        a.Name = x < 0 ? null : "Name";
        a.IsNillable = (x & 8) == 0;
        h = unchecked(h * 31 + (a.IsAbstract ? 1 : 0));
        h = unchecked(h * 31 + (int)a.Block);
        h = unchecked(h * 31 + Score(a.DefaultValue));
        h = unchecked(h * 31 + (int)a.Final);
        h = unchecked(h * 31 + Score(a.FixedValue));
        h = unchecked(h * 31 + (int)a.Form);
        h = unchecked(h * 31 + Score(a.Name));
        h = unchecked(h * 31 + (a.IsNillable ? 1 : 0));
        h = unchecked(h * 31 + (int)a.BlockResolved);
        h = unchecked(h * 31 + (int)a.FinalResolved);
        return h;
    }

    public static int CheckSchemaGroup(int x)
    {
        var a = new XmlSchemaGroup();
        int h = 17;
        h = unchecked(h * 31 + Score(a.Name));
        a.Name = x < 0 ? null : "Name";
        h = unchecked(h * 31 + Score(a.Name));
        return h;
    }

    public static int CheckSchemaIdentityConstraint(int x)
    {
        var a = new XmlSchemaIdentityConstraint();
        int h = 17;
        h = unchecked(h * 31 + Score(a.Name));
        a.Name = x < 0 ? null : "Name";
        h = unchecked(h * 31 + Score(a.Name));
        return h;
    }

    public static int CheckSchemaImport(int x)
    {
        var a = new XmlSchemaImport();
        int h = 17;
        h = unchecked(h * 31 + Score(a.Namespace));
        a.Namespace = x < 0 ? null : "Namespace";
        h = unchecked(h * 31 + Score(a.Namespace));
        return h;
    }

    public static int CheckSchemaInfo(int x)
    {
        var a = new XmlSchemaInfo();
        int h = 17;
        h = unchecked(h * 31 + (int)a.Validity);
        h = unchecked(h * 31 + (a.IsDefault ? 1 : 0));
        h = unchecked(h * 31 + (a.IsNil ? 1 : 0));
        h = unchecked(h * 31 + (int)a.ContentType);
        a.Validity = (XmlSchemaValidity)unchecked(x + 1);
        a.IsDefault = (x & 2) == 0;
        a.IsNil = (x & 3) == 0;
        a.ContentType = (XmlSchemaContentType)unchecked(x + 4);
        h = unchecked(h * 31 + (int)a.Validity);
        h = unchecked(h * 31 + (a.IsDefault ? 1 : 0));
        h = unchecked(h * 31 + (a.IsNil ? 1 : 0));
        h = unchecked(h * 31 + (int)a.ContentType);
        return h;
    }

    public static int CheckSchemaNotation(int x)
    {
        var a = new XmlSchemaNotation();
        int h = 17;
        h = unchecked(h * 31 + Score(a.Name));
        h = unchecked(h * 31 + Score(a.Public));
        h = unchecked(h * 31 + Score(a.System));
        a.Name = x < 0 ? null : "Name";
        a.Public = x == 0 ? null : "Public";
        a.System = x < 0 ? null : "System";
        h = unchecked(h * 31 + Score(a.Name));
        h = unchecked(h * 31 + Score(a.Public));
        h = unchecked(h * 31 + Score(a.System));
        return h;
    }

    public static int CheckSchemaType(int x)
    {
        var a = new XmlSchemaType();
        int h = 17;
        h = unchecked(h * 31 + Score(a.Name));
        h = unchecked(h * 31 + (int)a.Final);
        h = unchecked(h * 31 + (int)a.FinalResolved);
        h = unchecked(h * 31 + (int)a.DerivedBy);
        a.Name = x < 0 ? null : "Name";
        a.Final = (XmlSchemaDerivationMethod)unchecked(x + 2);
        h = unchecked(h * 31 + Score(a.Name));
        h = unchecked(h * 31 + (int)a.Final);
        h = unchecked(h * 31 + (int)a.FinalResolved);
        h = unchecked(h * 31 + (int)a.DerivedBy);
        return h;
    }

    public static int CheckSchemaXPath(int x)
    {
        var a = new XmlSchemaXPath();
        int h = 17;
        h = unchecked(h * 31 + Score(a.XPath));
        a.XPath = x < 0 ? null : "XPath";
        h = unchecked(h * 31 + Score(a.XPath));
        return h;
    }
}
