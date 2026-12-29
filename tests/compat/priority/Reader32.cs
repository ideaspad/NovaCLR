using System;
using System.Data;
using System.Data.Common;

public static class Reader32Cases
{
    private static int Bit(bool b) => b ? 1 : 0;

    private static int Fold(string text)
    {
        int checksum = text.Length;
        for (int i = 0; i < text.Length; i++) checksum = unchecked(checksum * 31 + text[i]);
        return checksum;
    }

    public static int TypedColumns(int x)
    {
        var t = new DataTable();
        var a = t.Columns.Add("Code", typeof(string));
        var b = new DataColumn("Id", typeof(int));
        var c = new DataColumn("Active", typeof(bool), "");
        var d = new DataColumn("Hidden", typeof(int), "", MappingType.Hidden);
        t.Columns.Add(b);
        t.Columns.Add(c);
        t.Columns.Add(d);
        t.Columns.Add("Last", typeof(string), "");
        a.DataType = typeof(int);
        b.DefaultValue = x;
        c.DefaultValue = true;
        var row = t.NewRow();
        return Bit(a.DataType == typeof(int)) + 2 * Bit(b.DataType == typeof(int))
            + 4 * Bit(c.DataType == typeof(bool)) + 8 * Bit((bool)c.DefaultValue)
            + (int)b.DefaultValue + (int)row[b] + 31 * (int)d.ColumnMapping;
    }

    public static int ObjectArray(int x)
    {
        var t = new DataTable();
        t.Columns.Add("Code");
        t.Columns.Add("Id", typeof(int));
        t.Columns.Add("Flag", typeof(bool));
        var row = t.Rows.Add("abc", x, x < 0);
        var values = row.ItemArray;
        int n = Fold((string)values[0]!) + (int)values[1]! + Bit((bool)values[2]!);
        values[0] = "next";
        values[1] = 7;
        values[2] = true;
        row.ItemArray = values;
        values[0] = "other";
        return n + Fold((string)row["Code"]) + (int)row[1] + 19 * Bit((bool)row[2]);
    }

    public static int TypedVersion(int x)
    {
        var t = new DataTable("V");
        var id = t.Columns.Add("id", typeof(int));
        var flag = t.Columns.Add("flag", typeof(bool));
        var r = t.NewRow();
        r[id] = x;
        r[flag] = false;
        t.Rows.Add(r);
        t.AcceptChanges();
        r.BeginEdit();
        r[id] = 17;
        r[flag] = true;
        int n = (int)r[id, DataRowVersion.Original] + (int)r[id, DataRowVersion.Proposed];
        r.EndEdit();
        var view = t.DefaultView;
        n += (int)view[0]["id"] + Bit((bool)view[0][1]);
        view[0]["id"] = 23;
        n += (int)r[id];
        t.RejectChanges();
        return n + (int)r[0] + 4 * Bit((bool)r[1]);
    }

    public static int ReaderBasics(int x)
    {
        var t = new DataTable("T");
        t.Columns.Add("Code");
        var row = t.NewRow();
        row[0] = x < 0 ? "first" : "second";
        t.Rows.Add(row);
        var r = new DataTableReader(t);
        int n = r.Depth + r.RecordsAffected + r.FieldCount + r.VisibleFieldCount
            + 4 * Bit(r.HasRows) + 8 * Bit(r.IsClosed) + Fold(r.GetName(0)) + r.GetOrdinal("code");
        if (r.Read()) n += Fold(r.GetString(0)) + Fold((string)r["Code"]) + Fold((string)r[0]);
        n += Bit(r.Read()) + Bit(r.NextResult());
        r.Close();
        return n + 31 * Bit(r.IsClosed) + r.RecordsAffected;
    }

    public static int TypedReader(int x)
    {
        var t = new DataTable();
        t.Columns.Add("Id", typeof(int));
        t.Columns.Add("Flag", typeof(bool));
        t.Columns.Add("Name");
        t.Rows.Add(x, x < 0, "Test");
        DbDataReader r = t.CreateDataReader();
        int n = Fold(r.GetDataTypeName(0)) + Fold(r.GetDataTypeName(1)) + Fold(r.GetDataTypeName(2));
        n += Bit(r.GetFieldType(0) == typeof(int)) + 2 * Bit(r.GetProviderSpecificFieldType(1) == typeof(bool));
        if (r.Read())
        {
            n += r.GetInt32(0) + Bit(r.GetBoolean(1)) + Fold(r.GetString(2));
            n += (int)r.GetValue(0) + 31 * Bit((bool)r.GetProviderSpecificValue(1));
        }
        r.Dispose();
        return n + 17 * Bit(r.IsClosed);
    }

    public static int ReaderValues(int x)
    {
        var t = new DataTable();
        t.Columns.Add("Name");
        t.Columns.Add("Count", typeof(int));
        t.Columns.Add("Ok", typeof(bool));
        t.Rows.Add("row", x, true);
        var r = t.CreateDataReader();
        r.Read();
        object[] all = new object[5];
        object[] partial = new object[2];
        int n = r.GetValues(all) + r.GetProviderSpecificValues(partial) * 10;
        return n + Fold((string)all[0]) + (int)all[1] + Bit((bool)all[2]) + (int)partial[1]
            + 10 * Bit(all[4] == null);
    }

    public static int InterfaceReader(int x)
    {
        var t = new DataTable();
        t.Columns.Add("Key");
        t.Columns.Add("Value", typeof(int));
        t.Columns.Add("Enabled", typeof(bool));
        t.Rows.Add("K", x, x > 0);
        IDataReader reader = t.CreateDataReader();
        int n = reader.Depth + reader.RecordsAffected + Bit(reader.IsClosed);
        if (reader.Read())
        {
            IDataRecord r = reader;
            n += r.FieldCount + r.GetOrdinal("Value") + Fold(r.GetName(0)) + Fold(r.GetDataTypeName(1));
            n += r.GetInt32(1) + Bit(r.GetBoolean(2)) + Fold(r.GetString(0));
            n += (int)r[1] + (int)r["Value"] + Bit((bool)r.GetValue(2)) + Bit(r.IsDBNull(0));
            var all = new object[3];
            n += r.GetValues(all) + (int)all[1] + Bit(r.GetFieldType(0) == typeof(string));
        }
        n += Bit(reader.NextResult());
        reader.Close();
        return n + Bit(reader.IsClosed);
    }

    public static int NamedAccess(int x)
    {
        var t = new DataTable();
        t.Columns.Add("Key");
        t.Columns.Add("Value", typeof(int));
        t.Columns.Add("Enabled", typeof(bool));
        t.Rows.Add("K", x, x > 0);
        DbDataReader r = t.CreateDataReader();
        int n = Fold(r.GetDataTypeName("value")) + Bit(r.GetFieldType("Key") == typeof(string));
        n += 2 * Bit(r.GetProviderSpecificFieldType("Enabled") == typeof(bool));
        r.Read();
        return n + r.GetInt32("value") + Bit(r.GetBoolean("Enabled")) + Fold(r.GetString("Key"))
            + (int)r.GetValue("Value") + (int)r.GetProviderSpecificValue("Value") + Bit(r.IsDBNull("Key"));
    }

    public static int DatabaseNull(int x)
    {
        var t = new DataTable();
        t.Columns.Add("a");
        t.Columns.Add("b");
        var row = t.Rows.Add(DBNull.Value, "");
        var r = t.CreateDataReader();
        r.Read();
        int n = Bit(r.IsDBNull(0)) + 2 * Bit(r.IsDBNull(1)) + 4 * Bit(Convert.IsDBNull(r.GetValue(0)))
            + 8 * Bit(r[0] == DBNull.Value) + 16 * Bit(row[0] == DBNull.Value) + r.GetString(1).Length;
        row[1] = DBNull.Value;
        return n + 32 * Bit(r.IsDBNull(1)) + x;
    }

    public static int ReadResults(int x)
    {
        var data = new DataSet();
        var a = data.Tables.Add("A");
        var b = data.Tables.Add("B");
        var c = data.Tables.Add("C");
        a.Columns.Add("first");
        b.Columns.Add("empty");
        c.Columns.Add("last");
        c.Columns.Add("extra");
        a.Rows.Add("one");
        c.Rows.Add("three", x > 0 ? "yes" : "no");
        var r = data.CreateDataReader();
        int n = 0;
        do
        {
            n = n * 29 + r.FieldCount + Bit(r.HasRows) * 5 + Fold(r.GetName(0));
            while (r.Read()) n += Fold(r.GetString(r.FieldCount - 1));
        } while (r.NextResult());
        return n + Bit(r.NextResult());
    }

    public static int ReadEdits(int x)
    {
        var t = new DataTable();
        t.Columns.Add("name");
        var row = t.Rows.Add("a");
        t.AcceptChanges();
        var reader = t.CreateDataReader();
        reader.Read();
        row.BeginEdit();
        row[0] = "edited";
        int n = Fold(reader.GetString(0));
        row.CancelEdit();
        n += Fold(reader.GetString(0));
        t.DefaultView[0][0] = "view";
        n += Fold(reader.GetString(0));
        row.RejectChanges();
        return n + 17 * Fold(reader.GetString(0)) + x;
    }

    public static int ReadPosition(int x)
    {
        var t = new DataTable();
        t.Columns.Add("name");
        t.Rows.Add("a");
        t.Rows.Add("b");
        t.Rows.Add("c");
        t.Rows.Add("d");
        var r = t.CreateDataReader();
        r.Read();
        r.Read();
        t.Rows.RemoveAt(0);
        var before = t.NewRow();
        before[0] = "before";
        t.Rows.InsertAt(before, 0);
        int n = Fold(r.GetString(0));
        var after = t.NewRow();
        after[0] = "after";
        t.Rows.InsertAt(after, 2);
        while (r.Read()) n = n * 5 + Fold(r.GetString(0));
        return n + x;
    }

    public static int ReadDeletes(int x)
    {
        var t = new DataTable();
        t.Columns.Add("name");
        t.Rows.Add("a");
        t.Rows.Add("b");
        t.Rows.Add("c");
        t.AcceptChanges();
        var r = t.CreateDataReader();
        r.Read();
        t.Rows[0].Delete();
        int n = 0;
        try { r.GetString(0); }
        catch (DeletedRowInaccessibleException) { n = 100; }
        t.Rows[1].Delete();
        while (r.Read()) n = n * 5 + Fold(r.GetString(0));
        return n + x;
    }

    public static int ReadClear(int x)
    {
        var t = new DataTable();
        t.Columns.Add("name");
        t.Rows.Add("a");
        t.Rows.Add("b");
        var r = t.CreateDataReader();
        r.Read();
        t.Clear();
        t.Rows.Add("new");
        int n = 0;
        try { r.GetString(0); }
        catch (DeletedRowInaccessibleException) { n = 1; }
        while (r.Read()) n += Fold(r.GetString(0));
        return n + x;
    }

    public static int ReadEnd(int x)
    {
        var t = new DataTable();
        t.Columns.Add("name");
        var r = t.CreateDataReader();
        int n = Bit(r.HasRows);
        t.Rows.Add("a");
        n += 2 * Bit(r.HasRows);
        while (r.Read()) n += Fold(r.GetString(0));
        t.Rows.Add("b");
        return n + 4 * Bit(r.Read()) + 8 * Fold(r.GetString(0)) + x;
    }

    public static int ReadClosed(int x)
    {
        var t = new DataTable();
        t.Columns.Add("name");
        var r = t.CreateDataReader();
        r.Close();
        r.Close();
        int n = r.RecordsAffected + Bit(r.IsClosed);
        try { r.Read(); }
        catch (InvalidOperationException) { n += 2; }
        try { r.GetName(0); }
        catch (InvalidOperationException) { n += 4; }
        try { r.NextResult(); }
        catch (InvalidOperationException) { n += 8; }
        return n + x;
    }

    public static int ReadBeforeStart(int x)
    {
        var t = new DataTable();
        t.Columns.Add("v");
        t.Rows.Add("a");
        var r = t.CreateDataReader();
        int n = 0;
        try { r.GetString(0); }
        catch (InvalidOperationException) { n += 1; }
        try { r.Read(); }
        catch (InvalidOperationException) { n += 2; }
        return n + x;
    }

    public static int ReadBadField(int x)
    {
        var t = new DataTable();
        t.Columns.Add("v");
        t.Rows.Add(DBNull.Value);
        var r = t.CreateDataReader();
        r.Read();
        int n = 0;
        try { r.GetString(0); }
        catch (InvalidCastException) { n += 1; }
        try { r.GetOrdinal("unknown"); }
        catch (ArgumentException) { n += 2; }
        try { r.GetName(-1); }
        catch (ArgumentOutOfRangeException) { n += 4; }
        try { r.GetValues(null!); }
        catch (ArgumentNullException) { n += 8; }
        return n + x;
    }

    public static int ReadSchemaChange(int x)
    {
        var t = new DataTable();
        var col = t.Columns.Add("v");
        t.Rows.Add("abc");
        var r = t.CreateDataReader();
        if (x < 0) col.ColumnName = "newName";
        else t.Columns.Add("extra");
        int n = 0;
        try { r.Read(); }
        catch (InvalidOperationException) { n += 1; }
        try { r.GetName(0); }
        catch (InvalidOperationException) { n += 2; }
        return n + x;
    }

    public static int ReadNoTables(int x)
    {
        int n = 0;
        try { new DataSet().CreateDataReader(); }
        catch (ArgumentException) { n += 1; }
        try { new DataTableReader((DataTable)null!); }
        catch (ArgumentNullException) { n += 2; }
        return n + x;
    }

    public static int GenericRead(int x)
    {
        var t = new DataTable();
        t.Columns.Add("id", typeof(int));
        t.Columns.Add("name");
        t.Columns.Add("live", typeof(bool));
        t.Rows.Add(x, "abc", x >= 0);
        DbDataReader r = t.CreateDataReader();
        r.Read();
        return r.GetFieldValue<int>(0) + Fold(r.GetFieldValue<string>("name"))
            + Bit(r.GetFieldValue<bool>(2)) + (int)r.GetFieldValue<object>("id");
    }

    public static int FieldRead(int x)
    {
        var t = new DataTable();
        var a = t.Columns.Add("id", typeof(int));
        var b = t.Columns.Add("name");
        t.Columns.Add("live", typeof(bool));
        var row = t.Rows.Add(x, "abc", x >= 0);
        t.AcceptChanges();
        row.SetField(a, 17);
        row.SetField("name", "changed");
        row.SetField(2, false);
        int n = row.Field<int>(0) + Fold(row.Field<string>(b)!) + Bit(row.Field<bool>("live"));
        return n + row.Field<int>(a, DataRowVersion.Original)
            + Fold(row.Field<string>("name", DataRowVersion.Original)!)
            + 4 * Bit(row.Field<bool>(2, DataRowVersion.Original));
    }

    public static int FieldNull(int x)
    {
        var t = new DataTable();
        var a = t.Columns.Add("a");
        var row = t.Rows.Add("v");
        row.SetField<string?>(a, null);
        int n = Bit(row.Field<string>("a") == null) + 2 * Bit(row.Field<object>(0) == null);
        try { row.Field<int>(0); }
        catch (InvalidCastException) { n += 4; }
        var r = t.CreateDataReader();
        r.Read();
        try { r.GetFieldValue<string>(0); }
        catch (InvalidCastException) { n += 8; }
        return n + x + 16 * Bit(r.GetFieldValue<object>(0) == DBNull.Value);
    }

    public static int ReadBadOrdinal(int x)
    {
        var t = new DataTable();
        t.Columns.Add("v");
        t.Rows.Add("abc");
        var r = t.CreateDataReader();
        r.Read();
        int n = 0;
        try { r.GetString(1); }
        catch (ArgumentOutOfRangeException) { n += 1; }
        try { r.GetValue(-1); }
        catch (ArgumentOutOfRangeException) { n += 2; }
        try { r.GetFieldType(1); }
        catch (ArgumentOutOfRangeException) { n += 4; }
        try { r.GetDataTypeName(-1); }
        catch (ArgumentOutOfRangeException) { n += 8; }
        try { r.IsDBNull(1); }
        catch (ArgumentOutOfRangeException) { n += 16; }
        return n + x;
    }

    public static int ReadAfterError(int x)
    {
        var data = new DataSet();
        var a = data.Tables.Add("A");
        var b = data.Tables.Add("B");
        a.Columns.Add("v");
        b.Columns.Add("w");
        b.Rows.Add("last");
        var r = data.CreateDataReader();
        int n = 0;
        if (x < 0) a.Columns.Add("another");
        try { r.GetValue(0); }
        catch (InvalidOperationException) { n += 1; }
        try
        {
            if (r.NextResult()) n += 2;
            if (r.Read()) n += 4;
            n += Fold(r.GetString(0));
        }
        catch (InvalidOperationException) { n += 8; }
        r.Close();
        try { n += r.RecordsAffected; }
        catch (InvalidOperationException) { n += 16; }
        return n + x;
    }

    public static int ReadTwoCursors(int x)
    {
        var t = new DataTable();
        t.Columns.Add("name");
        t.Rows.Add("A");
        t.Rows.Add("B");
        t.Rows.Add("C");
        var first = t.CreateDataReader();
        var second = t.CreateDataReader();
        first.Read();
        second.Read();
        second.Read();
        t.Rows.RemoveAt(0);
        int n = 0;
        try { first.GetString(0); }
        catch (DeletedRowInaccessibleException) { n = 1; }
        catch (InvalidOperationException) { n = 2; }
        try { if (first.Read()) n += Fold(first.GetString(0)); }
        catch (InvalidOperationException) { n += 4; }
        n += 3 * Fold(second.GetString(0));
        if (second.Read()) n += 7 * Fold(second.GetString(0));
        return n + x;
    }

    public static int ReadRemovedMiddle(int x)
    {
        var t = new DataTable();
        t.Columns.Add("v");
        t.Rows.Add("A");
        t.Rows.Add("B");
        t.Rows.Add("C");
        var r = t.CreateDataReader();
        r.Read();
        r.Read();
        t.Rows.RemoveAt(1);
        int n = 0;
        try { r.GetString(0); }
        catch (DeletedRowInaccessibleException) { n += 1; }
        if (r.Read()) n += Fold(r.GetString(0));
        t.Rows.Clear();
        try { r.GetString(0); }
        catch (DeletedRowInaccessibleException) { n += 2; }
        return n + x;
    }

    public static int TypedConversions(int x)
    {
        var t = new DataTable();
        var col = t.Columns.Add("id", typeof(int));
        var yes = t.Columns.Add("yes", typeof(bool));
        t.Columns.Add("code");
        col.DefaultValue = "42";
        yes.DefaultValue = true;
        var row = t.Rows.Add(new object?[] { null, null, x });
        int n = (int)row[0] + Bit((bool)row[1]) + Fold((string)row[2]);
        row.ItemArray = new object?[] { "-10", "False" };
        n += (int)row[0] + Bit((bool)row[1]) * 2;
        try { row[0] = "bad integer"; }
        catch (ArgumentException) { n += 4; }
        return n + (int)row[0] + Fold((string)row[2]);
    }

    public static int TypedErrors(int x)
    {
        var t = new DataTable();
        var col = t.Columns.Add("Id", typeof(int));
        var row = t.Rows.Add(x);
        int n = 0;
        try { row[0] = null!; }
        catch (ArgumentException) { n += 1; }
        try { col.MaxLength = 3; }
        catch (ArgumentException) { n += 2; }
        try { col.DataType = typeof(string); }
        catch (ArgumentException) { n += 4; }
        try { col.DefaultValue = "bad"; }
        catch (FormatException) { n += 8; }
        try { row.Field<int>((DataColumn)null!); }
        catch (ArgumentNullException) { n += 16; }
        return n + (int)row[0];
    }

    public static int ReadDisposed(int x)
    {
        var t = new DataTable();
        var c = t.Columns.Add("Id");
        var reader = t.CreateDataReader();
        c.DataType = typeof(int);
        int n = Bit(reader.GetFieldType(0) == typeof(int));
        t.Rows.Add(x);
        if (reader.Read()) n += reader.GetInt32(0);
        ((IDisposable)reader).Dispose();
        n += 2 * Bit(reader.IsClosed);
        try { reader.Read(); }
        catch (InvalidOperationException) { n += 4; }
        return n;
    }

    public static int ReadPoisoned(int x)
    {
        var t = new DataTable();
        t.Columns.Add("name");
        var r = t.CreateDataReader();
        int n = 0;
        try { r.GetValue(0); }
        catch (InvalidOperationException) { n += 1; }
        r.Close();
        try { n += r.RecordsAffected; }
        catch (InvalidOperationException) { n += 2; }
        return n + x;
    }
}
