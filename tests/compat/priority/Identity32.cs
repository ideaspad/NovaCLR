using System;
using System.Security.Claims;
using System.Security.Principal;

// Local records only. None of the cases reads the current principal.
public static class Identity32Cases
{
    public static int ClaimDefaults(int x)
    {
        var a = new Claim("kind", "content");
        var b = new Claim("other", "v", "");
        var c = new Claim("third", "", "custom", "issuer");
        var d = new Claim("", "four", null, "source", "origin");
        int flags = (a.Type == "kind" && a.Value == "content" ? 1 : 0)
            | (a.Subject == null && a.Issuer == "LOCAL AUTHORITY" ? 2 : 0)
            | (b.ValueType == "http://www.w3.org/2001/XMLSchema#string" ? 4 : 0)
            | (c.ValueType == "custom" && c.OriginalIssuer == "issuer" ? 8 : 0)
            | (d.Issuer == "source" && d.OriginalIssuer == "origin" ? 16 : 0)
            | (a.ToString() == "kind: content" ? 32 : 0);
        return x ^ flags;
    }

    public static int SubjectAndClone(int x)
    {
        var a = new ClaimsIdentity("source");
        var b = new ClaimsIdentity();
        var c = new Claim("type", "value", "string", "", null, a);
        var free = c.Clone();
        var owned = c.Clone(b);
        int flags = (free.Subject == null && free != c ? 1 : 0)
            | (owned.Subject == b && c.Subject == a ? 2 : 0)
            | (owned.Type == c.Type && owned.Issuer == c.Issuer ? 4 : 0);
        a.AddClaim(c);
        b.AddClaim(c);
        if (a.FindFirst("TYPE") == c) flags |= 8;
        if (b.FindFirst("type") != c && b.FindFirst("type").Subject == b) flags |= 16;
        if (!b.TryRemoveClaim(c) && a.TryRemoveClaim(c)) flags |= 32;
        b.RemoveClaim(b.FindFirst("type"));
        return x ^ flags ^ (b.FindFirst("type") == null ? 64 : 0);
    }

    public static int IdentityMetadata(int x)
    {
        var id = new ClaimsIdentity("local", "display", "group");
        id.Label = "sample";
        id.AddClaim(new Claim("DISPLAY", "Alice"));
        id.AddClaim(new Claim("display", "Bob"));
        id.AddClaim(new Claim("GROUP", "Editor"));
        var copy = new ClaimsIdentity((IIdentity)id);
        var clone = id.Clone();
        id.Label = "different";
        id.RemoveClaim(id.FindFirst("display"));
        int flags = (id.IsAuthenticated && id.AuthenticationType == "local" ? 1 : 0)
            | (id.Name == "Bob" && copy.Name == "Alice" && clone.Name == "Alice" ? 2 : 0)
            | (copy.NameClaimType == "display" && copy.RoleClaimType == "group" ? 4 : 0)
            | (copy.Label == "sample" && clone.Label == "sample" ? 8 : 0)
            | (id.HasClaim("group", "Editor") && !id.HasClaim("group", "editor") ? 16 : 0)
            | (copy.FindFirst("group").Subject == copy ? 32 : 0);
        return flags ^ x;
    }

    public static int ActorChain(int x)
    {
        var first = new ClaimsIdentity("one");
        var second = new ClaimsIdentity("two");
        var last = new ClaimsIdentity("three");
        first.Actor = second;
        second.Actor = last;
        var clone = first.Clone();
        int flags = clone.Actor != second && clone.Actor.Actor.AuthenticationType == "three" ? 1 : 0;
        try { last.Actor = first; }
        catch (InvalidOperationException) { flags |= 2; }
        if (last.Actor == null) flags |= 4;
        second.Actor = null;
        if (clone.Actor.Actor != null && first.Actor.Actor == null) flags |= 8;
        return flags ^ x;
    }

    public static int GenericRecords(int x)
    {
        var a = new GenericIdentity("Local");
        var b = new GenericIdentity("", "tag");
        IIdentity id = a;
        IPrincipal p = new GenericPrincipal(id, new[] { "Editors", "Readers" });
        int flags = (id.IsAuthenticated && id.AuthenticationType == "" && id.Name == "Local" ? 1 : 0)
            | (!b.IsAuthenticated && b.AuthenticationType == "tag" ? 2 : 0)
            | (p.Identity == id && p.IsInRole("EDITORS") && !p.IsInRole("owners") ? 4 : 0)
            | (a.Clone().IsAuthenticated && a.Clone().Name == "Local" ? 8 : 0);
        return flags ^ x;
    }

    public static int PrincipalQueries(int x)
    {
        var a = new ClaimsIdentity("local", "name", "role");
        var b = new ClaimsIdentity("next", "kind", "membership");
        a.AddClaim(new Claim("name", "first"));
        b.AddClaim(new Claim("membership", "Editors"));
        var p = new ClaimsPrincipal(a);
        p.AddIdentity(b);
        var copy = new ClaimsPrincipal((IPrincipal)p);
        var clone = p.Clone();
        int flags = (p.Identity == a && clone.Identity == a && copy.Identity == a ? 1 : 0)
            | (p.FindFirst("Membership").Subject == b ? 2 : 0)
            | (p.HasClaim("MEMBERSHIP", "Editors") && !p.HasClaim("membership", "editors") ? 4 : 0)
            | (copy.IsInRole("Editors") && !p.IsInRole("editors") ? 8 : 0);
        b.AddClaim(new Claim("membership", "Writers"));
        if (clone.IsInRole("Writers")) flags |= 16;
        var empty = new ClaimsPrincipal();
        if (empty.Identity == null && empty.FindFirst("name") == null) flags |= 32;
        return flags ^ x;
    }

    public static int RoleSnapshot(int x)
    {
        var id = new GenericIdentity("guest", "demo");
        string[] roles = { "Read", "Write" };
        var p = new GenericPrincipal(id, roles);
        roles[0] = "Changed";
        int flags = (p.Identity == id && p.IsInRole("READ") ? 1 : 0)
            | (!p.IsInRole("Changed") && !p.IsInRole(null) ? 2 : 0)
            | (p.HasClaim(id.RoleClaimType, "Write") && !id.HasClaim(id.RoleClaimType, "Write") ? 4 : 0);
        return flags ^ x;
    }

    public static int DelayedCollections(int x)
    {
        var id = new ClaimsIdentity("primary", "alias", "role");
        var p = new ClaimsPrincipal(id);
        var aliases = id.FindAll("alias");
        var names = p.FindAll("alias");
        var all = id.Claims;
        var identities = p.Identities;
        id.AddClaim(new Claim("ALIAS", "Alpha"));
        id.AddClaim(new Claim("role", "Readers"));
        p.AddIdentity(new ClaimsIdentity("next"));
        var a = new ClaimsIdentity(aliases, "a", "alias", "role");
        var b = new ClaimsIdentity(names, "b");
        var c = new ClaimsIdentity(all);
        var d = new ClaimsPrincipal(identities);
        int flags = (a.Name == "Alpha" && !a.HasClaim("role", "Readers") ? 1 : 0)
            | (b.HasClaim("ALIAS", "Alpha") && b.AuthenticationType == "b" ? 2 : 0)
            | (c.HasClaim("role", "Readers") && c.FindFirst("ALIAS").Subject == c ? 4 : 0)
            | (d.Identity == id && d.IsInRole("Readers") ? 8 : 0);
        var extra = new ClaimsPrincipal();
        extra.AddIdentities(d.Identities);
        var copied = new ClaimsIdentity();
        copied.AddClaims(extra.Claims);
        if (copied.HasClaim("role", "Readers")) flags |= 16;
        return x ^ flags;
    }

    public static int ExplicitComparison(int x)
    {
        var a = new ClaimsIdentity("local", "key", "role");
        a.AddClaim(new Claim("KEY", "Beta"));
        var sensitive = new ClaimsIdentity(null, a.Claims, "only", "key", "role", StringComparison.Ordinal);
        var insensitive = new ClaimsIdentity(null, a.Claims, "", "key", "role", StringComparison.OrdinalIgnoreCase);
        var copy = new ClaimsIdentity((IIdentity)a, sensitive.Claims);
        var renamed = new ClaimsIdentity((IIdentity)a, null, "second", "user", "roles");
        int flags = (sensitive.Name == null && sensitive.FindFirst("KEY").Value == "Beta" ? 1 : 0)
            | (insensitive.Name == "Beta" && !insensitive.IsAuthenticated ? 2 : 0)
            | (copy.Name == "Beta" && copy.AuthenticationType == "local" ? 4 : 0)
            | (renamed.Name == null && renamed.RoleClaimType == "roles" ? 8 : 0);
        try { _ = new ClaimsIdentity(null, null, null, null, null, StringComparison.CurrentCulture); }
        catch (ArgumentException e) { if (e.ParamName == "stringComparison") flags |= 16; }
        return flags ^ x;
    }

    public static int CollectionErrors(int x)
    {
        var id = new ClaimsIdentity();
        var p = new ClaimsPrincipal();
        int flags = 0;
        try { id.AddClaims(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "claims") flags |= 1; }
        try { p.AddIdentities(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "identities") flags |= 2; }
        try { _ = new ClaimsPrincipal((System.Collections.Generic.IEnumerable<ClaimsIdentity>)null); }
        catch (ArgumentNullException e) { if (e.ParamName == "identities") flags |= 4; }
        id.AddClaim(new Claim("ticket", "sample"));
        try { id.AddClaims(id.Claims); }
        catch (InvalidOperationException) { flags |= 8; }
        id.RemoveClaim(id.FindFirst("ticket"));
        if (id.HasClaim("ticket", "sample")) flags |= 16;
        return x ^ flags;
    }

    public static int Rejections(int x)
    {
        int flags = 0;
        var id = new ClaimsIdentity();
        try { _ = new Claim((string)null, "value"); }
        catch (ArgumentNullException e) { if (e.ParamName == "type") flags |= 1; }
        try { _ = new GenericIdentity(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "name") flags |= 2; }
        try { id.AddClaim(null); }
        catch (ArgumentNullException e) { if (e.ParamName == "claim") flags |= 4; }
        try { id.RemoveClaim(null); }
        catch (InvalidOperationException) { flags |= 8; }
        try { _ = new ClaimsPrincipal((IIdentity)null); }
        catch (ArgumentNullException e) { if (e.ParamName == "identity") flags |= 16; }
        return flags ^ x;
    }
}
