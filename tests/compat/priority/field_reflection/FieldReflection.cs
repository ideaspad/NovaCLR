using System;
using System.Reflection;

public enum LocalColor : int
{
    None = 0,
    Red = 3,
    Green = 7,
    Blue = 11,
}

public class LocalBox
{
    public int Id;
    public string Label;

    public LocalBox(int id, string label)
    {
        Id = id;
        Label = label;
    }
}

public class LocalBase
{
    public int BaseInst;
    protected int BaseProt;
    internal int BaseInternal;
    protected internal int BaseFamOrAssem;
    private protected int BaseFamAndAssem;
    private int BasePriv;
    public readonly int BaseRo;
    public int Shadow;
    public int CaseA;
    public int casea;

    public static int BaseStatic = 31;
    private static int BasePrivStatic = 37;
    public const int BaseConst = 43;

    public LocalBase(int v)
    {
        BaseInst = v;
        BaseProt = v + 1;
        BaseInternal = v + 2;
        BaseFamOrAssem = v + 3;
        BaseFamAndAssem = v + 4;
        BasePriv = v + 5;
        BaseRo = v + 6;
        Shadow = v + 7;
        CaseA = v + 8;
        casea = v + 9;
    }

    public int ReadBasePriv() => BasePriv;
    public static int ReadBasePrivStatic() => BasePrivStatic;
}

public class LocalDerived : LocalBase
{
    public new int Shadow;
    public bool Flag;
    public char Ch;
    public sbyte S8;
    public byte U8;
    public short I16;
    public ushort U16;
    public int I32;
    public uint U32;
    public long I64;
    public ulong U64;
    public float F32;
    public double F64;
    public string Text;
    public LocalBox Box;
    public readonly int InstRo;
    private int DerivedPriv;

    public const bool C_Bool = true;
    public const char C_Char = 'Z';
    public const sbyte C_S8 = -12;
    public const byte C_U8 = 205;
    public const short C_I16 = -321;
    public const ushort C_U16 = 54321;
    public const int C_I32 = -123456;
    public const uint C_U32 = 3000000001u;
    public const long C_I64 = -900000000001L;
    public const ulong C_U64 = 12000000000001UL;
    public const float C_F32 = 3.25f;
    public const double C_F64 = -6.75;
    public const string C_Str = "hello-const";
    public const string C_NullStr = null;
    public const LocalColor C_Color = LocalColor.Green;
    private const int C_PrivConst = 999;

    public LocalDerived(int v) : base(v)
    {
        Shadow = v + 100;
        Flag = true;
        Ch = 'K';
        S8 = -7;
        U8 = 19;
        I16 = -300;
        U16 = 40000;
        I32 = v;
        U32 = 2500000000u;
        I64 = -7000000000L;
        U64 = 9000000000UL;
        F32 = 1.5f;
        F64 = 2.25;
        Text = "init-text";
        Box = new LocalBox(v, "init-box");
        InstRo = 777;
        DerivedPriv = 888;
    }

    public int ReadDerivedPriv() => DerivedPriv;
    public static int ReadPrivConst() => C_PrivConst;
}

public class EmptyFieldsClass
{
    public EmptyFieldsClass() { }
}

public class LocalLazyStatics
{
    public static int InitHits;
    public static int LiveInt;
    public static readonly int StaticRo;
    private static int PrivStatic;
    internal static int InternalStatic;
    public static long LiveLong;
    public static double LiveDouble;
    public static float LiveFloat;
    public static readonly bool RoBool;
    public static readonly char RoChar;
    public static readonly byte RoByte;
    public static string LiveText;
    public static object LiveObj;
    public static LocalBox LiveBox;

    static LocalLazyStatics()
    {
        InitHits++;
        LiveInt = 55;
        StaticRo = 77;
        PrivStatic = 88;
        InternalStatic = 99;
        LiveLong = 5000000005L;
        LiveDouble = 4.5;
        LiveFloat = 2.5f;
        RoBool = true;
        RoChar = 'M';
        RoByte = 42;
        LiveText = "lazy-init";
        LiveObj = null;
        LiveBox = new LocalBox(1, "lazy-box");
    }

    public static int ReadPrivStatic() => PrivStatic;
}

public class LocalDerivedFromEast : EastFields.RemoteBase
{
    public new int Shadow;
    public int LocalExtra;

    public LocalDerivedFromEast(int v)
        : base(v, v + 10, v + 20, v + 30, "cross-tag", v + 40)
    {
        Shadow = v + 400;
        LocalExtra = v + 500;
    }
}

public static class FieldReflection
{
    private const BindingFlags PubInst = BindingFlags.Public | BindingFlags.Instance;
    private const BindingFlags PubStat = BindingFlags.Public | BindingFlags.Static;
    private const BindingFlags AllInst = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance;
    private const BindingFlags AllStat = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static;

    private static int Bit(bool ok, int shift) => ok ? (1 << shift) : 0;

    public static int SearchAndBindingFlags(int x)
    {
        int m = 0;
        Type tb = typeof(LocalBase);
        Type td = typeof(LocalDerived);

        // 0: default GetField finds public instance & declared public static
        FieldInfo fBaseInst = td.GetField("BaseInst");
        FieldInfo fBaseStaticNoFlat = td.GetField("BaseStatic");
        FieldInfo fBaseStaticFlat = td.GetField("BaseStatic", PubStat | BindingFlags.FlattenHierarchy);
        m |= Bit(fBaseInst != null && fBaseStaticNoFlat == null && fBaseStaticFlat != null, 0);

        // 1: DeclaredOnly excludes inherited fields
        m |= Bit(td.GetField("BaseInst", PubInst | BindingFlags.DeclaredOnly) == null &&
                 td.GetField("I32", PubInst | BindingFlags.DeclaredOnly) != null, 1);

        // 2: NonPublic finds private on declaring type, protected/internal on derived, NEVER inherited private
        m |= Bit(tb.GetField("BasePriv", BindingFlags.NonPublic | BindingFlags.Instance) != null &&
                 td.GetField("BasePriv", BindingFlags.NonPublic | BindingFlags.Instance) == null &&
                 td.GetField("BaseProt", BindingFlags.NonPublic | BindingFlags.Instance) != null &&
                 td.GetField("BaseInternal", BindingFlags.NonPublic | BindingFlags.Instance) != null &&
                 td.GetField("BasePrivStatic", BindingFlags.NonPublic | BindingFlags.Static | BindingFlags.FlattenHierarchy) == null, 2);

        // 3: Shadowing resolved by GetField to derived; GetFields returns both!
        FieldInfo fShadow = td.GetField("Shadow");
        FieldInfo[] pubInstFields = td.GetFields(PubInst);
        int shadowCount = 0;
        bool sawBaseShadow = false, sawDerivedShadow = false;
        for (int i = 0; i < pubInstFields.Length; i++)
        {
            if (pubInstFields[i].Name == "Shadow")
            {
                shadowCount++;
                if (pubInstFields[i].DeclaringType == tb) sawBaseShadow = true;
                if (pubInstFields[i].DeclaringType == td) sawDerivedShadow = true;
            }
        }
        m |= Bit(fShadow != null && fShadow.DeclaringType == td && shadowCount == 2 && sawBaseShadow && sawDerivedShadow, 3);

        // 4: IgnoreCase match on unambiguous field
        FieldInfo fIgnore = td.GetField("baseinst", PubInst | BindingFlags.IgnoreCase);
        m |= Bit(fIgnore != null && fIgnore.Name == "BaseInst", 4);

        // 5: IgnoreCase AmbiguousMatchException on declaring type
        bool ambigBase = false;
        try { _ = tb.GetField("CASEA", PubInst | BindingFlags.IgnoreCase); }
        catch (AmbiguousMatchException) { ambigBase = true; }
        m |= Bit(ambigBase, 5);

        // 6: IgnoreCase AmbiguousMatchException on inherited colliding fields
        bool ambigDerived = false;
        try { _ = td.GetField("casea", PubInst | BindingFlags.IgnoreCase); }
        catch (AmbiguousMatchException) { ambigDerived = true; }
        m |= Bit(ambigDerived, 6);

        // 7: GetField(null) and GetField(null, flags) throw ArgumentNullException
        bool null1 = false, null2 = false;
        try { _ = td.GetField(null); } catch (ArgumentNullException) { null1 = true; }
        try { _ = td.GetField(null, PubInst); } catch (ArgumentNullException) { null2 = true; }
        m |= Bit(null1 && null2, 7);

        // 8: Missing field returns null; empty GetFields returns length 0
        FieldInfo[] empty = typeof(EmptyFieldsClass).GetFields();
        FieldInfo[] emptyFlags = typeof(EmptyFieldsClass).GetFields(PubStat | BindingFlags.DeclaredOnly);
        m |= Bit(td.GetField("NoSuchField") == null && empty != null && empty.Length == 0 && emptyFlags.Length == 0, 8);

        // 9: GetFields() default vs FlattenHierarchy count check
        FieldInfo[] defFields = td.GetFields();
        FieldInfo[] flatFields = td.GetFields(PubInst | PubStat | BindingFlags.FlattenHierarchy);
        bool hasBaseConstDef = false, hasBaseConstFlat = false;
        for (int i = 0; i < defFields.Length; i++)
            if (defFields[i].Name == "BaseConst") hasBaseConstDef = true;
        for (int i = 0; i < flatFields.Length; i++)
            if (flatFields[i].Name == "BaseConst") hasBaseConstFlat = true;
        m |= Bit(!hasBaseConstDef && hasBaseConstFlat && flatFields.Length == defFields.Length + 2, 9);

        return m ^ x;
    }

    public static int FieldMetadataAndEquality(int x)
    {
        int m = 0;
        Type tb = typeof(LocalBase);
        Type td = typeof(LocalDerived);

        FieldInfo fPub = tb.GetField("BaseInst");
        FieldInfo fProt = tb.GetField("BaseProt", AllInst);
        FieldInfo fInt = tb.GetField("BaseInternal", AllInst);
        FieldInfo fFamOr = tb.GetField("BaseFamOrAssem", AllInst);
        FieldInfo fFamAnd = tb.GetField("BaseFamAndAssem", AllInst);
        FieldInfo fPriv = tb.GetField("BasePriv", AllInst);
        FieldInfo fRo = tb.GetField("BaseRo");
        FieldInfo fStat = tb.GetField("BaseStatic");
        FieldInfo fLit = td.GetField("C_I32");

        // 0: visibility booleans
        m |= Bit(fPub.IsPublic && !fPub.IsPrivate && !fPub.IsFamily && !fPub.IsAssembly &&
                 fProt.IsFamily && !fProt.IsPublic &&
                 fInt.IsAssembly && !fInt.IsPublic &&
                 fFamOr.IsFamilyOrAssembly && fFamAnd.IsFamilyAndAssembly &&
                 fPriv.IsPrivate && !fPriv.IsPublic, 0);

        // 1: IsStatic / IsInitOnly / IsLiteral / IsSpecialName / MemberType / Attributes
        m |= Bit(!fPub.IsStatic && !fPub.IsInitOnly && !fPub.IsLiteral && !fPub.IsSpecialName &&
                 !fRo.IsStatic && fRo.IsInitOnly && !fRo.IsLiteral &&
                 fStat.IsStatic && !fStat.IsInitOnly && !fStat.IsLiteral &&
                 fLit.IsStatic && !fLit.IsInitOnly && fLit.IsLiteral &&
                 fPub.MemberType == MemberTypes.Field &&
                 (fLit.Attributes & FieldAttributes.Literal) == FieldAttributes.Literal, 1);

        // 2: FieldType across primitives, string, class, enum (literal)
        m |= Bit(fPub.FieldType == typeof(int) &&
                 td.GetField("Text").FieldType == typeof(string) &&
                 td.GetField("Box").FieldType == typeof(LocalBox) &&
                 td.GetField("C_Color").FieldType == typeof(LocalColor) &&
                 td.GetField("I64").FieldType == typeof(long) &&
                 td.GetField("F64").FieldType == typeof(double), 2);

        // 3: Name, DeclaringType, ReflectedType, MetadataToken, Module
        FieldInfo fInherited = td.GetField("BaseInst");
        m |= Bit(fInherited.Name == "BaseInst" &&
                 fInherited.DeclaringType == tb &&
                 fInherited.ReflectedType == td &&
                 fInherited.MetadataToken == fPub.MetadataToken &&
                 (fInherited.MetadataToken >> 24) == 4 &&
                 fInherited.Module == tb.Module, 3);

        // 4: FieldInfo.op_Equality / op_Inequality
        FieldInfo fPub2 = tb.GetField("BaseInst");
        FieldInfo fNull = null;
        m |= Bit((fPub == fPub2) && !(fPub != fPub2) &&
                 (fPub != fInherited) && !(fPub == fInherited) &&
                 (fPub != fRo) &&
                 !(fPub == fNull) && (fPub != fNull) && (fNull == null) && !(fNull != null), 4);

        // 5: Colliding East vs West imported FieldInfo identity
        FieldInfo eTag = typeof(EastFields.RemoteStatics).GetField("Tag");
        FieldInfo wTag = typeof(WestFields.RemoteStatics).GetField("Tag");
        FieldInfo eShadow = typeof(EastFields.RemoteDerived).GetField("Shadow");
        FieldInfo wShadow = typeof(WestFields.RemoteDerived).GetField("Shadow");
        m |= Bit(eTag != null && wTag != null &&
                 eTag.MetadataToken == wTag.MetadataToken &&
                 eTag.Module != wTag.Module &&
                 eTag.DeclaringType != wTag.DeclaringType &&
                 eTag != wTag && !(eTag == wTag) &&
                 eShadow.MetadataToken == wShadow.MetadataToken &&
                 eShadow != wShadow &&
                 eShadow.FieldType == typeof(int) &&
                 eTag.IsLiteral && eTag.IsStatic && eTag.IsPublic, 5);

        return m ^ x;
    }

    public static int LiteralConstantsAndErrors(int x)
    {
        int m = 0;
        Type td = typeof(LocalDerived);

        // 0: bool, char, sbyte, byte, short, ushort
        m |= Bit((bool)td.GetField("C_Bool").GetRawConstantValue() == true &&
                 (char)td.GetField("C_Char").GetRawConstantValue() == 'Z' &&
                 (sbyte)td.GetField("C_S8").GetRawConstantValue() == -12 &&
                 (byte)td.GetField("C_U8").GetRawConstantValue() == 205 &&
                 (short)td.GetField("C_I16").GetRawConstantValue() == -321 &&
                 (ushort)td.GetField("C_U16").GetRawConstantValue() == 54321, 0);

        // 1: int, uint, long, ulong, float, double
        m |= Bit((int)td.GetField("C_I32").GetRawConstantValue() == -123456 &&
                 (uint)td.GetField("C_U32").GetRawConstantValue() == 3000000001u &&
                 (long)td.GetField("C_I64").GetRawConstantValue() == -900000000001L &&
                 (ulong)td.GetField("C_U64").GetRawConstantValue() == 12000000000001UL &&
                 (float)td.GetField("C_F32").GetRawConstantValue() == 3.25f &&
                 (double)td.GetField("C_F64").GetRawConstantValue() == -6.75, 1);

        // 2: string, null string, private literal, GetValue ignores non-null target
        object dummy = new object();
        m |= Bit((string)td.GetField("C_Str").GetRawConstantValue() == "hello-const" &&
                 (string)td.GetField("C_Str").GetValue(dummy) == "hello-const" &&
                 td.GetField("C_NullStr").GetRawConstantValue() == null &&
                 td.GetField("C_NullStr").GetValue(null) == null &&
                 (int)td.GetField("C_PrivConst", AllStat).GetValue(null) == 999, 2);

        // 3: Enum literal: GetRawConstantValue returns underlying primitive, GetValue returns boxed enum!
        FieldInfo fColor = td.GetField("C_Color");
        object rawColor = fColor.GetRawConstantValue();
        object valColor = fColor.GetValue(null);
        m |= Bit(rawColor.GetType() == typeof(int) && (int)rawColor == 7 &&
                 valColor.GetType() == typeof(LocalColor) && (LocalColor)valColor == LocalColor.Green, 3);

        // 4: Colliding East vs West imported constants (public & private, int/long/string/null)
        Type es = typeof(EastFields.RemoteStatics);
        Type ws = typeof(WestFields.RemoteStatics);
        m |= Bit((int)es.GetField("Tag").GetValue(null) == 17 &&
                 (int)ws.GetField("Tag").GetValue(null) == 29 &&
                 (string)es.GetField("Banner").GetRawConstantValue() == "east-banner" &&
                 (string)ws.GetField("Banner").GetRawConstantValue() == "west-banner" &&
                 es.GetField("NullBanner").GetValue(null) == null &&
                 ws.GetField("NullBanner").GetRawConstantValue() == null &&
                 (int)es.GetField("SecretConst", AllStat).GetRawConstantValue() == 73 &&
                 (int)ws.GetField("SecretConst", AllStat).GetRawConstantValue() == 89 &&
                 (long)typeof(EastFields.RemoteDerived).GetField("DerivedConstLong").GetValue(null) == 9000000001L &&
                 (long)typeof(WestFields.RemoteDerived).GetField("DerivedConstLong").GetValue(null) == 8000000002L, 4);

        // 5: GetRawConstantValue on non-literal throws InvalidOperationException
        bool nonLitStatic = false, nonLitInst = false;
        try { _ = typeof(LocalBase).GetField("BaseStatic").GetRawConstantValue(); }
        catch (InvalidOperationException) { nonLitStatic = true; }
        try { _ = typeof(LocalBase).GetField("BaseInst").GetRawConstantValue(); }
        catch (InvalidOperationException) { nonLitInst = true; }
        m |= Bit(nonLitStatic && nonLitInst, 5);

        // 6: SetValue on literal throws FieldAccessException (local & imported)
        bool setLocalLit = false, setImpLit = false;
        try { td.GetField("C_I32").SetValue(null, 1); }
        catch (FieldAccessException) { setLocalLit = true; }
        try { es.GetField("Tag").SetValue(null, 2); }
        catch (FieldAccessException) { setImpLit = true; }
        m |= Bit(setLocalLit && setImpLit, 6);

        return m ^ x;
    }

    public static int LocalStaticStorageAndErrors(int x)
    {
        int m = 0;
        Type ts = typeof(LocalLazyStatics);

        FieldInfo fHits = ts.GetField("InitHits");
        FieldInfo fInt = ts.GetField("LiveInt");
        FieldInfo fRo = ts.GetField("StaticRo");
        FieldInfo fPriv = ts.GetField("PrivStatic", AllStat);
        FieldInfo fInternal = ts.GetField("InternalStatic", AllStat);
        FieldInfo fLong = ts.GetField("LiveLong");
        FieldInfo fDouble = ts.GetField("LiveDouble");
        FieldInfo fFloat = ts.GetField("LiveFloat");
        FieldInfo fBool = ts.GetField("RoBool");
        FieldInfo fChar = ts.GetField("RoChar");
        FieldInfo fByte = ts.GetField("RoByte");
        FieldInfo fText = ts.GetField("LiveText");
        FieldInfo fBox = ts.GetField("LiveBox");

        try
        {
            // 0: Lazy .cctor initialized via FieldInfo.GetValue (and target ignored on static)
            m |= Bit((int)fHits.GetValue(null) == 1 &&
                     (int)fInt.GetValue(new object()) == 55 &&
                     (int)fRo.GetValue(null) == 77 &&
                     (int)fPriv.GetValue(null) == 88 &&
                     (int)fInternal.GetValue(null) == 99, 0);

            // 1: Read initial wide/narrow-readonly/string/class statics
            m |= Bit((long)fLong.GetValue(null) == 5000000005L &&
                     (double)fDouble.GetValue(null) == 4.5 &&
                     (float)fFloat.GetValue(null) == 2.5f &&
                     (bool)fBool.GetValue(null) == true &&
                     (char)fChar.GetValue(null) == 'M' &&
                     (byte)fByte.GetValue(null) == 42 &&
                     (string)fText.GetValue(null) == "lazy-init" &&
                     ((LocalBox)fBox.GetValue(null)).Id == 1, 1);

            // 2: SetValue on public/private/internal/wide/string statics
            fInt.SetValue(null, 1234);
            fPriv.SetValue(null, 4321);
            fLong.SetValue(null, -8000000008L);
            fDouble.SetValue(null, -12.5);
            fFloat.SetValue(null, -3.5f);
            fText.SetValue(null, "updated-static");
            m |= Bit((int)fInt.GetValue(null) == 1234 &&
                     LocalLazyStatics.ReadPrivStatic() == 4321 &&
                     (long)fLong.GetValue(null) == -8000000008L &&
                     (double)fDouble.GetValue(null) == -12.5 &&
                     (float)fFloat.GetValue(null) == -3.5f &&
                     (string)fText.GetValue(null) == "updated-static", 2);

            // 3: Widening (byte -> int -> long -> double) & null -> zero default on value types
            fInt.SetValue(null, (byte)7);
            int wInt = (int)fInt.GetValue(null);
            fLong.SetValue(null, (short)-9);
            long wLong = (long)fLong.GetValue(null);
            fDouble.SetValue(null, 15);
            double wDouble = (double)fDouble.GetValue(null);
            fInt.SetValue(null, null);
            int zInt = (int)fInt.GetValue(null);
            fLong.SetValue(null, null);
            long zLong = (long)fLong.GetValue(null);
            m |= Bit(wInt == 7 && wLong == -9L && wDouble == 15.0 &&
                     zInt == 0 && zLong == 0L, 3);

            // 4: static readonly SetValue throws FieldAccessException (both after GetValue and fresh FieldInfo)
            bool ro1 = false, ro2 = false, ro3 = false;
            try { fRo.SetValue(null, 999); } catch (FieldAccessException) { ro1 = true; }
            try { ts.GetField("StaticRo").SetValue(null, 999); } catch (FieldAccessException) { ro2 = true; }
            try { fBool.SetValue(null, false); } catch (FieldAccessException) { ro3 = true; }
            m |= Bit(ro1 && ro2 && ro3 && (int)fRo.GetValue(null) == 77 && (bool)fBool.GetValue(null), 4);

            // 5: Wrong value type throws ArgumentException
            bool badVal1 = false, badVal2 = false;
            try { fInt.SetValue(null, "not-an-int"); } catch (ArgumentException) { badVal1 = true; }
            try { fBox.SetValue(null, new object()); } catch (ArgumentException) { badVal2 = true; }
            m |= Bit(badVal1 && badVal2, 5);

            // 6: GC root survival on static reference & string fields
            fBox.SetValue(null, new LocalBox(42, "gc-static"));
            fText.SetValue(null, string.Concat("gc-", "text"));
            GC.Collect();
            LocalBox survived = (LocalBox)fBox.GetValue(null);
            m |= Bit(survived != null && survived.Id == 42 && survived.Label == "gc-static" &&
                     (string)fText.GetValue(null) == "gc-text", 6);
        }
        finally
        {
            fInt.SetValue(null, 55);
            fPriv.SetValue(null, 88);
            fLong.SetValue(null, 5000000005L);
            fDouble.SetValue(null, 4.5);
            fFloat.SetValue(null, 2.5f);
            fText.SetValue(null, "lazy-init");
            fBox.SetValue(null, new LocalBox(1, "lazy-box"));
        }

        return m ^ x;
    }

    public static int LocalInstanceStorageAndErrors(int x)
    {
        int m = 0;
        Type tb = typeof(LocalBase);
        Type td = typeof(LocalDerived);
        LocalDerived obj = new LocalDerived(10);

        // 0: Inherited & declared instance reads (including private, protected, shadowed)
        FieldInfo fBaseShadow = tb.GetField("Shadow");
        FieldInfo fDerShadow = td.GetField("Shadow");
        FieldInfo fBasePriv = tb.GetField("BasePriv", AllInst);
        FieldInfo fDerPriv = td.GetField("DerivedPriv", AllInst);
        FieldInfo fBaseProt = td.GetField("BaseProt", AllInst);
        m |= Bit((int)fBaseShadow.GetValue(obj) == 17 &&
                 (int)fDerShadow.GetValue(obj) == 110 &&
                 (int)fBasePriv.GetValue(obj) == 15 &&
                 (int)fDerPriv.GetValue(obj) == 888 &&
                 (int)fBaseProt.GetValue(obj) == 11, 0);

        // 1: Shadowed writes stay independent + private/protected writes visible to direct methods
        fBaseShadow.SetValue(obj, 501);
        fDerShadow.SetValue(obj, 602);
        fBasePriv.SetValue(obj, 703);
        fDerPriv.SetValue(obj, 804);
        m |= Bit((int)fBaseShadow.GetValue(obj) == 501 &&
                 (int)fDerShadow.GetValue(obj) == 602 &&
                 obj.Shadow == 602 &&
                 obj.ReadBasePriv() == 703 &&
                 obj.ReadDerivedPriv() == 804, 1);

        // 2: All primitive + string instance fields round-trip (incl. narrowing & widening)
        td.GetField("Flag").SetValue(obj, false);
        td.GetField("Ch").SetValue(obj, 'W');
        td.GetField("S8").SetValue(obj, (sbyte)-44);
        td.GetField("U8").SetValue(obj, (byte)222);
        td.GetField("I16").SetValue(obj, (short)-1234);
        td.GetField("U16").SetValue(obj, (ushort)60001);
        td.GetField("I32").SetValue(obj, -98765);
        td.GetField("U32").SetValue(obj, 3500000001u);
        td.GetField("I64").SetValue(obj, 42000000001L);
        td.GetField("U64").SetValue(obj, 14000000000001UL);
        td.GetField("F32").SetValue(obj, -7.5f);
        td.GetField("F64").SetValue(obj, 19.125);
        td.GetField("Text").SetValue(obj, "inst-str");
        m |= Bit((bool)td.GetField("Flag").GetValue(obj) == false &&
                 (char)td.GetField("Ch").GetValue(obj) == 'W' &&
                 (sbyte)td.GetField("S8").GetValue(obj) == -44 &&
                 (byte)td.GetField("U8").GetValue(obj) == 222 &&
                 (short)td.GetField("I16").GetValue(obj) == -1234 &&
                 (ushort)td.GetField("U16").GetValue(obj) == 60001 &&
                 (int)td.GetField("I32").GetValue(obj) == -98765 &&
                 (uint)td.GetField("U32").GetValue(obj) == 3500000001u &&
                 (long)td.GetField("I64").GetValue(obj) == 42000000001L &&
                 (ulong)td.GetField("U64").GetValue(obj) == 14000000000001UL &&
                 (float)td.GetField("F32").GetValue(obj) == -7.5f &&
                 (double)td.GetField("F64").GetValue(obj) == 19.125 &&
                 (string)td.GetField("Text").GetValue(obj) == "inst-str", 2);

        // 3: Instance readonly (InitOnly) SetValue SUCCEEDS in .NET 10!
        FieldInfo fInstRo = td.GetField("InstRo");
        FieldInfo fBaseRo = tb.GetField("BaseRo");
        fInstRo.SetValue(obj, 9999);
        fBaseRo.SetValue(obj, 8888);
        m |= Bit(fInstRo.IsInitOnly && obj.InstRo == 9999 && (int)fInstRo.GetValue(obj) == 9999 &&
                 fBaseRo.IsInitOnly && obj.BaseRo == 8888, 3);

        // 4: TargetException on null target for instance field (GetValue & SetValue)
        bool nullGet = false, nullSet = false;
        try { _ = fDerShadow.GetValue(null); } catch (TargetException) { nullGet = true; }
        try { fDerShadow.SetValue(null, 1); } catch (TargetException) { nullSet = true; }
        m |= Bit(nullGet && nullSet, 4);

        // 5: ArgumentException on wrong target type (base passed to derived field, unrelated object) & wrong value type
        bool badTgt1 = false, badTgt2 = false, badVal = false;
        LocalBase justBase = new LocalBase(1);
        try { _ = fDerShadow.GetValue(justBase); } catch (ArgumentException) { badTgt1 = true; }
        try { fDerShadow.SetValue(new LocalBox(1, "x"), 5); } catch (ArgumentException) { badTgt2 = true; }
        try { fDerShadow.SetValue(obj, "bad"); } catch (ArgumentException) { badVal = true; }
        m |= Bit(badTgt1 && badTgt2 && badVal, 5);

        // 6: Null -> default zero on value type + null on reference + GC root survival
        td.GetField("I32").SetValue(obj, null);
        td.GetField("Text").SetValue(obj, null);
        td.GetField("Box").SetValue(obj, new LocalBox(77, "gc-inst"));
        GC.Collect();
        LocalBox survived = (LocalBox)td.GetField("Box").GetValue(obj);
        m |= Bit(obj.I32 == 0 && td.GetField("Text").GetValue(obj) == null &&
                 survived != null && survived.Id == 77 && survived.Label == "gc-inst", 6);

        return m ^ x;
    }

    public static int ImportedStaticsColliding(int x)
    {
        int m = 0;
        Type es = typeof(EastFields.RemoteStatics);
        Type ws = typeof(WestFields.RemoteStatics);

        FieldInfo eInit = es.GetField("InitCount");
        FieldInfo wInit = ws.GetField("InitCount");
        FieldInfo eCtr = es.GetField("Counter");
        FieldInfo wCtr = ws.GetField("Counter");
        FieldInfo eFix = es.GetField("Fixed");
        FieldInfo wFix = ws.GetField("Fixed");
        FieldInfo eHid = es.GetField("Hidden", AllStat);
        FieldInfo wHid = ws.GetField("Hidden", AllStat);
        FieldInfo eWide = es.GetField("Wide");
        FieldInfo wWide = ws.GetField("Wide");
        FieldInfo eRat = es.GetField("Ratio");
        FieldInfo wRat = ws.GetField("Ratio");

        try
        {
            // 0: Colliding FieldDef tokens, separate .cctor initialization & values
            m |= Bit(eCtr.MetadataToken == wCtr.MetadataToken &&
                     (int)eInit.GetValue(null) == 1 && (int)wInit.GetValue(null) == 1 &&
                     (int)eCtr.GetValue(null) == 101 && (int)wCtr.GetValue(null) == 202 &&
                     (int)eFix.GetValue(null) == 111 && (int)wFix.GetValue(null) == 222 &&
                     (int)eHid.GetValue(null) == 133 && (int)wHid.GetValue(null) == 266 &&
                     (long)eWide.GetValue(null) == 10000000001L && (long)wWide.GetValue(null) == 20000000002L &&
                     (double)eRat.GetValue(null) == 1.5 && (double)wRat.GetValue(null) == 2.5, 0);

            // 1: Mutating East does not affect West (and vice versa)
            eCtr.SetValue(null, 505);
            eHid.SetValue(null, 533);
            eWide.SetValue(null, 50000000005L);
            eRat.SetValue(null, 5.25);
            m |= Bit((int)eCtr.GetValue(null) == 505 && (int)wCtr.GetValue(null) == 202 &&
                     (int)es.GetField("Hidden", AllStat).GetValue(null) == 533 &&
                     (int)ws.GetField("Hidden", AllStat).GetValue(null) == 266 &&
                     (long)eWide.GetValue(null) == 50000000005L && (long)wWide.GetValue(null) == 20000000002L &&
                     (double)eRat.GetValue(null) == 5.25 && (double)wRat.GetValue(null) == 2.5, 1);

            wCtr.SetValue(null, 606);
            wHid.SetValue(null, 666);
            m |= Bit((int)eCtr.GetValue(null) == 505 && (int)wCtr.GetValue(null) == 606 &&
                     (int)ws.GetField("Hidden", AllStat).GetValue(null) == 666, 2);

            // 3: Imported static readonly SetValue throws FieldAccessException on both East and West
            bool eRo = false, wRo = false;
            try { eFix.SetValue(null, 9); } catch (FieldAccessException) { eRo = true; }
            try { wFix.SetValue(null, 9); } catch (FieldAccessException) { wRo = true; }
            m |= Bit(eRo && wRo && (int)eFix.GetValue(null) == 111 && (int)wFix.GetValue(null) == 222, 3);
        }
        finally
        {
            eCtr.SetValue(null, 101);
            wCtr.SetValue(null, 202);
            eHid.SetValue(null, 133);
            wHid.SetValue(null, 266);
            eWide.SetValue(null, 10000000001L);
            eRat.SetValue(null, 1.5);
        }

        return m ^ x;
    }

    public static int ImportedInstancesAndCrossInheritance(int x)
    {
        int m = 0;
        var east = new EastFields.RemoteDerived(10, 20, 10000000L, 10.25, "base-tag", "ro-init", "priv-init");
        var west = new WestFields.RemoteDerived(30, 40, 30000000L, 30.25, "base-tag", "ro-init", "priv-init");
        var cross = new LocalDerivedFromEast(50);

        Type te = typeof(EastFields.RemoteDerived);
        Type tw = typeof(WestFields.RemoteDerived);
        Type tc = typeof(LocalDerivedFromEast);
        Type teBase = typeof(EastFields.RemoteBase);

        // 0: Imported instance GetValue/SetValue on East & West (colliding FieldDef RIDs)
        FieldInfo eShadow = te.GetField("Shadow");
        FieldInfo wShadow = tw.GetField("Shadow");
        FieldInfo ePriv = te.GetField("DerivedPrivText", AllInst);
        FieldInfo eRo = te.GetField("DerivedRoText");
        FieldInfo eWide = te.GetField("DerivedWide");
        FieldInfo eFlag = te.GetField("DerivedFlag");
        FieldInfo eCh = te.GetField("DerivedCh");
        FieldInfo eByte = te.GetField("DerivedByte");
        m |= Bit((int)eShadow.GetValue(east) == 120 && (int)wShadow.GetValue(west) == 140 &&
                 (string)ePriv.GetValue(east) == "priv-init" &&
                 (string)eRo.GetValue(east) == "ro-init" &&
                 (long)eWide.GetValue(east) == 10000000L &&
                 (bool)eFlag.GetValue(east) == false &&
                 (char)eCh.GetValue(east) == 'C' &&
                 (byte)eByte.GetValue(east) == 10, 0);

        // 1: Mutating imported instance fields (including private & readonly!)
        eShadow.SetValue(east, 910);
        wShadow.SetValue(west, 920);
        ePriv.SetValue(east, "east-priv-new");
        eRo.SetValue(east, "east-ro-new");
        eWide.SetValue(east, 777000000L);
        eFlag.SetValue(east, true);
        eCh.SetValue(east, 'Z');
        eByte.SetValue(east, (byte)250);
        GC.Collect();
        m |= Bit(east.Shadow == 910 && west.Shadow == 920 &&
                 east.ReadPrivText() == "east-priv-new" &&
                 east.DerivedRoText == "east-ro-new" &&
                 east.DerivedWide == 777000000L &&
                 east.DerivedFlag && east.DerivedCh == 'Z' && east.DerivedByte == 250, 1);

        // 2: Cross-assembly collision safety: passing West instance to East FieldInfo throws ArgumentException!
        bool crossBad = false, nullBad = false;
        try { _ = eShadow.GetValue(west); } catch (ArgumentException) { crossBad = true; }
        try { eShadow.SetValue(null, 1); } catch (TargetException) { nullBad = true; }
        m |= Bit(crossBad && nullBad, 2);

        // 3: LocalDerivedFromEast : East.RemoteBase — metadata, shadowing, DeclaringType vs ReflectedType
        FieldInfo cBaseVal = tc.GetField("BaseVal");
        FieldInfo cProtVal = tc.GetField("ProtVal", AllInst);
        FieldInfo cBasePriv = tc.GetField("BasePriv", AllInst);
        FieldInfo cShadow = tc.GetField("Shadow");
        FieldInfo cBaseShadow = teBase.GetField("Shadow");
        FieldInfo cBaseConst = tc.GetField("BaseConst", PubStat | BindingFlags.FlattenHierarchy);
        m |= Bit(cBaseVal != null && cBaseVal.DeclaringType == teBase && cBaseVal.ReflectedType == tc &&
                 cBaseVal.Module == teBase.Module && cBaseVal.Module != tc.Module &&
                 cProtVal != null && cBasePriv == null &&
                 cShadow.DeclaringType == tc && cBaseShadow.DeclaringType == teBase &&
                 cBaseConst != null && (int)cBaseConst.GetValue(null) == 41, 3);

        // 4: Cross-assembly inherited field GetValue/SetValue + GC survival
        cBaseVal.SetValue(cross, 1500);
        cProtVal.SetValue(cross, 1600);
        cShadow.SetValue(cross, 1700);
        cBaseShadow.SetValue(cross, 1800);
        tc.GetField("BaseTag").SetValue(cross, string.Concat("cross-", "alive"));
        GC.Collect();
        m |= Bit(cross.BaseVal == 1500 && cross.ReadProtVal() == 1600 &&
                 cross.Shadow == 1700 && (int)cBaseShadow.GetValue(cross) == 1800 &&
                 cross.BaseTag == "cross-alive", 4);

        return m ^ x;
    }

    public static int FieldAccessorCachingAndReuse(int x)
    {
        int m = 0;
        LocalDerived obj = new LocalDerived(5);
        FieldInfo fInst = typeof(LocalDerived).GetField("I32");
        FieldInfo fStat = typeof(LocalLazyStatics).GetField("LiveInt");
        try
        {
            // Repeated GetValue/SetValue on the exact same FieldInfo exercises cached FieldAccessor fallback path.
            int a1 = (int)fInst.GetValue(obj);
            fInst.SetValue(obj, 100);
            int a2 = (int)fInst.GetValue(obj);
            fInst.SetValue(obj, 200);
            int a3 = (int)fInst.GetValue(obj);

            int s1 = (int)fStat.GetValue(null);
            fStat.SetValue(null, 300);
            int s2 = (int)fStat.GetValue(null);
            fStat.SetValue(null, 400);
            int s3 = (int)fStat.GetValue(null);

            m |= Bit(a1 == 5 && a2 == 100 && a3 == 200, 0);
            m |= Bit(s1 == 55 && s2 == 300 && s3 == 400, 1);
        }
        finally
        {
            fStat.SetValue(null, 55);
        }
        return m ^ x;
    }
}
