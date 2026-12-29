using System;
using System.Data;

public static class Data32Cases
{
    private static int Bit(bool value) => value ? 1 : 0;

    public static int ViewOptions(int x)
    {
        var v = new DataView();
        v.BeginInit();
        int n = Bit(v.IsInitialized) + v.Count;
        var t = new DataTable("table");
        v.Table = t;
        v.EndInit();
        v.AllowEdit = x >= 0;
        v.AllowNew = x != 1;
        v.AllowDelete = x == 0;
        v.ApplyDefaultSort = x != 0;
        v.RowStateFilter = DataViewRowState.Added;
        return n + Bit(v.Table == t) + 2 * Bit(v.IsInitialized) + 4 * Bit(v.AllowEdit)
            + 8 * Bit(v.AllowNew) + 16 * Bit(v.AllowDelete) + 32 * Bit(v.ApplyDefaultSort)
            + 64 * (int)v.RowStateFilter + v.RowFilter.Length + v.Sort.Length;
    }

    public static int ViewManager(int x)
    {
        var d = new DataSet();
        var t = d.Tables.Add("entries");
        var v = t.DefaultView;
        var m = d.DefaultViewManager;
        var own = new DataViewManager(d);
        var local = own.CreateDataView(t);
        var blank = new DataViewManager();
        if (x < 0) t.Rows.Add(t.NewRow());
        return Bit(v == t.DefaultView) + 2 * Bit(v.DataViewManager == m) + 4 * Bit(m.DataSet == d)
            + 8 * Bit(local.Table == t) + 16 * Bit(local.DataViewManager == own)
            + 32 * Bit(blank.DataSet == null) + 64 * local.Count;
    }

    public static int EditView(int x)
    {
        var t = new DataTable("input");
        t.Columns.Add("label");
        var v = new DataView(t);
        var r = v.AddNew();
        r[0] = "draft";
        int n = v.Count + Bit(r.IsNew) + 2 * Bit(r.IsEdit) + 4 * Bit(r.DataView == v)
            + 8 * Bit(r == v[0]) + 16 * Bit(r.Row.Table == t);
        r.EndEdit();
        n += (int)r.RowVersion + t.Rows.Count;
        r.BeginEdit();
        n += 32 * Bit(r.IsEdit);
        r["label"] = "accepted";
        if (x < 0) r.CancelEdit();
        else r.EndEdit();
        n += ((string)r[0]).Length + ((string)r["label"]).Length;
        v.AddNew().CancelEdit();
        n += v.Count;
        r.Delete();
        return n + v.Count;
    }

    public static int FilterView(int x)
    {
        var t = new DataTable("items");
        t.Columns.Add("name");
        var row = t.NewRow();
        row[0] = "old";
        t.Rows.Add(row);
        row.AcceptChanges();
        row[0] = x < 0 ? "updated" : "new";
        var v = new DataView(t, "", "", DataViewRowState.ModifiedOriginal);
        int n = ((string)v[0][0]).Length + (int)v[0].RowVersion;
        v.RowStateFilter = DataViewRowState.CurrentRows;
        n += ((string)v[0][0]).Length * 4;
        var copy = v.ToTable("copy");
        var snapshot = v.ToTable();
        v.Delete(0);
        n += v.Count + copy.TableName.Length + snapshot.TableName.Length;
        v.RowStateFilter = DataViewRowState.Deleted;
        return n + v.Count + ((string)v[0][0]).Length + (int)copy.Rows[0].RowState;
    }

    public static int Copies(int x)
    {
        var t = new DataTable("items");
        t.Columns.Add("name");
        var row = t.NewRow();
        row[0] = "old";
        t.Rows.Add(row);
        t.AcceptChanges();
        int n = Bit(t.GetChanges() == null);
        row[0] = x < 0 ? "new" : "revised";
        var delta = t.GetChanges(DataRowState.Modified);
        var copy = t.Copy();
        var empty = t.Clone();
        copy.Rows[0]["name"] = "second";
        return n + empty.Columns.Count + empty.Rows.Count + ((string)row[0]).Length * 4
            + ((string)copy.Rows[0][0]).Length * 8 + ((string)delta.Rows[0][0, DataRowVersion.Original]).Length
            + (int)delta.Rows[0].RowState + copy.TableName.Length;
    }

    public static int Boundaries(int x)
    {
        int n = x;
        try { n += new DataSet("").DataSetName.Length; }
        catch (ArgumentException) { n++; }
        var t = new DataTable();
        var c = t.Columns.Add();
        try { t.MinimumCapacity = -1; }
        catch (ArgumentException) { n += 2; }
        try { c.SetOrdinal(3); }
        catch (ArgumentOutOfRangeException) { n += 4; }
        try { n += t.Rows[5].RowError.Length; }
        catch (IndexOutOfRangeException) { n += 8; }
        try { t.Rows.InsertAt(t.NewRow(), -1); }
        catch (IndexOutOfRangeException) { n += 16; }
        try { c.AutoIncrementStep = 0; }
        catch (ArgumentException) { n += 32; }
        return n + c.Ordinal + t.MinimumCapacity;
    }

    public static int SetOptions(int x)
    {
        var data = new DataSet();
        int n = data.DataSetName.Length;
        data.BeginInit();
        n += 16 * Bit(data.IsInitialized);
        data.DataSetName = "orders";
        data.CaseSensitive = x < 0;
        data.Namespace = "urn:demo";
        data.Prefix = "db";
        data.EnforceConstraints = x != 1;
        data.EndInit();
        return n + data.DataSetName.Length + data.Prefix.Length + data.Namespace.Length
            + 32 * Bit(data.CaseSensitive) + 64 * Bit(data.EnforceConstraints) + 128 * Bit(data.IsInitialized)
            + (int)data.RemotingFormat * 256 + (int)data.SchemaSerializationMode * 512;
    }

    public static int TableOptions(int x)
    {
        var data = new DataSet("store");
        data.CaseSensitive = true;
        data.Namespace = "urn:shop";
        var t = new DataTable();
        t.BeginInit();
        int n = t.MinimumCapacity + 128 * Bit(t.IsInitialized);
        t.TableName = "cart";
        t.EndInit();
        data.Tables.Add(t);
        n += t.Namespace.Length + 32 * Bit(t.CaseSensitive);
        t.CaseSensitive = x < 0;
        t.Namespace = "urn:item";
        t.Prefix = "q";
        t.MinimumCapacity = 13 + (x & 7);
        return n + t.TableName.Length + t.Prefix.Length + t.MinimumCapacity + t.Namespace.Length
            + t.DisplayExpression.Length + (int)t.RemotingFormat + Bit(t.DataSet == data)
            + 64 * Bit(t.CaseSensitive) + 256 * Bit(t.IsInitialized);
    }

    public static int ColumnOptions(int x)
    {
        var t = new DataTable("sizes", "urn:shop");
        var c = new DataColumn("size");
        int n = c.Ordinal + c.MaxLength + c.Caption.Length;
        t.Columns.Add(c);
        n += c.Namespace.Length;
        c.ColumnName = "title";
        c.Caption = "human label";
        c.Namespace = "urn:title";
        c.Prefix = "col";
        c.MaxLength = (x & 31) + 1;
        c.AllowDBNull = x != 1;
        c.ReadOnly = x < 0;
        c.Unique = x == 0;
        c.ColumnMapping = MappingType.Attribute;
        c.AutoIncrementSeed = (long)x * 3;
        c.AutoIncrementStep = -5;
        return n + c.ColumnName.Length + c.Caption.Length + c.Namespace.Length + c.Prefix.Length
            + c.MaxLength + c.Ordinal + c.Expression.Length + (int)c.ColumnMapping + (int)c.DateTimeMode
            + (int)(c.AutoIncrementSeed / 3) + (int)c.AutoIncrementStep + Bit(c.Table == t)
            + Bit(c.AutoIncrement) + 64 * Bit(c.ReadOnly) + 128 * Bit(c.AllowDBNull) + 256 * Bit(c.Unique);
    }

    public static int TableNames(int x)
    {
        var ds = new DataSet();
        var list = ds.Tables;
        var first = list.Add();
        var second = list.Add("products");
        var third = list.Add("orders", "urn:orders");
        int n = first.TableName.Length + list.Count + list.IndexOf("PRODUCTS") + list.IndexOf(third)
            + list.IndexOf("orders", "urn:orders") + Bit(list[x & 1] == first)
            + 8 * Bit(list["orders", "urn:orders"] == third) + 16 * Bit(list["products"] == second)
            + 32 * Bit(list.CanRemove(second)) + 64 * Bit(list.Contains("products"))
            + 128 * Bit(list.Contains("orders", "urn:orders"));
        list.Remove("orders", "urn:orders");
        list.Remove(first);
        list.RemoveAt(0);
        list.Add("abc");
        list.Remove("abc");
        list.Add("new");
        list.Clear();
        return n + list.Count + Bit(second.DataSet == null);
    }

    public static int ColumnNames(int x)
    {
        var t = new DataTable("source");
        var list = t.Columns;
        var blank = new DataColumn();
        list.Add(blank);
        var c = list.Add();
        var q = list.Add("fixed");
        q.SetOrdinal(x & 1);
        int n = blank.ColumnName.Length + c.Ordinal + list.Count + list.IndexOf("FIXED")
            + list.IndexOf(blank) + 8 * Bit(list["fixed"] == q) + 16 * Bit(list[q.Ordinal] == q)
            + 32 * Bit(list.Contains(c.ColumnName)) + 64 * Bit(list.CanRemove(q))
            + 128 * Bit(list.IsReadOnly) + 256 * Bit(list.IsSynchronized);
        list.Remove(q);
        list.Remove(c.ColumnName);
        list.RemoveAt(0);
        list.Add();
        list.Clear();
        return n + blank.Ordinal + list.Count + Bit(c.Table == null);
    }

    public static int EditCells(int x)
    {
        var t = new DataTable();
        var a = t.Columns.Add("item");
        var b = t.Columns.Add("price");
        var r = t.NewRow();
        int n = (int)r.RowState + Bit(r.IsNull(0)) + Bit(r.IsNull(b)) + Bit(r.IsNull("item"));
        r[a] = "bag";
        r[1] = "20";
        t.Rows.Add(r);
        n += (int)r.RowState + Bit(r.Table == t);
        t.AcceptChanges();
        r.BeginEdit();
        r["item"] = x < 0 ? "camera" : "tag";
        n += ((string)r[a, DataRowVersion.Proposed]).Length * 5;
        n += ((string)r[0, DataRowVersion.Current]).Length * 7;
        r.EndEdit();
        n += ((string)r["item", DataRowVersion.Original]).Length;
        n += 32 * Bit(r.IsNull(a, DataRowVersion.Original)) + (int)r.RowState;
        r.BeginEdit();
        r[0] = "discarded";
        r.CancelEdit();
        n += ((string)r[a]).Length * 11 + ((string)r["price"]).Length;
        r.RejectChanges();
        return n + ((string)r[0]).Length + (int)r.RowState;
    }

    public static int RowErrors(int x)
    {
        var d = new DataSet();
        var t = d.Tables.Add();
        var c = t.Columns.Add("account");
        var r = t.NewRow();
        t.Rows.Add(r);
        r.RowError = x < 0 ? "bad" : "not valid";
        r.SetColumnError(c, "invalid");
        int n = r.RowError.Length + r.GetColumnError(0).Length;
        r.SetColumnError(0, "retry");
        n += r.GetColumnError("account").Length;
        r.SetColumnError("account", "required");
        n += r.GetColumnError(c).Length;
        n += 64 * Bit(d.HasErrors) + 128 * Bit(t.HasErrors) + 256 * Bit(r.HasErrors);
        r.ClearErrors();
        return n + Bit(r.HasErrors) + Bit(t.HasErrors) + Bit(d.HasErrors);
    }

    public static int RowCollection(int x)
    {
        var t = new DataTable();
        var list = t.Rows;
        var a = t.NewRow();
        var b = t.NewRow();
        list.Add(a);
        list.InsertAt(b, x & 1);
        int n = 2 * list.Count + 4 * list.IndexOf(a) + Bit(list[0] == b);
        list.Remove(a);
        list.RemoveAt(0);
        n += list.IndexOf(a) + (int)b.RowState;
        list.Add(t.NewRow());
        list.Clear();
        return n + list.Count;
    }

    public static int Versions(int x)
    {
        var t = new DataTable();
        var r = t.NewRow();
        int n = Bit(r.HasVersion(DataRowVersion.Proposed));
        t.Rows.Add(r);
        n += 2 * Bit(r.HasVersion(DataRowVersion.Current));
        r.AcceptChanges();
        r.SetModified();
        n += (int)r.RowState + 4 * Bit(r.HasVersion(DataRowVersion.Original));
        t.RejectChanges();
        r.SetAdded();
        n += (int)r.RowState;
        r.AcceptChanges();
        r.Delete();
        n += (int)r.RowState + 8 * Bit(r.HasVersion(DataRowVersion.Default));
        if (x < 0) r.RejectChanges();
        else r.AcceptChanges();
        return n + (int)r.RowState + t.Rows.Count;
    }

    public static int SetChanges(int x)
    {
        var d = new DataSet("orders");
        var t = d.Tables.Add("lines");
        var r = t.NewRow();
        t.Rows.Add(r);
        int n = Bit(d.HasChanges(DataRowState.Added));
        d.RejectChanges();
        n += t.Rows.Count;
        t.Rows.Add(t.NewRow());
        d.AcceptChanges();
        n += 4 * Bit(d.HasChanges()) + 8 * Bit(d.HasChanges(DataRowState.Unchanged));
        if (x < 0) t.Clear();
        else d.Clear();
        n += t.Rows.Count;
        t.Columns.Add();
        t.Reset();
        n += t.Columns.Count;
        d.Reset();
        return n + d.Tables.Count;
    }

    public static int Links(int x)
    {
        var d = new DataSet();
        var a = d.Tables.Add("people");
        var b = d.Tables.Add("orders");
        var p = a.Columns.Add("id");
        var q = b.Columns.Add("buyer");
        var relation = new DataRelation("link", p, q, false);
        var links = d.Relations;
        links.Add(relation);
        relation.RelationName = "ordersOf";
        int n = relation.RelationName.Length + links.IndexOf("ordersOf") + links.IndexOf(relation)
            + a.ChildRelations.Count + b.ParentRelations.Count + Bit(relation.Nested)
            + Bit(links[0] == relation) + 2 * Bit(links["ordersOf"] == relation) + 4 * Bit(links.CanRemove(relation))
            + 8 * Bit(links.Contains("ordersOf")) + 16 * Bit(relation.ParentTable == a)
            + 32 * Bit(relation.ChildTable == b) + 64 * Bit(relation.DataSet == d)
            + 128 * Bit(a.Columns.CanRemove(p)) + 256 * Bit(d.Tables.CanRemove(a));
        if (x < 0) links.Remove("ordersOf");
        else links.Remove(relation);
        links.Add("temp", p, q, false);
        links.RemoveAt(0);
        links.Add("temp", p, q, false);
        links.Clear();
        return n + links.Count + a.ChildRelations.Count + b.ParentRelations.Count;
    }

    public static int ParentRow(int x)
    {
        var d = new DataSet();
        var a = d.Tables.Add("parent");
        var b = d.Tables.Add("child");
        var p = a.Columns.Add("id");
        var q = b.Columns.Add("ref");
        var rel = d.Relations.Add("pair", p, q, false);
        var item = a.NewRow();
        item[p] = "first";
        var child = b.NewRow();
        child[q] = "first";
        a.Rows.Add(item);
        b.Rows.Add(child);
        d.AcceptChanges();
        child[q] = x < 0 ? "other" : "first";
        return Bit(child.GetParentRow("pair") == item)
            + 2 * Bit(child.GetParentRow(rel) == item)
            + 4 * Bit(child.GetParentRow("pair", DataRowVersion.Original) == item)
            + 8 * Bit(child.GetParentRow(rel, DataRowVersion.Current) == item);
    }
}
