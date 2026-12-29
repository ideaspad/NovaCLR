using CLong = System.Runtime.InteropServices.CLong;
using CULong = System.Runtime.InteropServices.CULong;
using HandleRef = System.Runtime.InteropServices.HandleRef;
using ArrayWithOffset = System.Runtime.InteropServices.ArrayWithOffset;
using System;
using System.Runtime.InteropServices.ComTypes;
using System.Runtime.InteropServices.Java;
using ComWrappers = System.Runtime.InteropServices.ComWrappers;

public static class ComInfo32Cases
{
    private static int Mix(int h, int v) => unchecked(h * 31 + v);

    public static int CopyBINDPTR(int x)
    {
        BINDPTR value = default;
        value.lpfuncdesc = (nint)(x + 1);
        value.lptcomp = (nint)(x + 2);
        value.lpvardesc = (nint)(x + 3);
        object box = value;
        value = default;
        GC.Collect();
        var copy = (BINDPTR)box;
        int h = x;
        h = Mix(h, (int)copy.lpfuncdesc);
        h = Mix(h, (int)copy.lptcomp);
        h = Mix(h, (int)copy.lpvardesc);
        return h;
    }

    public static int CopyBIND_OPTS(int x)
    {
        BIND_OPTS value = default;
        value.cbStruct = (x + 1);
        value.dwTickCountDeadline = (x + 2);
        value.grfFlags = (x + 3);
        value.grfMode = (x + 4);
        object box = value;
        value = default;
        GC.Collect();
        var copy = (BIND_OPTS)box;
        int h = x;
        h = Mix(h, copy.cbStruct);
        h = Mix(h, copy.dwTickCountDeadline);
        h = Mix(h, copy.grfFlags);
        h = Mix(h, copy.grfMode);
        return h;
    }

    public static int CopyCONNECTDATA(int x)
    {
        CONNECTDATA value = default;
        value.dwCookie = (x + 1);
        value.pUnk = (object)(x + 2);
        object box = value;
        value = default;
        GC.Collect();
        var copy = (CONNECTDATA)box;
        int h = x;
        h = Mix(h, copy.dwCookie);
        h = Mix(h, (int)copy.pUnk);
        return h;
    }

    public static int CopyDISPPARAMS(int x)
    {
        DISPPARAMS value = default;
        value.cArgs = (x + 1);
        value.cNamedArgs = (x + 2);
        value.rgdispidNamedArgs = (nint)(x + 3);
        value.rgvarg = (nint)(x + 4);
        object box = value;
        value = default;
        GC.Collect();
        var copy = (DISPPARAMS)box;
        int h = x;
        h = Mix(h, copy.cArgs);
        h = Mix(h, copy.cNamedArgs);
        h = Mix(h, (int)copy.rgdispidNamedArgs);
        h = Mix(h, (int)copy.rgvarg);
        return h;
    }

    public static int CopyELEMDESC(int x)
    {
        ELEMDESC value = default;
        value.desc = new ELEMDESC.DESCUNION { idldesc = new IDLDESC { dwReserved = (nint)(x + 3), wIDLFlags = (IDLFLAG)(x + 4) } };
        value.tdesc = new TYPEDESC { lpValue = (nint)(x + 3), vt = (short)(x + 4) };
        object box = value;
        value = default;
        GC.Collect();
        var copy = (ELEMDESC)box;
        int h = x;
        h = Mix(h, (int)copy.desc.idldesc.dwReserved);
        h = Mix(h, (int)copy.desc.idldesc.wIDLFlags);
        h = Mix(h, (int)copy.desc.paramdesc.lpVarValue);
        h = Mix(h, (int)copy.desc.paramdesc.wParamFlags);
        h = Mix(h, (int)copy.tdesc.lpValue);
        h = Mix(h, copy.tdesc.vt);
        return h;
    }

    public static int CopyELEMDESC_DESCUNION(int x)
    {
        ELEMDESC.DESCUNION value = default;
        value.idldesc = new IDLDESC { dwReserved = (nint)(x + 2), wIDLFlags = (IDLFLAG)(x + 3) };
        value.paramdesc = new PARAMDESC { lpVarValue = (nint)(x + 3), wParamFlags = (PARAMFLAG)(x + 4) };
        object box = value;
        value = default;
        GC.Collect();
        var copy = (ELEMDESC.DESCUNION)box;
        int h = x;
        h = Mix(h, (int)copy.idldesc.dwReserved);
        h = Mix(h, (int)copy.idldesc.wIDLFlags);
        h = Mix(h, (int)copy.paramdesc.lpVarValue);
        h = Mix(h, (int)copy.paramdesc.wParamFlags);
        return h;
    }

    public static int CopyEXCEPINFO(int x)
    {
        EXCEPINFO value = default;
        value.bstrDescription = "field1";
        value.bstrHelpFile = "field2";
        value.bstrSource = "field3";
        value.dwHelpContext = (x + 4);
        value.pfnDeferredFillIn = (nint)(x + 5);
        value.pvReserved = (nint)(x + 6);
        value.scode = (x + 7);
        value.wCode = (short)(x + 8);
        value.wReserved = (short)(x + 9);
        object box = value;
        value = default;
        GC.Collect();
        var copy = (EXCEPINFO)box;
        int h = x;
        h = Mix(h, copy.bstrDescription.Length);
        h = Mix(h, copy.bstrHelpFile.Length);
        h = Mix(h, copy.bstrSource.Length);
        h = Mix(h, copy.dwHelpContext);
        h = Mix(h, (int)copy.pfnDeferredFillIn);
        h = Mix(h, (int)copy.pvReserved);
        h = Mix(h, copy.scode);
        h = Mix(h, copy.wCode);
        h = Mix(h, copy.wReserved);
        return h;
    }

    public static int CopyFILETIME(int x)
    {
        FILETIME value = default;
        value.dwHighDateTime = (x + 1);
        value.dwLowDateTime = (x + 2);
        object box = value;
        value = default;
        GC.Collect();
        var copy = (FILETIME)box;
        int h = x;
        h = Mix(h, copy.dwHighDateTime);
        h = Mix(h, copy.dwLowDateTime);
        return h;
    }

    public static int CopyFORMATETC(int x)
    {
        FORMATETC value = default;
        value.cfFormat = (short)(x + 1);
        value.dwAspect = (DVASPECT)(x + 2);
        value.lindex = (x + 3);
        value.ptd = (nint)(x + 4);
        value.tymed = (TYMED)(x + 5);
        object box = value;
        value = default;
        GC.Collect();
        var copy = (FORMATETC)box;
        int h = x;
        h = Mix(h, copy.cfFormat);
        h = Mix(h, (int)copy.dwAspect);
        h = Mix(h, copy.lindex);
        h = Mix(h, (int)copy.ptd);
        h = Mix(h, (int)copy.tymed);
        return h;
    }

    public static int CopyFUNCDESC(int x)
    {
        FUNCDESC value = default;
        value.cParams = (short)(x + 1);
        value.cParamsOpt = (short)(x + 2);
        value.cScodes = (short)(x + 3);
        value.callconv = (CALLCONV)(x + 4);
        value.elemdescFunc = new ELEMDESC { desc = new ELEMDESC.DESCUNION { idldesc = new IDLDESC { dwReserved = (nint)(x + 8), wIDLFlags = (IDLFLAG)(x + 9) } }, tdesc = new TYPEDESC { lpValue = (nint)(x + 8), vt = (short)(x + 9) } };
        value.funckind = (FUNCKIND)(x + 6);
        value.invkind = (INVOKEKIND)(x + 7);
        value.lprgelemdescParam = (nint)(x + 8);
        value.lprgscode = (nint)(x + 9);
        value.memid = (x + 10);
        value.oVft = (short)(x + 11);
        value.wFuncFlags = (short)(x + 12);
        object box = value;
        value = default;
        GC.Collect();
        var copy = (FUNCDESC)box;
        int h = x;
        h = Mix(h, copy.cParams);
        h = Mix(h, copy.cParamsOpt);
        h = Mix(h, copy.cScodes);
        h = Mix(h, (int)copy.callconv);
        h = Mix(h, (int)copy.elemdescFunc.desc.idldesc.dwReserved);
        h = Mix(h, (int)copy.elemdescFunc.desc.idldesc.wIDLFlags);
        h = Mix(h, (int)copy.elemdescFunc.desc.paramdesc.lpVarValue);
        h = Mix(h, (int)copy.elemdescFunc.desc.paramdesc.wParamFlags);
        h = Mix(h, (int)copy.elemdescFunc.tdesc.lpValue);
        h = Mix(h, copy.elemdescFunc.tdesc.vt);
        h = Mix(h, (int)copy.funckind);
        h = Mix(h, (int)copy.invkind);
        h = Mix(h, (int)copy.lprgelemdescParam);
        h = Mix(h, (int)copy.lprgscode);
        h = Mix(h, copy.memid);
        h = Mix(h, copy.oVft);
        h = Mix(h, copy.wFuncFlags);
        return h;
    }

    public static int CopyIDLDESC(int x)
    {
        IDLDESC value = default;
        value.dwReserved = (nint)(x + 1);
        value.wIDLFlags = (IDLFLAG)(x + 2);
        object box = value;
        value = default;
        GC.Collect();
        var copy = (IDLDESC)box;
        int h = x;
        h = Mix(h, (int)copy.dwReserved);
        h = Mix(h, (int)copy.wIDLFlags);
        return h;
    }

    public static int CopyPARAMDESC(int x)
    {
        PARAMDESC value = default;
        value.lpVarValue = (nint)(x + 1);
        value.wParamFlags = (PARAMFLAG)(x + 2);
        object box = value;
        value = default;
        GC.Collect();
        var copy = (PARAMDESC)box;
        int h = x;
        h = Mix(h, (int)copy.lpVarValue);
        h = Mix(h, (int)copy.wParamFlags);
        return h;
    }

    public static int CopySTATDATA(int x)
    {
        STATDATA value = default;
        value.advSink = null;
        value.advf = (ADVF)(x + 2);
        value.connection = (x + 3);
        value.formatetc = new FORMATETC { cfFormat = (short)(x + 5), dwAspect = (DVASPECT)(x + 6), lindex = (x + 7), ptd = (nint)(x + 8), tymed = (TYMED)(x + 9) };
        object box = value;
        value = default;
        GC.Collect();
        var copy = (STATDATA)box;
        int h = x;
        h = Mix(h, copy.advSink == null ? 2 : -3);
        h = Mix(h, (int)copy.advf);
        h = Mix(h, copy.connection);
        h = Mix(h, copy.formatetc.cfFormat);
        h = Mix(h, (int)copy.formatetc.dwAspect);
        h = Mix(h, copy.formatetc.lindex);
        h = Mix(h, (int)copy.formatetc.ptd);
        h = Mix(h, (int)copy.formatetc.tymed);
        return h;
    }

    public static int CopySTATSTG(int x)
    {
        STATSTG value = default;
        value.atime = new FILETIME { dwHighDateTime = (x + 2), dwLowDateTime = (x + 3) };
        value.cbSize = ((long)x << 32) | 2L;
        value.clsid = new Guid("11223344-5678-90ab-1234-9876543210fe");
        value.ctime = new FILETIME { dwHighDateTime = (x + 5), dwLowDateTime = (x + 6) };
        value.grfLocksSupported = (x + 5);
        value.grfMode = (x + 6);
        value.grfStateBits = (x + 7);
        value.mtime = new FILETIME { dwHighDateTime = (x + 9), dwLowDateTime = (x + 10) };
        value.pwcsName = "field9";
        value.reserved = (x + 10);
        value.type = (x + 11);
        object box = value;
        value = default;
        GC.Collect();
        var copy = (STATSTG)box;
        int h = x;
        h = Mix(h, copy.atime.dwHighDateTime);
        h = Mix(h, copy.atime.dwLowDateTime);
        h = Mix(h, (int)(copy.cbSize ^ (copy.cbSize >> 32)));
        h = Mix(h, copy.clsid == new Guid("11223344-5678-90ab-1234-9876543210fe") ? 13 : -1);
        h = Mix(h, copy.ctime.dwHighDateTime);
        h = Mix(h, copy.ctime.dwLowDateTime);
        h = Mix(h, copy.grfLocksSupported);
        h = Mix(h, copy.grfMode);
        h = Mix(h, copy.grfStateBits);
        h = Mix(h, copy.mtime.dwHighDateTime);
        h = Mix(h, copy.mtime.dwLowDateTime);
        h = Mix(h, copy.pwcsName.Length);
        h = Mix(h, copy.reserved);
        h = Mix(h, copy.type);
        return h;
    }

    public static int CopySTGMEDIUM(int x)
    {
        STGMEDIUM value = default;
        value.pUnkForRelease = (object)(x + 1);
        value.tymed = (TYMED)(x + 2);
        value.unionmember = (nint)(x + 3);
        object box = value;
        value = default;
        GC.Collect();
        var copy = (STGMEDIUM)box;
        int h = x;
        h = Mix(h, (int)copy.pUnkForRelease);
        h = Mix(h, (int)copy.tymed);
        h = Mix(h, (int)copy.unionmember);
        return h;
    }

    public static int CopyTYPEATTR(int x)
    {
        TYPEATTR value = default;
        value.cFuncs = (short)(x + 1);
        value.cImplTypes = (short)(x + 2);
        value.cVars = (short)(x + 3);
        value.cbAlignment = (short)(x + 4);
        value.cbSizeInstance = (x + 5);
        value.cbSizeVft = (short)(x + 6);
        value.dwReserved = (x + 7);
        value.guid = new Guid("11223344-5678-90ab-1234-9876543210fe");
        value.idldescType = new IDLDESC { dwReserved = (nint)(x + 10), wIDLFlags = (IDLFLAG)(x + 11) };
        value.lcid = (x + 10);
        value.lpstrSchema = (nint)(x + 11);
        value.memidConstructor = (x + 12);
        value.memidDestructor = (x + 13);
        value.tdescAlias = new TYPEDESC { lpValue = (nint)(x + 15), vt = (short)(x + 16) };
        value.typekind = (TYPEKIND)(x + 15);
        value.wMajorVerNum = (short)(x + 16);
        value.wMinorVerNum = (short)(x + 17);
        value.wTypeFlags = (TYPEFLAGS)(x + 18);
        object box = value;
        value = default;
        GC.Collect();
        var copy = (TYPEATTR)box;
        int h = x;
        h = Mix(h, copy.cFuncs);
        h = Mix(h, copy.cImplTypes);
        h = Mix(h, copy.cVars);
        h = Mix(h, copy.cbAlignment);
        h = Mix(h, copy.cbSizeInstance);
        h = Mix(h, copy.cbSizeVft);
        h = Mix(h, copy.dwReserved);
        h = Mix(h, copy.guid == new Guid("11223344-5678-90ab-1234-9876543210fe") ? 13 : -1);
        h = Mix(h, (int)copy.idldescType.dwReserved);
        h = Mix(h, (int)copy.idldescType.wIDLFlags);
        h = Mix(h, copy.lcid);
        h = Mix(h, (int)copy.lpstrSchema);
        h = Mix(h, copy.memidConstructor);
        h = Mix(h, copy.memidDestructor);
        h = Mix(h, (int)copy.tdescAlias.lpValue);
        h = Mix(h, copy.tdescAlias.vt);
        h = Mix(h, (int)copy.typekind);
        h = Mix(h, copy.wMajorVerNum);
        h = Mix(h, copy.wMinorVerNum);
        h = Mix(h, (int)copy.wTypeFlags);
        return h;
    }

    public static int CopyTYPEDESC(int x)
    {
        TYPEDESC value = default;
        value.lpValue = (nint)(x + 1);
        value.vt = (short)(x + 2);
        object box = value;
        value = default;
        GC.Collect();
        var copy = (TYPEDESC)box;
        int h = x;
        h = Mix(h, (int)copy.lpValue);
        h = Mix(h, copy.vt);
        return h;
    }

    public static int CopyTYPELIBATTR(int x)
    {
        TYPELIBATTR value = default;
        value.guid = new Guid("11223344-5678-90ab-1234-9876543210fe");
        value.lcid = (x + 2);
        value.syskind = (SYSKIND)(x + 3);
        value.wLibFlags = (LIBFLAGS)(x + 4);
        value.wMajorVerNum = (short)(x + 5);
        value.wMinorVerNum = (short)(x + 6);
        object box = value;
        value = default;
        GC.Collect();
        var copy = (TYPELIBATTR)box;
        int h = x;
        h = Mix(h, copy.guid == new Guid("11223344-5678-90ab-1234-9876543210fe") ? 13 : -1);
        h = Mix(h, copy.lcid);
        h = Mix(h, (int)copy.syskind);
        h = Mix(h, (int)copy.wLibFlags);
        h = Mix(h, copy.wMajorVerNum);
        h = Mix(h, copy.wMinorVerNum);
        return h;
    }

    public static int CopyVARDESC(int x)
    {
        VARDESC value = default;
        value.desc = new VARDESC.DESCUNION { lpvarValue = (nint)(x + 2) };
        value.elemdescVar = new ELEMDESC { desc = new ELEMDESC.DESCUNION { idldesc = new IDLDESC { dwReserved = (nint)(x + 5), wIDLFlags = (IDLFLAG)(x + 6) } }, tdesc = new TYPEDESC { lpValue = (nint)(x + 5), vt = (short)(x + 6) } };
        value.lpstrSchema = "field3";
        value.memid = (x + 4);
        value.varkind = (VARKIND)(x + 5);
        value.wVarFlags = (short)(x + 6);
        object box = value;
        value = default;
        GC.Collect();
        var copy = (VARDESC)box;
        int h = x;
        h = Mix(h, (int)copy.desc.lpvarValue);
        h = Mix(h, copy.desc.oInst);
        h = Mix(h, (int)copy.elemdescVar.desc.idldesc.dwReserved);
        h = Mix(h, (int)copy.elemdescVar.desc.idldesc.wIDLFlags);
        h = Mix(h, (int)copy.elemdescVar.desc.paramdesc.lpVarValue);
        h = Mix(h, (int)copy.elemdescVar.desc.paramdesc.wParamFlags);
        h = Mix(h, (int)copy.elemdescVar.tdesc.lpValue);
        h = Mix(h, copy.elemdescVar.tdesc.vt);
        h = Mix(h, copy.lpstrSchema.Length);
        h = Mix(h, copy.memid);
        h = Mix(h, (int)copy.varkind);
        h = Mix(h, copy.wVarFlags);
        return h;
    }

    public static int CopyVARDESC_DESCUNION(int x)
    {
        VARDESC.DESCUNION value = default;
        value.lpvarValue = (nint)(x + 1);
        value.oInst = (x + 2);
        object box = value;
        value = default;
        GC.Collect();
        var copy = (VARDESC.DESCUNION)box;
        int h = x;
        h = Mix(h, (int)copy.lpvarValue);
        h = Mix(h, copy.oInst);
        return h;
    }

    public static int CopyComWrappers_ComInterfaceDispatch(int x)
    {
        ComWrappers.ComInterfaceDispatch value = default;
        value.Vtable = (nint)(x + 1);
        object box = value;
        value = default;
        GC.Collect();
        var copy = (ComWrappers.ComInterfaceDispatch)box;
        int h = x;
        h = Mix(h, (int)copy.Vtable);
        return h;
    }

    public static int CopyComWrappers_ComInterfaceEntry(int x)
    {
        ComWrappers.ComInterfaceEntry value = default;
        value.IID = new Guid("11223344-5678-90ab-1234-9876543210fe");
        value.Vtable = (nint)(x + 2);
        object box = value;
        value = default;
        GC.Collect();
        var copy = (ComWrappers.ComInterfaceEntry)box;
        int h = x;
        h = Mix(h, copy.IID == new Guid("11223344-5678-90ab-1234-9876543210fe") ? 13 : -1);
        h = Mix(h, (int)copy.Vtable);
        return h;
    }

    public static int CopyComponentCrossReference(int x)
    {
        ComponentCrossReference value = default;
        value.DestinationGroupIndex = (nuint)(x + 1);
        value.SourceGroupIndex = (nuint)(x + 2);
        object box = value;
        value = default;
        GC.Collect();
        var copy = (ComponentCrossReference)box;
        int h = x;
        h = Mix(h, (int)copy.DestinationGroupIndex);
        h = Mix(h, (int)copy.SourceGroupIndex);
        return h;
    }

    public static int CopyMarkCrossReferencesArgs(int x)
    {
        MarkCrossReferencesArgs value = default;
        value.ComponentCount = (nuint)(x + 1);
        value.CrossReferenceCount = (nuint)(x + 2);
        object box = value;
        value = default;
        GC.Collect();
        var copy = (MarkCrossReferencesArgs)box;
        int h = x;
        h = Mix(h, (int)copy.ComponentCount);
        h = Mix(h, (int)copy.CrossReferenceCount);
        return h;
    }

    public static int CopyStronglyConnectedComponent(int x)
    {
        StronglyConnectedComponent value = default;
        value.Count = (nuint)(x + 1);
        object box = value;
        value = default;
        GC.Collect();
        var copy = (StronglyConnectedComponent)box;
        int h = x;
        h = Mix(h, (int)copy.Count);
        return h;
    }

    private static FILETIME Adjust(FILETIME time, int x)
    {
        time.dwHighDateTime += x;
        return time;
    }

    public static int CopyAndUpdate(int x)
    {
        STATSTG info = default;
        info.atime.dwHighDateTime = 7;
        info.atime.dwHighDateTime += x;
        var copy = info;
        info.atime = Adjust(info.atime, x);
        return Mix(info.atime.dwHighDateTime, copy.atime.dwHighDateTime);
    }

    public static int AliasedStorage(int x)
    {
        VARDESC item = default;
        item.desc.lpvarValue = (nint)((5L << 32) | (uint)x);
        item.desc.oInst = ~x;
        return Mix((int)((long)item.desc.lpvarValue >> 32), (int)item.desc.lpvarValue);
    }

    public static int WrongUnbox(int x)
    {
        object box = new BIND_OPTS { cbStruct = x };
        try { return ((FILETIME)box).dwLowDateTime; }
        catch (InvalidCastException) { return box is BIND_OPTS && !(box is FILETIME) ? x : ~x; }
    }

    public static int SignedLong(int x)
    {
        var first = new CLong(x);
        var second = new CLong((nint)x);
        object boxed = second;
        int h = Mix(first.GetHashCode(), (int)first.Value);
        h = Mix(h, first.Equals(second) ? 1 : 0);
        h = Mix(h, first.Equals(boxed) ? 2 : 0);
        h = Mix(h, first.Equals((object)new CULong((uint)x)) ? 0 : 4);
        return Mix(h, first.ToString() == x.ToString() ? 8 : 0);
    }

    public static int UnsignedLong(int x)
    {
        var first = new CULong((uint)x);
        var second = new CULong((nuint)(uint)x);
        object boxed = second;
        int h = Mix(first.GetHashCode(), (int)first.Value);
        h = Mix(h, first.Equals(second) ? 1 : 0);
        h = Mix(h, first.Equals(boxed) ? 2 : 0);
        h = Mix(h, first.Equals((object)new CLong(x)) ? 0 : 4);
        return Mix(h, first.ToString() == ((uint)x).ToString() ? 8 : 0);
    }

    public static int CheckedConversion(int x)
    {
        int h = 0;
        try { h = (int)new CLong((nint)((long)x * 3)).Value; }
        catch (OverflowException) { h = 31; }
        try { h += (int)new CULong((nuint)((ulong)(uint)x * 5)).Value; }
        catch (OverflowException) { h += 61; }
        return h;
    }

    public static int HandleAndWrapper(int x)
    {
        var h = new HandleRef((object)x, (nint)(x + 1));
        object boxed = h;
        h = default;
        GC.Collect();
        var copy = (HandleRef)boxed;
        int result = Mix((int)copy.Wrapper, (int)copy.Handle);
        return Mix(result, (int)HandleRef.ToIntPtr(copy) + (int)(nint)copy);
    }

    public static int ArrayOffset(int x)
    {
        int[] a = new int[4];
        int n = x & 7;
        var v = new ArrayWithOffset(a, n);
        var same = new ArrayWithOffset(a, n);
        var different = new ArrayWithOffset(new int[4], n);
        int h = Mix(v.GetHashCode(), v.GetOffset());
        h = Mix(h, ReferenceEquals(a, v.GetArray()) ? 1 : 0);
        h = Mix(h, v.Equals(same) && v.Equals((object)same) ? 2 : 0);
        h = Mix(h, v == same && v != different ? 4 : 0);
        return h;
    }

    public static int ArrayOffsetRange(int x)
    {
        try { return new ArrayWithOffset(new int[2], x).GetHashCode(); }
        catch (IndexOutOfRangeException) { return 11; }
    }

    public static int Equality(int x)
    {
        var a = new FILETIME { dwHighDateTime = x };
        var b = new FILETIME { dwHighDateTime = x };
        var c = new FILETIME { dwHighDateTime = x + 1 };
        var d = new CONNECTDATA { pUnk = (object)x };
        var e = new CONNECTDATA { pUnk = (object)x };
        return object.Equals(a, b) && !object.Equals(a, c) && object.Equals(d, e) ? x : ~x;
    }


    public static int Bare(int x)
    {
        FILETIME v = default;
        v.dwHighDateTime += x;
        v.dwLowDateTime++;
        return v.dwHighDateTime + v.dwLowDateTime;
    }

    public static int NestedAlias(int x)
    {
        FUNCDESC f = default;
        f.elemdescFunc.desc.paramdesc.lpVarValue = (nint)x;
        f.elemdescFunc.desc.idldesc.wIDLFlags = (IDLFLAG)(x + 42);
        f.elemdescFunc.tdesc.lpValue = (nint)(x + 5);
        var g = f;
        f.elemdescFunc.desc.paramdesc.lpVarValue = (nint)(x + 1);
        return (int)g.elemdescFunc.desc.idldesc.dwReserved ^
            ((int)f.elemdescFunc.desc.paramdesc.wParamFlags << 16) ^
            (int)f.elemdescFunc.tdesc.lpValue;
    }

    public static int NullUnbox(int x)
    {
        object o = null;
        try { return ((FILETIME)o).dwHighDateTime; }
        catch (NullReferenceException) { return x; }
    }

    public static int FieldRoot(int x)
    {
        CONNECTDATA d = default;
        d.pUnk = (object)x;
        GC.Collect();
        var other = d;
        d.pUnk = null;
        GC.Collect();
        return d.pUnk == null ? (int)other.pUnk : ~x;
    }

    public static int ReplacedRoot(int x)
    {
        CONNECTDATA d = new CONNECTDATA { pUnk = (object)x };
        object boxed = d;
        d.pUnk = "new";
        GC.Collect();
        return (int)((CONNECTDATA)boxed).pUnk + (object.ReferenceEquals(d.pUnk, "new") ? 1 : -1);
    }

    public static int BoxedComparisons(int x)
    {
        object a = new CLong(x);
        object b = new CLong(x);
        object c = new CULong((uint)x);
        return object.Equals(a,b) && !object.Equals(b,c) ? x : ~x;
    }

    public static int UnboxCopy(int x)
    {
        object v = new TYPELIBATTR { lcid = x, wLibFlags = (LIBFLAGS)(x + 3) };
        var c = (TYPELIBATTR)v;
        c.lcid = ~x;
        return ((TYPELIBATTR)v).lcid + (int)c.wLibFlags;
    }

    public static int HandleWrapper(int x)
    {
        object v = new HandleRef("test", (nint)x);
        GC.Collect();
        var h = (HandleRef)v;
        return object.ReferenceEquals(h.Wrapper,"test") ? (int)h.Handle : ~x;
    }

    public static int ArrayBoundary(int x)
    {
        var a = new int[2];
        var h = new ArrayWithOffset(a, 8);
        object box = h;
        h = default;
        GC.Collect();
        return new ArrayWithOffset(a, 8).Equals(box) ? x : ~x;
    }

    public static int InvalidArray(int x)
    {
        try { return new ArrayWithOffset(new object[1], x).GetOffset(); }
        catch (ArgumentException) { return ~x; }
    }

    public static int NullArray(int x)
    {
        var h = new ArrayWithOffset(null, 0);
        return (h == default && h.GetArray() == null) ? x : ~x;
    }
}
