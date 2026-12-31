using System;
using System.Globalization;
using System.Threading;

namespace CultureProbe;

public static class ThreadCases
{
    public static int Marker(int x) => x + 2;

    // Thread.Start versus Thread.Start under suppressed execution-context flow.
    public static int Transfer(int mode)
    {
        var data = CultureInfo.CurrentCulture;
        var ui = CultureInfo.CurrentUICulture;
        var first = new CultureInfo("fr-CA", false);
        var second = new CultureInfo("de-AT", false);
        int bits = 0;
        var caller = Environment.CurrentManagedThreadId;
        try
        {
            // Create before assignment, start after assignment.
            var worker = new Thread(() =>
            {
                if (caller != Environment.CurrentManagedThreadId) bits |= 1;
                if (ReferenceEquals(CultureInfo.CurrentCulture, first)) bits |= 2;
                if (ReferenceEquals(CultureInfo.CurrentUICulture, second)) bits |= 4;
                if (CultureInfo.CurrentCulture.Name == data.Name &&
                    CultureInfo.CurrentUICulture.Name == ui.Name) bits |= 8;
                // A captured execution context carries the culture object, not a deep copy.
                if (mode == 0) CultureInfo.CurrentCulture.NumberFormat.NumberDecimalSeparator = "@";
                CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
                CultureInfo.CurrentUICulture = CultureInfo.InvariantCulture;
                if (CultureInfo.CurrentCulture.Name == "" && CultureInfo.CurrentUICulture.Name == "") bits |= 16;
            });
            CultureInfo.CurrentCulture = first;
            CultureInfo.CurrentUICulture = second;
            if (mode == 0) worker.Start();
            else
            {
                using (ExecutionContext.SuppressFlow()) worker.Start();
            }
            worker.Join();
            if (ReferenceEquals(CultureInfo.CurrentCulture, first)) bits |= 32;
            if (ReferenceEquals(CultureInfo.CurrentUICulture, second)) bits |= 64;
            if (CultureInfo.CurrentCulture.NumberFormat.NumberDecimalSeparator == "@") bits |= 512;
        }
        finally
        {
            CultureInfo.CurrentUICulture = ui;
            CultureInfo.CurrentCulture = data;
        }
        if (ReferenceEquals(CultureInfo.CurrentCulture, data)) bits |= 128;
        if (ReferenceEquals(CultureInfo.CurrentUICulture, ui)) bits |= 256;
        return bits;
    }
}
