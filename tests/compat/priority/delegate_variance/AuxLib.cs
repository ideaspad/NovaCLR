using System;

namespace AuxLib;

public sealed class AuxHub
{
    public static event Action<int> OnAuxGlobal;
    public event Action<int> OnAuxInt;

    public void FireAuxInt(int x) => OnAuxInt?.Invoke(x);
    public void ClearAuxInt() => OnAuxInt = null;
    public static void FireAuxGlobal(int x) => OnAuxGlobal?.Invoke(x);
    public static void ClearAuxGlobal() => OnAuxGlobal = null;
}
