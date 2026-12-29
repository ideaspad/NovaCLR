using System;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;

public static class X509Values32Cases
{
    public static int OidProperties(int x)
    {
        var id = new Oid();
        id.Value = x < 0 ? "1.2.3.43" : "1.2.3.44";
        id.FriendlyName = x == 0 ? "Zero" : "Nonzero";
        var copy = new Oid(id);
        return copy.Value[7] + copy.FriendlyName.Length * 100 + (copy == id ? 1 : 0);
    }

    public static int OidNames(int x)
    {
        var id = new Oid(x < 0 ? "CN" : "OU");
        var value = Oid.FromOidValue(id.Value, OidGroup.All);
        var name = Oid.FromFriendlyName(value.FriendlyName, OidGroup.Attribute);
        return name.Value.Length * 100 + name.FriendlyName[0] + (name.Value == id.Value ? x : 0);
    }

    public static int OidProtection(int x)
    {
        var id = new Oid("1.2.3", "Label");
        try
        {
            if (x < 0) id.Value = "1.2.4";
            else id.FriendlyName = "Other";
            return 0;
        }
        catch (PlatformNotSupportedException)
        {
            return id.Value[4] + id.FriendlyName.Length * 100;
        }
    }

    public static int OidLookupFailure(int x)
    {
        try
        {
            var id = Oid.FromOidValue(x == 0 ? "2.5.4.3" : "1.2.3.45678", OidGroup.All);
            return id.FriendlyName.Length;
        }
        catch (CryptographicException)
        {
            return ~x;
        }
    }

    public static int DataCopies(int x)
    {
        var raw = new byte[4];
        raw[1] = unchecked((byte)x);
        raw[3] = 253;
        var id = new Oid("1.2.3.4", "Synthetic");
        var data = new AsnEncodedData(id, raw);
        raw[1] = 228;
        var copy = new AsnEncodedData(data);
        data.RawData[1] = 97;
        return copy.RawData[1] * 100 + data.RawData[1] + (copy.Oid == id ? 1 : 0)
            + (copy.RawData == data.RawData ? 100000 : 0);
    }

    public static int DataUpdate(int x)
    {
        var data = new AsnEncodedData(new byte[1]);
        var raw = new byte[2];
        raw[0] = unchecked((byte)x);
        raw[1] = 219;
        var other = new AsnEncodedData("1.2.3.4", raw);
        data.CopyFrom(other);
        other.RawData = new byte[1];
        data.Oid = new Oid("1.2.3.5");
        var text = data.Format(x < 0);
        return data.Oid.Value[6] + data.RawData.Length * 100 + text[0] * 1000 + text[4];
    }

    public static int DataExceptions(int x)
    {
        var data = new AsnEncodedData(new byte[1]);
        try
        {
            if (x < 0) data.CopyFrom(null);
            else data.RawData = null;
            return -1;
        }
        catch (ArgumentNullException error)
        {
            return error.ParamName.Length + data.RawData.Length;
        }
    }

    public static int OidList(int x)
    {
        var ids = new OidCollection();
        var id = new Oid("CN");
        int score = ids.Add(id);
        score += ids.Add(new Oid(x < 0 ? "1.2.3.4" : "1.2.3.5")) * 100;
        var array = new Oid[3];
        array[0] = ids[1];
        ids.CopyTo(array, 1);
        return score + ids.Count * 1000 + array[0].Value[6] + array.Length * 10
            + (array[1] == ids["CN"] ? 1 : 0) + (ids.IsSynchronized ? 1 : 0);
    }

    public static int OidIteration(int x)
    {
        var ids = new OidCollection();
        ids.Add(new Oid(x < 0 ? "O" : "CN"));
        var iterator = ids.GetEnumerator();
        int score = 0;
        while (iterator.MoveNext()) score += iterator.Current.Value.Length;
        ids.Add(new Oid("1.2.3.4"));
        if (iterator.MoveNext()) score += iterator.Current.Value.Length * 100;
        iterator.Reset();
        if (iterator.MoveNext()) score += iterator.Current.FriendlyName.Length * 10;
        return score;
    }

    public static int DataList(int x)
    {
        var first = new AsnEncodedData(new byte[2]);
        var data = new AsnEncodedDataCollection(first);
        var second = new AsnEncodedData(new byte[(x & 3) + 1]);
        int score = data.Add(second);
        data.Remove(first);
        var array = new AsnEncodedData[2];
        data.CopyTo(array, 1);
        return score + array[1].RawData.Length * 10 + data.Count * 100
            + (data.IsSynchronized ? 1 : 0) + (array[1] == data[0] ? 1000 : 0);
    }

    public static int DataIteration(int x)
    {
        var data = new AsnEncodedDataCollection();
        data.Add(new AsnEncodedData(new byte[1]));
        data.Add(new AsnEncodedData(new byte[(x & 7) + 1]));
        var iterator = data.GetEnumerator();
        int score = 0;
        while (iterator.MoveNext()) score = score * 10 + iterator.Current.RawData.Length;
        iterator.Reset();
        return score * 100 + (iterator.MoveNext() ? iterator.Current.RawData.Length : 0);
    }

    public static int ExtensionCopy(int x)
    {
        var raw = new byte[2];
        raw[1] = unchecked((byte)x);
        var source = new AsnEncodedData("1.2.3.44", raw);
        var ext = new X509Extension(source, x < 0);
        var copy = new X509Extension("1.2.3.45", raw, false);
        copy.CopyFrom(ext);
        ext.RawData[1] = 19;
        ext.Critical = !ext.Critical;
        return copy.RawData[1] * 100 + copy.Oid.Value[7] + (copy.Critical ? 1 : 0)
            + (copy.Oid == source.Oid ? 100000 : 0);
    }

    public static int ExtensionList(int x)
    {
        var list = new X509ExtensionCollection();
        var ext = new X509Extension(new Oid("1.2.3.5"), new byte[(x & 3) + 1], x < 0);
        int score = list.Add(ext);
        score += list.Add(new X509BasicConstraintsExtension()) * 10;
        var array = new X509Extension[2];
        list.CopyTo(array, 0);
        return score + list.Count * 100 + list[0].RawData.Length * 1000 + (list.IsSynchronized ? 1 : 0)
            + (list["1.2.3.5"] == array[0] ? 1 : 0) + (list["2.5.29.19"] == array[1] ? 2 : 0);
    }

    public static int ExtensionIteration(int x)
    {
        var list = new X509ExtensionCollection();
        list.Add(new X509Extension("1.2.3", new byte[2], x < 0));
        list.Add(new X509BasicConstraintsExtension(true, true, x & 255, true));
        var iterator = list.GetEnumerator();
        int score = 0;
        while (iterator.MoveNext()) score = score * 10 + iterator.Current.RawData.Length;
        iterator.Reset();
        return score * 10 + (iterator.MoveNext() && iterator.Current.Critical ? 1 : 0);
    }

    public static int CollectionErrors(int x)
    {
        var list = new OidCollection();
        list.Add(new Oid("CN"));
        try
        {
            return x < 0 ? list[-1].Value.Length : list.GetEnumerator().Current.Value.Length;
        }
        catch (ArgumentOutOfRangeException error)
        {
            return error.ParamName.Length;
        }
    }

    public static int BasicConstraints(int x)
    {
        var basic = new X509BasicConstraintsExtension(x < 0, x != 0, x & int.MaxValue, x >= 0);
        var wrapped = new X509BasicConstraintsExtension(new AsnEncodedData(basic.RawData), !basic.Critical);
        return (wrapped.CertificateAuthority ? 1 : 0) + (wrapped.HasPathLengthConstraint ? 2 : 0)
            + (wrapped.Critical ? 4 : 0) + unchecked(wrapped.PathLengthConstraint * 31)
            + wrapped.RawData.Length * 100 + wrapped.Oid.Value[8];
    }

    public static int EndEntity(int x)
    {
        var basic = X509BasicConstraintsExtension.CreateForEndEntity(x < 0);
        return basic.RawData[0] + basic.RawData.Length * 100 + (basic.Critical ? 1 : 0)
            + (basic.HasPathLengthConstraint ? 2 : 0) + (basic.CertificateAuthority ? 4 : 0);
    }

    public static int InvalidPath(int x)
    {
        try
        {
            var constraints = new X509BasicConstraintsExtension(true, x != 0, -1, true);
            return constraints.RawData.Length;
        }
        catch (ArgumentOutOfRangeException error)
        {
            return error.ParamName.Length;
        }
    }

    public static int InvalidSequence(int x)
    {
        var raw = new byte[3];
        raw[0] = 48;
        raw[1] = (byte)(x & 127);
        raw[2] = 2;
        var ext = new X509BasicConstraintsExtension(new AsnEncodedData(raw), true);
        try
        {
            return ext.PathLengthConstraint;
        }
        catch (CryptographicException)
        {
            return x ^ ext.RawData.Length;
        }
    }

    public static int KeyUsageData(int x)
    {
        var flags = (X509KeyUsageFlags)(x & 0x8081);
        var usage = new X509KeyUsageExtension(flags, x < 0);
        var other = new X509KeyUsageExtension(new AsnEncodedData(usage.RawData), true);
        var empty = new X509KeyUsageExtension();
        return (int)other.KeyUsages + 100000 * usage.RawData[2] + empty.RawData.Length + (int)empty.KeyUsages;
    }

    public static int EnhancedUsage(int x)
    {
        var input = new OidCollection();
        input.Add(new Oid("1.2.3.257"));
        if (x != 0) input.Add(new Oid("2.999.17.42.128"));
        var ext = new X509EnhancedKeyUsageExtension(input, x < 0);
        var other = new X509EnhancedKeyUsageExtension(new AsnEncodedData(ext), true);
        var output = other.EnhancedKeyUsages;
        int score = output[output.Count - 1].Value.Length * 100 + (output[0] == input[0] ? 1 : 0);
        output.Add(new Oid("1.2.3"));
        return score + other.EnhancedKeyUsages.Count * 1000 + other.RawData.Length
            + new X509EnhancedKeyUsageExtension().EnhancedKeyUsages.Count;
    }

    public static int SyntheticIdentifier(int x)
    {
        var raw = new byte[3];
        raw[0] = 172;
        raw[1] = unchecked((byte)x);
        raw[2] = 45;
        var ext = new X509SubjectKeyIdentifierExtension(raw, true);
        var other = new X509SubjectKeyIdentifierExtension(new AsnEncodedData(ext), false);
        var text = new X509SubjectKeyIdentifierExtension(x < 0 ? "aC ff 2D" : "ac002d", false);
        var empty = new X509SubjectKeyIdentifierExtension();
        return (ext.SubjectKeyIdentifier == text.SubjectKeyIdentifier ? 1 : 0)
            + other.SubjectKeyIdentifier[3] * 100 + ext.RawData.Length + (empty.SubjectKeyIdentifier == null ? 10 : 0);
    }

    public static int DistinguishedName(int x)
    {
        var input = x < 0 ? "CN=\"A, B\",O=Lab,C=US" : "CN=Sample, OU=Workspace, C=US";
        var name = new X500DistinguishedName(input);
        var copy = new X500DistinguishedName(name);
        var raw = new X500DistinguishedName(name.RawData);
        return unchecked(HashText(name.Name) + 11 * HashText(copy.Decode(X500DistinguishedNameFlags.UseSemicolons))
            + 17 * HashText(raw.Name) + 23 * HashText(raw.Format(x < 0)) + name.RawData.Length);
    }

    public static int NameOrdering(int x)
    {
        var flags = x < 0 ? X500DistinguishedNameFlags.None :
            X500DistinguishedNameFlags.Reversed | X500DistinguishedNameFlags.ForceUTF8Encoding;
        var name = new X500DistinguishedName("CN=Ren\u00e9, O=Lab + OU=Two, C=US", flags);
        var data = new X500DistinguishedName(new AsnEncodedData(name));
        var decoded = data.Decode(X500DistinguishedNameFlags.UseNewLines | X500DistinguishedNameFlags.DoNotUsePlusSign);
        return unchecked(HashText(decoded) + HashText(data.Name) * 31 + name.RawData.Length * 17 + name.RawData[11]);
    }

    public static int NameBuilder(int x)
    {
        var builder = new X500DistinguishedNameBuilder();
        builder.AddCommonName(x < 0 ? "B, C" : "A");
        builder.AddCountryOrRegion(x == 0 ? "us" : "cn");
        builder.AddEmailAddress("sample@example.invalid");
        builder.AddDomainComponent("invalid");
        builder.AddOrganizationName("Synthetic");
        var first = builder.Build();
        builder.AddOrganizationalUnitName("Unit");
        builder.AddStateOrProvinceName("State");
        builder.AddLocalityName("City");
        var second = builder.Build();
        return unchecked(HashText(first.Name) + 7 * HashText(second.Name) + second.RawData.Length * 100
            + second.RawData[1] + 13 * HashText(second.Format(true)));
    }

    public static int NameErrors(int x)
    {
        var builder = new X500DistinguishedNameBuilder();
        try
        {
            if (x < 0) builder.AddCountryOrRegion("12");
            else if (x == 0) builder.AddOrganizationName(null);
            else builder.AddEmailAddress("n\u00e4me");
            return 0;
        }
        catch (ArgumentException error)
        {
            return error.ParamName.Length + builder.Build().RawData.Length * 100;
        }
    }

    public static int NameSyntax(int x)
    {
        try
        {
            var name = new X500DistinguishedName(x == 0 ? "CN=X" : "invalid");
            return name.Name.Length;
        }
        catch (CryptographicException)
        {
            return x ^ 33;
        }
    }

    public static int ExtensionCache(int x)
    {
        var basic = new X509BasicConstraintsExtension(true, true, 2, true);
        basic.RawData[7] = (byte)(x & 127);
        int path = basic.PathLengthConstraint;
        basic.RawData[7] = 49;
        int cached = basic.PathLengthConstraint;
        basic.CopyFrom(new X509BasicConstraintsExtension(false, true, 31, true));
        return path * 10000 + cached * 100 + basic.PathLengthConstraint;
    }

    public static int EnhancedReferences(int x)
    {
        var input = new OidCollection();
        input.Add(new Oid(x < 0 ? "1.2.3" : "2.999.45"));
        var ext = new X509EnhancedKeyUsageExtension(input, false);
        var first = ext.EnhancedKeyUsages;
        var next = ext.EnhancedKeyUsages;
        return (first == next ? 1 : 0) + (first[0] == next[0] ? 2 : 0)
            + (input[0] == next[0] ? 4 : 0) + next[0].Value.Length * 100;
    }

    public static int CopyTypeErrors(int x)
    {
        var ext = new X509Extension("1.2.3", new byte[1], false);
        try
        {
            if (x < 0) ext.CopyFrom(null);
            else ext.CopyFrom(new AsnEncodedData(new byte[2]));
            return -1;
        }
        catch (ArgumentNullException error)
        {
            return error.ParamName.Length;
        }
        catch (ArgumentException)
        {
            return ext.RawData.Length;
        }
    }

    public static int CopyBounds(int x)
    {
        var ids = new OidCollection();
        ids.Add(new Oid("CN"));
        ids.Add(new Oid("O"));
        try
        {
            ids.CopyTo(new Oid[1], x);
            return -1;
        }
        catch (ArgumentException error)
        {
            return HashText(error.ParamName);
        }
    }

    public static int SyntheticFormatting(int x)
    {
        var basic = new X509BasicConstraintsExtension(x < 0, x != 0, x & 255, false);
        var identifier = new X509SubjectKeyIdentifierExtension(x < 0 ? "12AB" : "ff3e", true);
        return unchecked(HashText(basic.Format(x < 0)) + 31 * HashText(identifier.Format(x >= 0)));
    }

    public static int ReadOnlyData(int x)
    {
        var raw = new byte[4];
        raw[0] = 99;
        raw[1] = unchecked((byte)x);
        raw[2] = 3;
        raw[3] = 100;
        ReadOnlySpan<byte> source = raw;
        var span = source.Slice(1, 2);
        var data = new AsnEncodedData(span);
        var byNumber = new AsnEncodedData("1.2.3", span);
        var byObject = new AsnEncodedData(new Oid("CN"), span);
        raw[1] = 104;
        return data.RawData[0] + 10 * byNumber.RawData.Length + 100 * byObject.RawData[1]
            + 1000 * byObject.Oid.Value[6] + 100000 * byNumber.RawData[0];
    }

    public static int ReadOnlyName(int x)
    {
        var original = new X500DistinguishedName(x < 0 ? "OU=Sample" : "CN=Sample");
        ReadOnlySpan<byte> span = original.RawData;
        var copy = new X500DistinguishedName(span);
        original.RawData[0] = 0;
        return HashText(copy.Name);
    }

    public static int ReadOnlyExtensions(int x)
    {
        var raw = new byte[3];
        raw[1] = unchecked((byte)x);
        raw[2] = 103;
        ReadOnlySpan<byte> source = raw;
        var span = source.Slice(1, 2);
        var literal = new X509Extension("1.2.3", span, x < 0);
        var byId = new X509Extension(new Oid("1.2.3.4"), span, false);
        var field = new X509SubjectKeyIdentifierExtension(span, true);
        raw[1] = 5;
        return literal.RawData[0] + 1000 * byId.RawData[0] + 1000000 * field.SubjectKeyIdentifier[1]
            + (literal.Critical ? 1 : 0);
    }

    private static int HashText(string text)
    {
        int result = 0;
        for (int i = 0; i < text.Length; ++i) result = unchecked(result * 31 + text[i]);
        return result;
    }
}
