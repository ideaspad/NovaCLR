public static class Strings
{
    private static string Pick(int id)
    {
        if (id < 0) return null;
        if (id == 0) return "";
        if (id == 1) return "A\0B";
        if (id == 2) return "A\0C";
        if (id == 3) return "\uD83D\uDE80";
        if (id == 4) return "\uD800";
        if (id == 5) return "\uDC00";
        if (id == 6) return "\uFFFF";
        if (id == 7) return "\0";
        if (id == 8) return "e\u0301";
        if (id == 9) return "\u00E9";
        if (id == 10) return "A\0B";
        if (id == 11) return "X\uD800Y\uDC00Z";
        return "\u4E2D\u6587";
    }

    public static int Length(int id) => Pick(id).Length;
    public static int CharAt(int id, int index) => Pick(id)[index];
    public static int Equal(int left, int right) => Pick(left) == Pick(right) ? 1 : 0;
    public static int Same(int left, int right) => (object)Pick(left) == (object)Pick(right) ? 1 : 0;
    public static int SameLiteral(int id) => (object)Pick(id) == (object)"A\0B" ? 1 : 0;
}
