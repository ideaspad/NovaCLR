using System;
using NullableLocation;

static class Oracle
{
    static void Main()
    {
        foreach (var method in new Func<int, int>[] {
            Cases.IntRead, Cases.IntWrite, Cases.ObjectRead, Cases.ObjectWrite, Cases.Escape
        })
        {
            foreach (int path in new[] { 0, 1, 2 })
            {
                string result;
                try
                {
                    result = method(path).ToString();
                }
                catch (NullReferenceException ex)
                {
                    if (method != Cases.Escape || path != 0 || ex.GetType() != typeof(NullReferenceException))
                        throw;
                    result = ex.GetType().Name;
                }
                Console.WriteLine($"{method.Method.Name},{path},{result}");
                if (Cases.Failure != null && Cases.Failure.GetType() != typeof(NullReferenceException))
                    throw new Exception("Unexpected caught exception");
                foreach (var read in new Func<int>[] {
                    Cases.Order, Cases.Code, Cases.Write, Cases.Filter,
                    Cases.Cleanup, Cases.NumberValue, Cases.ObjectValue, Cases.Identity
                })
                {
                    Console.WriteLine($"{read.Method.Name},-,{read()}");
                }
                Console.WriteLine($"FollowUp,11,{Cases.FollowUp(11)}");
            }
        }
    }
}
