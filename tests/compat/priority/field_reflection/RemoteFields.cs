namespace
#if EAST
    EastFields
#else
    WestFields
#endif
{
    public class RemoteStatics
    {
        public static int InitCount;
        public static int Counter;
        public static readonly int Fixed;
        private static int Hidden;
        public static long Wide;
        public static double Ratio;

#if EAST
        public const int Tag = 17;
        public const string Banner = "east-banner";
        public const string NullBanner = null;
        private const int SecretConst = 73;
#else
        public const int Tag = 29;
        public const string Banner = "west-banner";
        public const string NullBanner = null;
        private const int SecretConst = 89;
#endif

        static RemoteStatics()
        {
            InitCount++;
#if EAST
            Counter = 101;
            Fixed = 111;
            Hidden = 133;
            Wide = 10000000001L;
            Ratio = 1.5;
#else
            Counter = 202;
            Fixed = 222;
            Hidden = 266;
            Wide = 20000000002L;
            Ratio = 2.5;
#endif
        }

        public static int ReadHidden() => Hidden;
        public static int ReadSecretConst() => SecretConst;
    }

    public class RemoteBase
    {
        public int BaseVal;
        protected int ProtVal;
        private int BasePriv;
        public readonly int BaseRo;
        public string BaseTag;
        public int Shadow;
        public static int BaseStatic;

#if EAST
        public const int BaseConst = 41;
#else
        public const int BaseConst = 53;
#endif

        public RemoteBase(int b, int p, int priv, int ro, string tag, int sh)
        {
            BaseVal = b;
            ProtVal = p;
            BasePriv = priv;
            BaseRo = ro;
            BaseTag = tag;
            Shadow = sh;
        }

        public int ReadBasePriv() => BasePriv;
        public int ReadProtVal() => ProtVal;
    }

    public class RemoteDerived : RemoteBase
    {
        public new int Shadow;
        public long DerivedWide;
        public double DerivedRate;
        public bool DerivedFlag;
        public char DerivedCh;
        public byte DerivedByte;
        public readonly string DerivedRoText;
        private string DerivedPrivText;
        internal int DerivedInternal;

#if EAST
        public const long DerivedConstLong = 9000000001L;
#else
        public const long DerivedConstLong = 8000000002L;
#endif

        public RemoteDerived(int b, int sh, long wide, double rate, string baseTag, string roText, string privText)
            : base(b, b + 1, b + 2, b + 3, baseTag, sh)
        {
            Shadow = sh + 100;
            DerivedWide = wide;
            DerivedRate = rate;
            DerivedFlag = false;
            DerivedCh = 'C';
            DerivedByte = 10;
            DerivedRoText = roText;
            DerivedPrivText = privText;
            DerivedInternal = b + 50;
        }

        public string ReadPrivText() => DerivedPrivText;
        public int ReadInternal() => DerivedInternal;
    }
}
