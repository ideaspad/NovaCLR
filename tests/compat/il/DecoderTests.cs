// Independently assembled IL. Operand and switch bytes deliberately resemble opcodes.
static class DecoderTests
{
    private static void Reject(byte[] il)
    {
        try
        {
            new Inventory().Read(il);
        }
        catch (BadImageFormatException ex) when (ex.Message.Contains("IL_0000"))
        {
            return;
        }
        throw new Exception("Expected failure for " + Convert.ToHexString(il));
    }

    public static void Main()
    {
        var counts = new Inventory();
        counts.Read([0x20, 0x2a, 0x24, 0xfe, 0x45, 0x16, 0xfe, 0x01, 0x2a]);
        counts.Read([0x16, 0x16, 0x45, 1, 0, 0, 0, 0, 0, 0, 0, 0x2a]);
        if (counts.Instructions != 8 || counts.OpCodes.Count != 5 ||
            counts.OpCodes["ldc.i4.0"].Methods != 2 || counts.OpCodes["ldc.i4.0"].Count != 3 ||
            counts.OpCodes["ceq"].Count != 1 || counts.OpCodes["ret"].Count != 2 ||
            counts.OutsideScalarMethods != 0)
        {
            throw new Exception("Opcode or method counts differ");
        }
        counts.Read([0x14, 0x14, 0x2a]);
        if (counts.OutsideScalarMethods != 1 || counts.OpCodes["ldnull"].InScalarDecoder)
        {
            throw new Exception("Unsupported scalar opcodes must count once per body");
        }
        Reject([0x24]);                  // Unassigned opcode
        Reject([0xfe]);                  // Missing second byte
        Reject([0xfe, 0xff]);            // Unassigned extended opcode
        Reject([0x20, 0, 0, 0]);         // Truncated InlineI
        Reject([0x45, 1, 0, 0, 0]);      // Truncated branch table
        Reject([0x45, 0, 0, 0, 0x40]);   // Would wrap a 32-bit byte count
        Reject([0x45, 0xff, 0xff, 0xff, 0xff]);
        Console.WriteLine("IL decoder fixtures OK");
    }
}
