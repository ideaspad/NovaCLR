using System;
using System.Collections;
using System.ComponentModel;
using System.ComponentModel.Design;
using System.ComponentModel.Design.Serialization;

public static class DesignServices32Cases
{
    public static int Metadata(int x)
    {
        var p = TypeDescriptor.CreateProperty(typeof(string), x > 0 ? "High" : "Low", typeof(int), null);
        var q = TypeDescriptor.CreateProperty(typeof(int), p, null);
        int h = 10 * q.Name.Length + p.DisplayName.Length;
        h = h * 2 + (p.ComponentType == typeof(string) ? 1 : 0);
        h = h * 2 + (q.ComponentType == typeof(int) ? 1 : 0);
        return h * 2 + (q.PropertyType == typeof(int) ? 1 : 0);
    }

    public static int Events(int x)
    {
        var e = TypeDescriptor.CreateEvent(typeof(string), x < 0 ? "A" : "Changed", typeof(Action), null);
        return (e.ComponentType == typeof(string) ? 100 : 0) + e.Name.Length;
    }

    public static int PropertyCollection(int x)
    {
        var p = TypeDescriptor.CreateProperty(typeof(string), "Blue", typeof(int), null);
        var q = TypeDescriptor.CreateProperty(typeof(int), "Red", typeof(string), null);
        var list = new PropertyDescriptorCollection(null);
        int h = list.Add(q);
        list.Insert(0, p);
        h = h * 10 + list.Count;
        h = h * 10 + list.IndexOf(q);
        h = h * 10 + (list.Contains(p) ? 1 : 0);
        h = h * 10 + (list.Find("RED", x < 0) == null ? 2 : 3);
        h = h * 10 + list["Blue"].Name.Length;
        h = h * 10 + list[x & 1].Name.Length;
        list.Remove(p);
        list.RemoveAt(0);
        h = h * 10 + list.Count;
        list.Add(q);
        list.Clear();
        return h + list.Count;
    }

    public static int EventCollection(int x)
    {
        var p = TypeDescriptor.CreateEvent(typeof(string), "Fire", typeof(Action), null);
        var q = TypeDescriptor.CreateEvent(typeof(int), "Drawn", typeof(Action), null);
        var list = new EventDescriptorCollection(null);
        int h = list.Add(q);
        list.Insert(0, p);
        h = h * 10 + list.Count;
        h = h * 10 + list.IndexOf(q);
        h = h * 10 + (list.Contains(p) ? 1 : 0);
        h = h * 10 + (list.Find("FIRE", x > 0) == null ? 2 : 3);
        h = h * 10 + list["Drawn"].Name.Length;
        h = h * 10 + list[x & 1].Name.Length;
        list.Remove(p);
        list.RemoveAt(0);
        h = h * 10 + list.Count;
        list.Add(q);
        list.Clear();
        return h + list.Count;
    }

    public static int PropertySort(int x)
    {
        var list = new PropertyDescriptorCollection(null, false);
        list.Add(TypeDescriptor.CreateProperty(typeof(int), "Blue", typeof(int), null));
        list.Add(TypeDescriptor.CreateProperty(typeof(int), "Arrow", typeof(string), null));
        string[] first = { x == 0 ? "Arrow" : "Blue" };
        int h = list.Sort()[0].Name.Length;
        h = h * 10 + list.Sort(first)[0].Name.Length;
        h = h * 10 + list.Sort((IComparer)null)[0].Name.Length;
        h = h * 10 + list.Sort(first, null)[0].Name.Length;
        return h * 10 + list[0].Name.Length;
    }

    public static int EventSort(int x)
    {
        var list = new EventDescriptorCollection(null, false);
        list.Add(TypeDescriptor.CreateEvent(typeof(string), "Gone", typeof(Action), null));
        list.Add(TypeDescriptor.CreateEvent(typeof(string), "Added", typeof(Action), null));
        string[] first = { x <= 0 ? "Added" : "Gone" };
        int h = list.Sort()[0].Name.Length;
        h = h * 10 + list.Sort(first)[0].Name.Length;
        h = h * 10 + list.Sort((IComparer)null)[0].Name.Length;
        h = h * 10 + list.Sort(first, null)[0].Name.Length;
        return h * 10 + list[0].Name.Length;
    }

    public static int CollectionErrors(int x)
    {
        try
        {
            if (x == 0) return new PropertyDescriptorCollection(null, true).Add(null);
            if (x == 1) return new EventDescriptorCollection(null, true).Add(null);
            if (x == -1) return new PropertyDescriptorCollection(null)[-1].Name.Length;
            if (x < 0) return TypeDescriptor.CreateProperty(typeof(int), null, typeof(string), null).Name.Length;
            return TypeDescriptor.CreateProperty(typeof(int), "", typeof(string), null).Name.Length;
        }
        catch (ArgumentNullException ex) { return ex.ParamName == "name" ? 1 : 2; }
        catch (ArgumentException ex) { return ex.ParamName == "name" ? 3 : 4; }
        catch (NotSupportedException) { return 5; }
        catch (IndexOutOfRangeException) { return 6; }
    }

    public static int ListChanges(int x)
    {
        var p = TypeDescriptor.CreateProperty(typeof(string), "Name", typeof(string), null);
        var a = new ListChangedEventArgs(ListChangedType.ItemDeleted, x);
        var b = new ListChangedEventArgs(ListChangedType.PropertyDescriptorAdded, p);
        var c = new ListChangedEventArgs(ListChangedType.ItemChanged, x, p);
        var d = new ListChangedEventArgs(ListChangedType.ItemMoved, 5, x);
        int h = (int)a.ListChangedType + 10 * a.OldIndex;
        h = unchecked(h * 31 + b.NewIndex + b.OldIndex * 11 + c.PropertyDescriptor.Name.Length);
        h = unchecked(h * 31 + c.NewIndex * 13 + c.OldIndex);
        return unchecked(h * 31 + d.OldIndex + d.NewIndex);
    }

    public static int Notifications(int x)
    {
        string name = x == 0 ? null : x < 0 ? "First" : "Last";
        var a = new PropertyChangingEventArgs(name);
        var b = new PropertyChangedEventArgs(a.PropertyName);
        var c = new DataErrorsChangedEventArgs(b.PropertyName);
        return c.PropertyName == null ? 0 : c.PropertyName.Length;
    }

    public static int Cancellation(int x)
    {
        var a = new CancelEventArgs();
        var b = new CancelEventArgs(x < 0);
        a.Cancel = x == 0;
        int h = (a.Cancel ? 1 : 0) + (b.Cancel ? 2 : 0);
        b.Cancel = !b.Cancel;
        return h * 10 + (b.Cancel ? 1 : 0);
    }

    public static int DesignerChanges(int x)
    {
        var p = TypeDescriptor.CreateProperty(typeof(string), "Shade", typeof(int), null);
        var a = new ComponentChangingEventArgs(x, p);
        var b = new ComponentChangedEventArgs(a.Component, a.Member, x, 7);
        int h = b.Member.Name.Length;
        h = unchecked(h * 31 + (int)b.Component);
        return unchecked(h * 31 + (int)b.OldValue * 13 + (int)b.NewValue);
    }

    public static int PayloadRoots(int x)
    {
        var a = new AddingNewEventArgs(x);
        var b = new ResolveNameEventArgs("value");
        b.Value = unchecked(x + 17);
        GC.Collect();
        return unchecked((int)b.Value * 31 + (int)a.NewObject);
    }

    public static int DescriptorIdentity(int x)
    {
        var a = TypeDescriptor.CreateProperty(typeof(int), "Shade", typeof(int), null);
        var b = TypeDescriptor.CreateProperty(typeof(string), "Shade", typeof(int), null);
        var c = TypeDescriptor.CreateProperty(typeof(int), "Shade", typeof(string), null);
        var list = new PropertyDescriptorCollection(null);
        list.Add(a);
        int h = (list.Contains(b) ? 10 : 20) + list.IndexOf(c);
        list.Remove(x > 0 ? c : b);
        return h * 10 + list.Count;
    }

    public static int SortedCopy(int x)
    {
        var list = new EventDescriptorCollection(null);
        var a = TypeDescriptor.CreateEvent(typeof(string), "Red", typeof(Action), null);
        var b = TypeDescriptor.CreateEvent(typeof(string), "Amber", typeof(Action), null);
        list.Add(a);
        list.Add(b);
        var copy = list.Sort();
        int h = copy[0].Name.Length;
        copy.Remove(x == 0 ? a : b);
        return h * 100 + copy[0].Name.Length * 10 + list.Count;
    }

    public static int ObjectChanges(int x)
    {
        var a = new AddingNewEventArgs();
        var b = new AddingNewEventArgs(x);
        a.NewObject = b.NewObject;
        var c = new CollectionChangeEventArgs(x < 0 ? CollectionChangeAction.Remove :
            CollectionChangeAction.Add, a.NewObject);
        return unchecked((int)c.Element * 31 + (int)c.Action);
    }

    public static int Rename(int x)
    {
        var e = new ComponentRenameEventArgs(x, x < 0 ? "Blue" : "Red", "New");
        var a = new ResolveNameEventArgs(e.NewName);
        a.Value = e.Component;
        return unchecked((int)a.Value * 31 + e.OldName.Length * 11 + a.Name.Length);
    }

#pragma warning disable CS0618
    public static int Transaction(int x)
    {
        var a = new DesignerTransactionCloseEventArgs(x > 0);
        var b = new DesignerTransactionCloseEventArgs(x <= 0, x < 0);
        return (a.LastTransaction ? 1 : 0) + (a.TransactionCommitted ? 2 : 0) +
            (b.LastTransaction ? 4 : 0) + (b.TransactionCommitted ? 8 : 0);
    }
#pragma warning restore CS0618
}
