using System;
using System.Runtime.CompilerServices;

namespace Shared { public struct Tag { } }

namespace Contracts
{
    public class Root<TPair, TOptional> where TPair : struct, ITuple, IComparable<TPair>, IEquatable<TPair>
    {
        public static int Pair<U>() where U : IComparable<TPair> => 31;
        public static int Maybe<U>() where U : TOptional => 37;
    }
}
