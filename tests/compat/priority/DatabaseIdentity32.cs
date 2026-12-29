#nullable disable
using System;
using System.Data;
using Microsoft.VisualBasic;

public static class DatabaseIdentity32Cases
{
    public static int RowAndConverter(int x)
    {
        var table = new DataTable();
        table.Columns.Add("First");
        table.Columns.Add("Second");
        object original = Convert.DBNull;
        var row = table.Rows.Add(original, "");
        object cell = row[0];
        GC.Collect();
        int bits = ReferenceEquals(original, cell) ? 1 : 0;
        if (ReferenceEquals(DBNull.Value, row[0])) bits |= 2;
        if (Information.IsDBNull(cell)) bits |= 4;
        if (Convert.GetTypeCode(cell) == TypeCode.DBNull) bits |= 8;
        if (!Convert.IsDBNull(row[1])) bits |= 16;
        row[1] = Convert.DBNull;
        if (ReferenceEquals(cell, row[1])) bits |= 32;
        return x ^ bits;
    }

    public static int ReaderAndLanguage(int x)
    {
        var table = new DataTable();
        table.Columns.Add("A");
        table.Rows.Add(DBNull.Value);
        var reader = table.CreateDataReader();
        reader.Read();
        object cell = reader.GetValue(0);
        GC.Collect();
        int bits = ReferenceEquals(cell, Convert.DBNull) ? 1 : 0;
        if (reader.IsDBNull(0)) bits |= 2;
        if (Information.TypeName(cell) == "DBNull") bits |= 4;
        if (Convert.IsDBNull(cell)) bits |= 8;
        return (bits ^ x) + cell.ToString().Length;
    }

    public static int ScalarText(int x)
    {
        var table = new DataTable();
        table.Columns.Add("Value", typeof(int));
        table.Columns.Add("Enabled", typeof(bool));
        table.Columns.Add("Text");
        table.Rows.Add(x, x < 0, "hello");
        var reader = table.CreateDataReader();
        reader.Read();
        string number = reader.GetValue(0).ToString();
        string flag = reader.GetValue(1).ToString();
        string label = reader.GetValue(2).ToString();
        return 31 * number.Length + number[0] + flag[0] * 13 + label.Length;
    }
}
