using System;
using System.Security.AccessControl;
using System.Security.Principal;

#pragma warning disable CA1416

// Synthetic value records only. No current identity, handle, translation,
// native resource, security descriptor persistence or access checks.
public static class SecurityData32Cases
{
    private static int HashText(string text)
    {
        int h = 17;
        for (int i = 0; i < text.Length; ++i) h = unchecked(31 * h + text[i]);
        return h;
    }

    public static int Accounts(int x)
    {
        var a = new NTAccount("Sample", x == 0 ? "Red" : "Blue");
        var b = new NTAccount(x < 0 ? @"sample\BLUE" : @"sample\red");
        int h = (a == b ? 1 : 0) + (a != b ? 2 : 0) + (a.Equals(b) ? 4 : 0);
        h += a.GetHashCode() == b.GetHashCode() ? 8 : 0;
        return unchecked(h + HashText(a.Value) * 31 + HashText(b.ToString()));
    }

    public static int References(int x)
    {
        IdentityReference a = new NTAccount("group", "trial");
        IdentityReference b = x == 0 ? new NTAccount(@"GROUP\Trial") :
            x < 0 ? new SecurityIdentifier("S-1-5-551-42") : null;
        return (a == b ? 1 : 0) + (a != b ? 2 : 0) + (a.Equals(b) ? 4 : 0) +
            (a.Value == a.ToString() ? 8 : 0);
    }

    public static int TargetTypes(int x)
    {
        var a = new NTAccount("sample");
        var b = new SecurityIdentifier("S-1-5-551-93");
        return x ^ ((a.IsValidTargetType(typeof(SecurityIdentifier)) ? 1 : 0)
            + (b.IsValidTargetType(typeof(NTAccount)) ? 2 : 0)
            + (a.IsValidTargetType(typeof(string)) ? 4 : 0));
    }

    public static int SidText(int x)
    {
        var a = new SecurityIdentifier(x > 0 ? "s-1-5-0x59-0042" : "S-1-5-89-43");
        var b = new SecurityIdentifier("S-1-5-89-42");
        int h = (a == b ? 1 : 0) + (a != b ? 2 : 0) + (a.Equals(b) ? 4 : 0);
        h = h * 10 + a.CompareTo(b) + a.GetHashCode();
        return unchecked(h + HashText(a.Value) * 31 + HashText(b.ToString()));
    }

    public static int SidOrdering(int x)
    {
        var a = new SecurityIdentifier("S-1-25-71-2-17");
        var b = new SecurityIdentifier(x == 0 ? "S-1-25-9" : x < 0 ? "S-1-25-10-2-3" : "S-1-77-8-19-22");
        return unchecked(a.CompareTo(b) * 31 + b.CompareTo(a) + a.CompareTo(null));
    }

    public static int SidBytes(int x)
    {
        var a = new SecurityIdentifier(x < 0 ? "S-1-0x123456789abc-65537-4294967295" : "S-1-5-247-158");
        int offset = x & 1;
        byte[] data = new byte[SecurityIdentifier.MaxBinaryLength + 2];
        a.GetBinaryForm(data, offset);
        var b = new SecurityIdentifier(data, offset);
        int h = SecurityIdentifier.MinBinaryLength + b.BinaryLength * 100 + (b.Equals(a) ? 1 : 2);
        for (int i = offset; i < offset + b.BinaryLength; ++i) h = unchecked(h * 31 + data[i]);
        return unchecked(h + HashText(b.Value));
    }

    public static int SidBinaryErrors(int x)
    {
        try
        {
            if (x == 1) return new SecurityIdentifier(new byte[7], 0).BinaryLength;
            if (x < 0) return new SecurityIdentifier(new byte[8], x).BinaryLength;
            var a = new SecurityIdentifier("S-1-5-744");
            a.GetBinaryForm(new byte[8], x);
            return 1;
        }
        catch (ArgumentOutOfRangeException ex) { return HashText(ex.ParamName); }
        catch (ArgumentException ex) { return 31 + HashText(ex.ParamName); }
    }

    public static int IdentityErrors(int x)
    {
        try
        {
            if (x == 0) return new NTAccount((string)null).Value.Length;
            if (x == 1) return new NTAccount("Sample", "").Value.Length;
            if (x < 0) return new SecurityIdentifier("S-1-5-word").Value.Length;
            return new SecurityIdentifier((string)null).Value.Length;
        }
        catch (ArgumentNullException ex) { return HashText(ex.ParamName); }
        catch (ArgumentException ex) { return 1 + HashText(ex.ParamName); }
    }

    public static int IdentityList(int x)
    {
        var a = new IdentityReferenceCollection(3);
        a.Add(new NTAccount("alpha"));
        a.Add(new SecurityIdentifier("S-1-5-730-91"));
        int h = a.Contains(new NTAccount("ALPHA")) ? 1 : 0;
        var b = new IdentityReferenceCollection();
        b.Add(a[x & 1]);
        a[1] = new NTAccount("beta");
        h = h * 10 + (a.Remove(new NTAccount("Beta")) ? 1 : 2);
        h = h * 10 + a.Count;
        a.Clear();
        return h * 100 + b[0].Value.Length + a.Count;
    }

    public static int ListCopy(int x)
    {
        var c = new IdentityReferenceCollection();
        c.Add(new NTAccount("one"));
        c.Add(new NTAccount("second"));
        var values = new IdentityReference[4];
        values[3] = new NTAccount("last");
        int offset = x & 1;
        c.CopyTo(values, offset);
        c.Clear();
        return values.Length * 100 + values[offset].Value.Length * 10 + values[offset + 1].Value.Length +
            values[3].Value.Length;
    }

    public static int ListErrors(int x)
    {
        try
        {
            var c = new IdentityReferenceCollection(x < 0 ? -1 : 1);
            if (x == 0) c.Add(null);
            if (x == 1) return c[3].Value.Length;
            c.Add(new NTAccount("one"));
            c.CopyTo(new IdentityReference[2], 2);
            return 0;
        }
        catch (ArgumentNullException ex) { return HashText(ex.ParamName); }
        catch (ArgumentOutOfRangeException ex) { return 1 + HashText(ex.ParamName); }
        catch (ArgumentException ex) { return 2 + HashText(ex.ParamName); }
    }

    public static int FileAccess(int x)
    {
        var id = new NTAccount("synthetic");
        var mode = x < 0 ? AccessControlType.Deny : AccessControlType.Allow;
        var a = new FileSystemAccessRule("alpha", FileSystemRights.Read, mode);
        var b = new FileSystemAccessRule(id, FileSystemRights.Write | FileSystemRights.Synchronize, mode);
        var c = new FileSystemAccessRule("beta", FileSystemRights.FullControl,
            InheritanceFlags.None, PropagationFlags.InheritOnly, mode);
        var d = new FileSystemAccessRule(id, FileSystemRights.Modify, InheritanceFlags.ContainerInherit,
            PropagationFlags.NoPropagateInherit, mode);
        int h = (int)a.FileSystemRights ^ (int)b.FileSystemRights;
        h = unchecked(h * 31 + (int)c.FileSystemRights + (int)d.FileSystemRights * 11);
        h = unchecked(h * 31 + (int)c.PropagationFlags + 2 * (int)d.PropagationFlags + (int)d.InheritanceFlags);
        return unchecked(h * 31 + (int)d.AccessControlType + (d.IdentityReference == id ? 8 : 4) +
            (c.IsInherited ? 10 : 0));
    }

    public static int FileAudit(int x)
    {
        var id = new SecurityIdentifier("S-1-5-712-39");
        var flags = x < 0 ? AuditFlags.Failure : AuditFlags.Success | AuditFlags.Failure;
        var a = new FileSystemAuditRule("sample", FileSystemRights.Read, flags);
        var b = new FileSystemAuditRule(id, FileSystemRights.Delete, flags);
        var c = new FileSystemAuditRule("synthetic", FileSystemRights.AppendData,
            InheritanceFlags.ObjectInherit, PropagationFlags.InheritOnly, flags);
        var d = new FileSystemAuditRule(id, FileSystemRights.Modify,
            InheritanceFlags.None, PropagationFlags.NoPropagateInherit, flags);
        return (int)a.FileSystemRights + (int)b.FileSystemRights + (int)c.FileSystemRights +
            (int)d.FileSystemRights + (int)b.AuditFlags + d.IdentityReference.Value.Length +
            31 * (int)d.PropagationFlags + 13 * (int)c.PropagationFlags;
    }

    public static int RegistryRules(int x)
    {
        var id = new NTAccount("sample");
        var rights = x < 0 ? RegistryRights.ReadKey : RegistryRights.WriteKey;
        var a = new RegistryAccessRule("synthetic", rights, AccessControlType.Allow);
        var b = new RegistryAccessRule(id, rights, AccessControlType.Deny);
        var c = new RegistryAccessRule("label", rights, InheritanceFlags.ContainerInherit,
            PropagationFlags.InheritOnly, AccessControlType.Allow);
        var d = new RegistryAccessRule(id, rights, InheritanceFlags.ObjectInherit,
            PropagationFlags.None, AccessControlType.Deny);
        var e = new RegistryAuditRule("group", rights, InheritanceFlags.None, PropagationFlags.None,
            AuditFlags.Success);
        var f = new RegistryAuditRule(id, rights, InheritanceFlags.ContainerInherit,
            PropagationFlags.NoPropagateInherit, AuditFlags.Failure);
        return (int)a.RegistryRights + (int)b.RegistryRights + (int)c.RegistryRights + (int)d.RegistryRights +
            (int)e.RegistryRights + (int)f.RegistryRights + (int)f.AuditFlags + (int)c.InheritanceFlags;
    }

    public static int SyncRules(int x)
    {
        var id = new NTAccount("sample");
        var mode = x != 0 ? AccessControlType.Deny : AccessControlType.Allow;
        var a = new MutexAccessRule("label", MutexRights.Modify, mode);
        var b = new MutexAccessRule(id, MutexRights.Synchronize, mode);
        var c = new MutexAuditRule(id, MutexRights.ReadPermissions, AuditFlags.Failure);
        var d = new SemaphoreAccessRule("group", SemaphoreRights.Modify, mode);
        var e = new SemaphoreAccessRule(id, SemaphoreRights.FullControl, mode);
        var f = new SemaphoreAuditRule(id, SemaphoreRights.Delete, AuditFlags.Success);
        var g = new EventWaitHandleAccessRule("label", EventWaitHandleRights.Modify, mode);
        var h = new EventWaitHandleAccessRule(id, EventWaitHandleRights.Delete, mode);
        var i = new EventWaitHandleAuditRule(id, EventWaitHandleRights.ReadPermissions, AuditFlags.Failure);
        return (int)a.MutexRights + (int)b.MutexRights + (int)c.MutexRights + (int)d.SemaphoreRights +
            (int)e.SemaphoreRights + (int)f.SemaphoreRights + (int)g.EventWaitHandleRights +
            (int)h.EventWaitHandleRights + (int)i.EventWaitHandleRights + (int)a.AccessControlType;
    }

    public static int FileMask(int x)
    {
        FileSystemRights r = x == 0 ? 0 : x < 0 ? FileSystemRights.FullControl & ~FileSystemRights.DeleteSubdirectoriesAndFiles :
            FileSystemRights.Read | FileSystemRights.Synchronize;
        return (int)new FileSystemAccessRule("test", r, x == 0 ? AccessControlType.Allow : AccessControlType.Deny)
            .FileSystemRights;
    }

    public static int CommonEntry(int x)
    {
        var sid = new SecurityIdentifier("S-1-5-709-11");
        var qualifier = x < 0 ? AceQualifier.AccessDenied : AceQualifier.SystemAudit;
        var flags = AceFlags.ObjectInherit | AceFlags.ContainerInherit | AceFlags.InheritOnly |
            AceFlags.Inherited | AceFlags.FailedAccess;
        byte[] data = new byte[4];
        data[0] = 10;
        data[1] = (byte)(x & 255);
        data[2] = 3;
        data[3] = 8;
        var a = new CommonAce(flags, qualifier, x, sid, x == 0, data);
        int h = (int)a.AceType + (int)a.AceFlags + (int)a.AceQualifier * 131;
        h += (a.IsInherited ? 1 : 0) + (a.IsCallback ? 2 : 0) + (int)a.PropagationFlags * 5 +
            (int)a.InheritanceFlags * 7 + (int)a.AuditFlags * 11;
        h += a.OpaqueLength + a.GetOpaque()[1] + a.BinaryLength + CommonAce.MaxOpaqueLength(x < 0);
        h = unchecked(h * 31 + a.AccessMask + a.SecurityIdentifier.BinaryLength);
        a.SetOpaque(null);
        a.AceFlags = AceFlags.None;
        a.AccessMask = 21;
        a.SecurityIdentifier = new SecurityIdentifier("S-1-5-413");
        return unchecked(h * 31 + a.BinaryLength + a.AccessMask * 7 + a.SecurityIdentifier.BinaryLength);
    }

    public static int CompoundEntry(int x)
    {
        var a = new CompoundAce(AceFlags.ContainerInherit, x, CompoundAceType.Impersonation,
            new SecurityIdentifier("S-1-5-81-14"));
        a.CompoundAceType = (CompoundAceType)(x & 3);
        byte[] buffer = new byte[a.BinaryLength + 5];
        a.GetBinaryForm(buffer, 3);
        var b = GenericAce.CreateFromBinaryForm(buffer, 3);
        return unchecked((int)a.CompoundAceType + (int)b.AceType * 31 + b.GetHashCode() +
            (b.Equals(a) ? 1 : 0) + (b == a ? 4 : 0));
    }

    public static int CustomEntry(int x)
    {
        byte[] payload = new byte[4];
        payload[0] = 4;
        payload[1] = (byte)(x & 255);
        payload[2] = 2;
        payload[3] = 1;
        var a = new CustomAce((AceType)43, AceFlags.SuccessfulAccess, payload);
        var b = a.Copy();
        int h = a.OpaqueLength + a.BinaryLength + CustomAce.MaxOpaqueLength;
        h += a == b ? 1 : 0;
        payload[0] = (byte)(x & 255);
        h += a != b ? 10 : 20;
        h = unchecked(h * 31 + a.GetOpaque()[0] + b.GetHashCode());
        a.SetOpaque(null);
        return unchecked(h * 31 + a.BinaryLength + (a.GetOpaque() == null ? 1 : 0));
    }

    public static int EntryRoundtrip(int x)
    {
        var sid = new SecurityIdentifier("S-1-5-888-9");
        byte[] dataIn = new byte[4];
        dataIn[0] = (byte)(x & 255);
        dataIn[3] = 4;
        GenericAce source = x < 0 ? new CommonAce(AceFlags.InheritOnly, AceQualifier.SystemAlarm,
            66, sid, true, dataIn) : new CustomAce((AceType)100, AceFlags.Inherited, null);
        var data = new byte[source.BinaryLength + 2];
        source.GetBinaryForm(data, 1);
        var copy = GenericAce.CreateFromBinaryForm(data, 1);
        int h = (copy == source ? 1 : 0) + (copy != source ? 2 : 0) + (int)copy.AceType;
        for (int i = 0; i < data.Length; ++i) h = unchecked(h * 31 + data[i]);
        return h;
    }

    public static int EntryErrors(int x)
    {
        try
        {
            var sid = new SecurityIdentifier("S-1-5-672");
            if (x == 0) return new CustomAce((AceType)1, 0, null).BinaryLength;
            if (x == 1) return new CommonAce(0, (AceQualifier)9, 99, sid, true, null).BinaryLength;
            if (x == -1) return new CompoundAce(0, 123, 0, null).BinaryLength;
            if (x < 0) return new CustomAce((AceType)45, 0, new byte[3]).BinaryLength;
            return GenericAce.CreateFromBinaryForm(new byte[4], 0).BinaryLength;
        }
        catch (ArgumentNullException e) { return HashText(e.ParamName); }
        catch (ArgumentOutOfRangeException e) { return 1 + HashText(e.ParamName); }
        catch (ArgumentException e) { return 2 + HashText(e.ParamName); }
    }

    public static int InitializedPayload(int x)
    {
        byte[] data = { 7, 8, 9, 11 };
        var sid = new SecurityIdentifier("S-1-5-301");
        GenericAce a = x < 0 ? new CommonAce(AceFlags.ObjectInherit, AceQualifier.AccessAllowed,
            35, sid, true, data) : new CustomAce((AceType)87, AceFlags.ContainerInherit, data);
        var b = a.Copy();
        data[0] = (byte)(x & 255);
        var bytes = new byte[b.BinaryLength];
        b.GetBinaryForm(bytes, 0);
        return (a == b ? 1 : 2) + bytes[bytes.Length - 4] + bytes[bytes.Length - 1] * 100;
    }

    public static int AccessErrors(int x)
    {
        try
        {
            var id = new NTAccount("test");
            if (x == 0) return (int)new RegistryAccessRule(id, 0, 0).RegistryRights;
            if (x == 1) return (int)new FileSystemAccessRule(id, (FileSystemRights)(-1), 0).FileSystemRights;
            if (x == -1) return (int)new MutexAccessRule(id, MutexRights.Modify, (AccessControlType)x).MutexRights;
            if (x < 0) return (int)new RegistryAccessRule(id, RegistryRights.QueryValues,
                (InheritanceFlags)x, 0, 0).RegistryRights;
            return (int)new RegistryAccessRule(id, RegistryRights.QueryValues, 0, (PropagationFlags)x, 0).RegistryRights;
        }
        catch (ArgumentOutOfRangeException ex) { return HashText(ex.ParamName); }
        catch (ArgumentException ex) { return 1 + HashText(ex.ParamName); }
    }

    public static int AuditErrors(int x)
    {
        try
        {
            IdentityReference id = x == 1 ? null : new NTAccount("test");
            return (int)new FileSystemAuditRule(id, FileSystemRights.Read, (AuditFlags)x).FileSystemRights;
        }
        catch (ArgumentNullException ex) { return HashText(ex.ParamName); }
        catch (ArgumentOutOfRangeException ex) { return 1 + HashText(ex.ParamName); }
        catch (ArgumentException ex) { return 2 + HashText(ex.ParamName); }
    }
}

#pragma warning restore CA1416
