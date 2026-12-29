using System;
using System.Data;
using System.Data.Common;
using System.Text;

public static class DbCommon32Cases
{
    private static int Bit(bool b) => b ? 1 : 0;

    private static int Fold(string text)
    {
        int checksum = text.Length;
        for (int i = 0; i < text.Length; i++) checksum = unchecked(checksum * 31 + text[i]);
        return checksum;
    }

    public static int Empty(int x)
    {
        var a = new DbConnectionStringBuilder();
        int f = Bit(a.BrowsableConnectionString);
        a.BrowsableConnectionString = x < 0;
        return f + 2 * Bit(a.BrowsableConnectionString) + 4 * Bit(a.IsFixedSize)
            + 8 * Bit(a.IsReadOnly) + a.ConnectionString.Length * 16 + a.Count;
    }

    public static int Set(int x)
    {
        var a = new DbConnectionStringBuilder();
        a["Name"] = "old";
        a.Add("Two", "B");
        a.Add("nAmE", x > 0 ? "Unit X" : "Unit;Y");
        return Fold((string)a["name"]) + Fold(a.ConnectionString) + a.Count
            + 3 * Bit(a.ContainsKey("TwO")) + 7 * Bit(a.ShouldSerialize("NAME"));
    }

    public static int ScalarValues(int x)
    {
        var a = new DbConnectionStringBuilder();
        a["Number"] = x;
        a.Add("Flag", x > 0);
        return Fold((string)a["Number"]) ^ Fold((string)a["Flag"]) ^ Fold(a.ToString());
    }

    public static int Remove(int x)
    {
        var a = new DbConnectionStringBuilder();
        a.ConnectionString = "One=1;Two=2;THREE=3;Four=4;";
        int n = Bit(a.Remove("TWO")) + 2 * Bit(a.Remove("two"));
        a["One"] = null;
        a["FIVE"] = "ok";
        a["six"] = x < 0 ? "testing" : "";
        n += Fold(a.ConnectionString);
        a.Clear();
        return n + a.Count + 5 * Bit(a.ShouldSerialize("five"));
    }

    public static int Parsing(int x)
    {
        var a = new DbConnectionStringBuilder();
        a.ConnectionString = x > 0 ? " Name ='O''Hara'; Q=\"zero;one\";Empty=\"\";Skip=;" :
                                     "  ; A=123;B=ok; a=; X==Y=\"T\"\"T\"; Text= a=b ;";
        return Fold(a.ToString()) + a.Count + Bit(a.ContainsKey("Skip"))
            + 7 * Bit(a.ContainsKey("X=Y")) + 31 * Bit(a.ContainsKey("empty"));
    }

    public static int Odbc(int x)
    {
        var a = new DbConnectionStringBuilder(true);
        a.ConnectionString = "Driver={Provider};Options={A;B}}C};Q=\"quoted\";";
        a["Flag"] = x > 0 ? "left;right" : "a b";
        return Fold(a.ConnectionString) ^ Fold((string)a["Options"]) ^ Fold((string)a["Q"]);
    }

    public static int Equivalent(int x)
    {
        var a = new DbConnectionStringBuilder { ConnectionString = "A=Case;B=02" };
        var b = new DbConnectionStringBuilder(true) { ConnectionString = "b=02;a=Case" };
        int n = Bit(a.EquivalentTo(b));
        b["a"] = x > 0 ? "case" : "Case";
        return n + 2 * Bit(b.EquivalentTo(a)) + 4 * Bit(a.EquivalentTo(a));
    }

    public static int Append(int x)
    {
        var b = new StringBuilder("A=1;");
        DbConnectionStringBuilder.AppendKeyValuePair(b, "X=Y", "a;b");
        DbConnectionStringBuilder.AppendKeyValuePair(b, "Quote", x > 0 ? "a\"b" : "a\"b'");
        DbConnectionStringBuilder.AppendKeyValuePair(b, "data", null, false);
        DbConnectionStringBuilder.AppendKeyValuePair(b, "Driver", "Example", true);
        DbConnectionStringBuilder.AppendKeyValuePair(b, "Part", "A;}B", true);
        return Fold(b.ToString());
    }

    public static int TryValue(int x)
    {
        var a = new DbConnectionStringBuilder { ConnectionString = "Name=test;Empty=''" };
        bool ok = a.TryGetValue(x < 0 ? "missing" : "Name", out object? value);
        int n = Bit(ok) + (value == null ? 0 : Fold((string)value));
        ok = a.TryGetValue("Empty", out value);
        return n + 5 * Bit(ok) + 9 * Bit(value != null);
    }

    public static int CollectionCount(int x)
    {
        var a = new DbConnectionStringBuilder { ConnectionString = "a=1;B=2;c=3" };
        int count = a.Keys.Count;
        if (x < 0) a.Remove("B");
        return count + 10 * a.Values.Count + 100 * a.Keys.Count;
    }

    public static int Errors(int x)
    {
        int n = x;
        var a = new DbConnectionStringBuilder { ConnectionString = "Saved=A" };
        try { a.ConnectionString = "X=1;Broken"; }
        catch (ArgumentException) { n ^= 1; }
        try { a.ConnectionString = "X='unterminated"; }
        catch (ArgumentException) { n ^= 2; }
        try { a.Add(" key", "X"); }
        catch (ArgumentException) { n ^= 4; }
        try { a["value"] = "x\0y"; }
        catch (ArgumentException) { n ^= 8; }
        try { n ^= ((string)a["missing"]).Length; }
        catch (ArgumentException) { n ^= 16; }
        try { a.EquivalentTo(null!); }
        catch (ArgumentNullException) { n ^= 32; }
        return n ^ Fold(a.ConnectionString);
    }

    public static int ColumnMappings(int x)
    {
        var c = new DataColumnMappingCollection();
        var code = c.Add("Code", "KEY");
        var alt = c.Add("code", "key");
        int n = Bit(c.Contains("CODE")) + 2 * Bit(c.Contains((object)code))
            + 4 * c.IndexOf("code") + 16 * c.IndexOf((object)alt)
            + 64 * c.IndexOfDataSetColumn("key") + 256 * c.Count;
        code.DataSetColumn = x < 0 ? "NewKey" : "id";
        return n + Fold(c[0].SourceColumn) + Fold(c["code"].DataSetColumn)
            + Fold(c.GetByDataSetColumn("KEY").ToString());
    }

    public static int TableMappings(int x)
    {
        var t = new DataTableMappingCollection();
        var a = t.Add("Items", "Local");
        var b = t.Add("items", "local");
        int n = Bit(t.Contains("ITEMS")) + 2 * Bit(t.Contains((object)a))
            + 4 * t.IndexOf("items") + 16 * t.IndexOf((object)b)
            + 64 * t.IndexOfDataSetTable("local") + 256 * t.Count;
        a.DataSetTable = x < 0 ? "NewTable" : "Next";
        return n + Fold(t[0].SourceTable) + Fold(t["items"].DataSetTable)
            + Fold(t.GetByDataSetTable("LOCAL").ToString());
    }

    public static int ColumnMutations(int x)
    {
        var c = new DataColumnMappingCollection();
        var first = new DataColumnMapping();
        int n = c.Add(first);
        var added = new DataColumnMapping("A", "One");
        c.Insert(0, added);
        c.Insert(1, (object)new DataColumnMapping("B", "Two"));
        n += Fold(first.SourceColumn) + c.Count;
        c[0] = new DataColumnMapping("C", "Three");
        c["B"] = new DataColumnMapping("D", "Four");
        n += Fold(c[0].SourceColumn) + Fold(c[1].SourceColumn);
        c.Remove(first);
        c.Remove((object)c[1]);
        c.RemoveAt("C");
        c.Add(added);
        c.RemoveAt(0);
        c.Add("Temp", x < 0 ? "XYZ" : "ABC");
        c.Clear();
        return n + c.Count;
    }

    public static int TableMutations(int x)
    {
        var t = new DataTableMappingCollection();
        var first = new DataTableMapping();
        int n = t.Add(first);
        var added = new DataTableMapping("A", "One");
        t.Insert(0, added);
        t.Insert(1, (object)new DataTableMapping("B", "Two"));
        n += Fold(first.SourceTable) + t.Count;
        t[0] = new DataTableMapping("C", "Three");
        t["B"] = new DataTableMapping("D", "Four");
        n += Fold(t[0].SourceTable) + Fold(t[1].SourceTable);
        t.Remove(first);
        t.Remove((object)t[1]);
        t.RemoveAt("C");
        t.Add(added);
        t.RemoveAt(0);
        t.Add("Temp", x < 0 ? "XYZ" : "ABC");
        t.Clear();
        return n + t.Count;
    }

    public static int MappingDefaults(int x)
    {
        var t = new DataTableMapping(x > 0 ? "source" : null, x < 0 ? "dest" : null);
        var c = new DataColumnMapping(null, null);
        int n = Fold(t.SourceTable) + Fold(t.DataSetTable) + Fold(c.SourceColumn) + Fold(c.DataSetColumn);
        t.SourceTable = "new";
        c.SourceColumn = "field";
        t.ColumnMappings.Add(c);
        c.DataSetColumn = "column";
        n += t.ColumnMappings.Count;
        return n + Fold(t.ToString()) + Fold(t.ColumnMappings["field"].DataSetColumn);
    }

    public static int MappingPolicy(int x)
    {
        var t = new DataTableMappingCollection();
        var a = t.Add("S", "Target");
        a.ColumnMappings.Add("C", "Name");
        var p = MissingMappingAction.Passthrough;
        var item = DataTableMappingCollection.GetTableMappingBySchemaAction(t, "s", "local", p);
        var field = DataColumnMappingCollection.GetColumnMappingBySchemaAction(a.ColumnMappings, "id", p);
        var child = a.GetColumnMappingBySchemaAction("C", MissingMappingAction.Error);
        int n = Fold(item!.DataSetTable) + Fold(field!.DataSetColumn) + Fold(child!.DataSetColumn);
        return n + t.Count * 31 + a.ColumnMappings.Count * 101
            + Bit(a.GetColumnMappingBySchemaAction("missing", MissingMappingAction.Ignore) == null) + x;
    }

    public static int TableSchema(int x)
    {
        var ds = new DataSet("Source");
        var existing = ds.Tables.Add("Existing");
        var a = new DataTableMapping("A", "existing");
        var b = new DataTableMapping("B", "NewTable");
        var c = a.GetDataTableBySchemaAction(ds, MissingSchemaAction.Error);
        var d = b.GetDataTableBySchemaAction(ds,
            x < 0 ? MissingSchemaAction.Add : MissingSchemaAction.AddWithKey);
        return Fold(c!.TableName) + Fold(d!.TableName) + ds.Tables.Count + Bit(d.DataSet == null)
            + 2 * Bit(b.GetDataTableBySchemaAction(ds, MissingSchemaAction.Ignore) == null);
    }

    public static int ColumnSchema(int x)
    {
        var table = new DataTable("Items");
        table.Columns.Add("Id");
        var a = new DataColumnMapping("key", "ID");
        var b = a.GetDataColumnBySchemaAction(table, typeof(string), MissingSchemaAction.Error);
        var c = DataColumnMapping.GetDataColumnBySchemaAction("src", "New", table, typeof(string),
            x < 0 ? MissingSchemaAction.Add : MissingSchemaAction.AddWithKey);
        return Fold(b!.ColumnName) + Fold(c!.ColumnName) + table.Columns.Count + Bit(c.Table == null);
    }

    public static int MappedSchema(int x)
    {
        var table = new DataTable("Items");
        table.Columns.Add("Id");
        var t = new DataTableMapping("records", "Items");
        t.ColumnMappings.Add("key", "ID");
        var existing = t.GetDataColumn("key", typeof(string), table, MissingMappingAction.Error,
            MissingSchemaAction.Error);
        var fresh = DataColumnMappingCollection.GetDataColumn(t.ColumnMappings, "value", typeof(string),
            table, MissingMappingAction.Passthrough, MissingSchemaAction.Add);
        return x + Fold(existing!.ColumnName) + Fold(fresh!.ColumnName)
            + t.ColumnMappings.Count * 10 + table.Columns.Count;
    }

    public static int MappingErrors(int x)
    {
        var group = new DataColumnMappingCollection();
        var a = group.Add("src", "Target");
        var b = group.Add("alt", "Other");
        int n = x;
        try { group.Add(a); }
        catch (ArgumentException) { n ^= 1; }
        try { b.SourceColumn = "src"; }
        catch (ArgumentException) { n ^= 2; }
        try { group.RemoveAt("unknown"); }
        catch (IndexOutOfRangeException) { n ^= 4; }
        try { group.Remove(new DataColumnMapping()); }
        catch (ArgumentException) { n ^= 8; }
        try { n += group.GetByDataSetColumn("None").SourceColumn.Length; }
        catch (IndexOutOfRangeException) { n ^= 16; }
        try { DataColumnMappingCollection.GetColumnMappingBySchemaAction(group, "other", MissingMappingAction.Error); }
        catch (InvalidOperationException) { n ^= 32; }
        try { new DataTableMapping("x", "Local").GetDataTableBySchemaAction(new DataSet(), MissingSchemaAction.Error); }
        catch (InvalidOperationException) { n ^= 64; }
        return n + Fold(b.SourceColumn) + group.Count;
    }

    public static int ProviderRegistration(int x)
    {
        const string name = "Nova.Fixture.Provider";
        DbProviderFactories.RegisterFactory(name, "Example.FirstFactory, Example");
        var snapshot = DbProviderFactories.GetFactoryClasses();
        DbProviderFactories.RegisterFactory(name, x < 0 ? "Example.SecondFactory, Example" :
                                                        "Example.ThirdFactory, Example");
        var current = DbProviderFactories.GetFactoryClasses();
        int n = Bit(DbProviderFactories.UnregisterFactory(name));
        n += 2 * Bit(DbProviderFactories.UnregisterFactory(name));
        return n + Fold((string)snapshot.Rows[0]["AssemblyQualifiedName"])
            + Fold((string)current.Rows[0]["AssemblyQualifiedName"])
            + Fold((string)current.Rows[0]["InvariantName"]) + snapshot.Rows.Count
            + 31 * DbProviderFactories.GetFactoryClasses().Rows.Count;
    }

    public static int ProviderColumns(int x)
    {
        var classes = DbProviderFactories.GetFactoryClasses();
        var key = classes.Columns["InvariantName"]!;
        return x + Fold(classes.TableName) + classes.Columns.Count + Bit(key.Unique)
            + 2 * Bit(key.AllowDBNull) + 4 * Bit(key.ReadOnly)
            + 8 * Bit(classes.Columns["Description"]!.AllowDBNull) + 16 * key.Ordinal;
    }

    public static int ProviderErrors(int x)
    {
        int n = x;
        try { DbProviderFactories.RegisterFactory("", "Sample.Factory, Example"); }
        catch (ArgumentException) { n ^= 1; }
        try { DbProviderFactories.RegisterFactory("Example.Data", ""); }
        catch (ArgumentException) { n ^= 2; }
        try { DbProviderFactories.RegisterFactory(null!, "Sample.Factory, Example"); }
        catch (ArgumentNullException) { n ^= 4; }
        return n + Bit(DbProviderFactories.UnregisterFactory("Example.Missing"));
    }

    public static int InternationalKeys(int x)
    {
        var b = new DbConnectionStringBuilder();
        b.ConnectionString = "ÄPFEL=Früchte;Пример=текст;ΑΒΓ=Δ;表=行";
        int n = Fold(b.ConnectionString) + Fold((string)b["Äpfel"]) + Fold((string)b["ПРИМЕР"]);
        b["αβγ"] = x < 0 ? "α" : "β";
        return n + Bit(b.ContainsKey("表")) + 2 * Bit(b.ShouldSerialize("ΑΒΓ"))
            + 4 * Bit(b.Remove("äpfel")) + b.Count + Fold(b.ToString());
    }

    public static int Delimiters(int x)
    {
        var b = new DbConnectionStringBuilder();
        b.ConnectionString = x < 0 ? ";;;a==b=c=d; z='one''two';\0\0 " :
                                     "key=value; empty='';Ignore=;k=   x \t;\0\t";
        var output = new StringBuilder();
        DbConnectionStringBuilder.AppendKeyValuePair(output, "a=b", "Tail\n");
        DbConnectionStringBuilder.AppendKeyValuePair(output, "second", "Tail\r\n");
        DbConnectionStringBuilder.AppendKeyValuePair(output, "third", "x\t y");
        return Fold(output.ToString()) + Fold(b.ConnectionString) + b.Count;
    }

    public static int OdbcEscapes(int x)
    {
        var sb = new StringBuilder();
        DbConnectionStringBuilder.AppendKeyValuePair(sb, "DRIVER", "{heading}", true);
        DbConnectionStringBuilder.AppendKeyValuePair(sb, "A", "{a}}b}", true);
        DbConnectionStringBuilder.AppendKeyValuePair(sb, "B", x < 0 ? "{ab}cd" : "a;b", true);
        var options = new DbConnectionStringBuilder(true) { ConnectionString = sb.ToString() };
        return Fold((string)options["driver"]) + Fold((string)options["b"]) + Fold(options.ConnectionString);
    }

    public static int MappingConflicts(int x)
    {
        var first = new DataTableMappingCollection();
        var second = new DataTableMappingCollection();
        var a = first.Add("A", "X");
        var b = first.Add("B", "Y");
        int n = x;
        try { second.Add(a); }
        catch (ArgumentException) { n ^= 1; }
        try { first[0] = b; }
        catch (ArgumentException) { n ^= 2; }
        try { first.Insert(-1, new DataTableMapping()); }
        catch (ArgumentOutOfRangeException) { n ^= 4; }
        first.Remove(a);
        second.Add(a);
        a.SourceTable = "Moved";
        return n + first.Count + second.Count * 10 + Fold(second["Moved"].DataSetTable);
    }
}
