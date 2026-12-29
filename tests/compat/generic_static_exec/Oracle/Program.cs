using System.Buffers.Binary;
using System.Globalization;
using System.Reflection;
using static StaticCases;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
var wrappers = typeof(StaticCases);
int FieldAt(MethodBase body, int index, byte opcode, Type closed, string signature,
            string fieldName = "Value", Type? fieldType = null)
{
    var il = body.GetMethodBody()!.GetILAsByteArray()!;
    int token = BinaryPrimitives.ReadInt32LittleEndian(il.AsSpan(index + 1));
    var field = body.Module.ResolveField(token, closed.GetGenericArguments(), null)!;
    if (il[index] != opcode || token >> 24 != 10 || field.DeclaringType != closed ||
        field.Name != fieldName || field.FieldType != (fieldType ?? typeof(int)) || !field.IsStatic ||
        Convert.ToHexString(body.Module.ResolveSignature(token)) != signature)
        throw new InvalidDataException($"Unexpected field at {body.Name} IL_{index:X4}");
    return token;
}

int intField = FieldAt(wrappers.GetMethod("Word")!, 0, 0x7e, typeof(Slot<int>), "0608");
int textField = FieldAt(wrappers.GetMethod("Text")!, 0, 0x7e, typeof(Slot<string>), "0608");
if (intField == textField) throw new InvalidDataException("Expected two different closed references");
FieldAt(wrappers.GetMethod("ReadCell")!, 0, 0x7e, typeof(Cell<int>), "061300");
FieldAt(wrappers.GetMethod("WriteCell")!, 2, 0x80, typeof(Cell<int>), "061300");
int wideInt = FieldAt(wrappers.GetMethod("WideWord")!, 0, 0x7e, typeof(Slot<int>), "060A", "Wide", typeof(long));
int wideString = FieldAt(wrappers.GetMethod("WideText")!, 0, 0x7e, typeof(Slot<string>), "060A", "Wide", typeof(long));
if (wideInt != FieldAt(wrappers.GetMethod("BumpWideWord")!, 0, 0x7f, typeof(Slot<int>), "060A", "Wide", typeof(long)))
    throw new InvalidDataException("Expected ldsflda of the same closed wide field");
if (wideInt == wideString) throw new InvalidDataException("Expected separate wide references");
FieldAt(wrappers.GetMethod("ReadWideCell")!, 0, 0x7e, typeof(Cell<long>), "061300", "Value", typeof(long));
FieldAt(wrappers.GetMethod("ReadUnsigned")!, 0, 0x7e, typeof(Cell<ulong>), "061300", "Value", typeof(ulong));
FieldAt(wrappers.GetMethod("BumpUnsigned")!, 0, 0x7f, typeof(Cell<ulong>), "061300", "Value", typeof(ulong));
FieldAt(wrappers.GetMethod("HighSignedOwner")!, 0, 0x7e, typeof(Unsigned<long>), "060B", "Value", typeof(ulong));
FieldAt(wrappers.GetMethod("HighUnsignedOwner")!, 0, 0x7e, typeof(Unsigned<ulong>), "060B", "Value", typeof(ulong));
FieldAt(wrappers.GetMethod("HighNativeOwner")!, 0, 0x7e, typeof(Unsigned<nuint>), "060B", "Value", typeof(ulong));
int signed = FieldAt(wrappers.GetMethod("SignedBalance")!, 0, 0x7e,
    typeof(Account<long, long>), "061301", "Balance", typeof(long));
int tagged = FieldAt(wrappers.GetMethod("TaggedBalance")!, 0, 0x7e,
    typeof(Account<ulong, long>), "061301", "Balance", typeof(long));
int unsigned = FieldAt(wrappers.GetMethod("UnsignedBalance")!, 0, 0x7e,
    typeof(Account<long, ulong>), "061301", "Balance", typeof(ulong));
if (signed == tagged || signed == unsigned || tagged == unsigned ||
    signed != FieldAt(wrappers.GetMethod("Transfer")!, 0, 0x7f,
        typeof(Account<long, long>), "061301", "Balance", typeof(long)) ||
    tagged != FieldAt(wrappers.GetMethod("Transfer")!, 5, 0x7f,
        typeof(Account<ulong, long>), "061301", "Balance", typeof(long)) ||
    unsigned != FieldAt(wrappers.GetMethod("Accumulate")!, 0, 0x7f,
        typeof(Account<long, ulong>), "061301", "Balance", typeof(ulong)))
    throw new InvalidDataException("Expected distinct closed !1 fields and matching addresses");
FieldAt(wrappers.GetMethod("SingleSign")!, 5, 0x7e, typeof(Cell<float>), "061300", "Value", typeof(float));
FieldAt(wrappers.GetMethod("DoubleSign")!, 9, 0x7e, typeof(Cell<double>), "061300", "Value", typeof(double));
FieldAt(wrappers.GetMethod("ReadSingle")!, 0, 0x7e, typeof(Floating<int>), "060C", "Single", typeof(float));
FieldAt(wrappers.GetMethod("ReadDouble")!, 0, 0x7e, typeof(Floating<int>), "060D", "Double", typeof(double));
FieldAt(wrappers.GetMethod("BumpSingle")!, 0, 0x7f, typeof(Floating<int>), "060C", "Single", typeof(float));
FieldAt(wrappers.GetMethod("BumpDouble")!, 0, 0x7f, typeof(Floating<int>), "060D", "Double", typeof(double));
string LocalClassSignature(Type type)
{
    if (type.Module != wrappers.Module || type.MetadataToken >> 24 != 2)
        throw new InvalidDataException("Expected local TypeDef");
    var blob = new System.Reflection.Metadata.BlobBuilder();
    blob.WriteByte(6);
    blob.WriteByte(0x12);
    blob.WriteCompressedInteger((type.MetadataToken & 0xffffff) << 2);
    return Convert.ToHexString(blob.ToArray());
}

int counterField = FieldAt(wrappers.GetMethod("CurrentCounter")!, 0, 0x7e, typeof(Cell<Counter>),
    "061300", "Value", typeof(Counter));
int peerField = FieldAt(wrappers.GetMethod("CurrentPeer")!, 0, 0x7e, typeof(Cell<Peer>),
    "061300", "Value", typeof(Peer));
if (counterField == peerField) throw new InvalidDataException("Expected distinct closed object fields");
FieldAt(wrappers.GetMethod("OriginalPair")!, 0, 0x7e, typeof(Roots<Counter>), "061300", "Original", typeof(Counter));
FieldAt(wrappers.GetMethod("SavedPair")!, 0, 0x7e, typeof(History<string>), LocalClassSignature(typeof(Counter)),
    "Saved", typeof(Counter));
FieldAt(wrappers.GetMethod("UpdateOriginal")!, 0, 0x7e, typeof(Cell<Update>), "061300", "Value", typeof(Update));
int firstAction = FieldAt(wrappers.GetMethod("UpdateNext")!, 0, 0x7e, typeof(History<string>),
    LocalClassSignature(typeof(Update)), "Action", typeof(Update));
int secondAction = FieldAt(wrappers.GetMethod("UpdatePrivate")!, 0, 0x7e, typeof(History<int>),
    LocalClassSignature(typeof(Update)), "Action", typeof(Update));
if (firstAction == secondAction) throw new InvalidDataException("Expected distinct closed delegate fields");
FieldAt(wrappers.GetMethod("TextLength")!, 0, 0x7e, typeof(Cell<string>), "061300", "Value", typeof(string));
FieldAt(wrappers.GetMethod("FirstItem")!, 0, 0x7e, typeof(Cell<int[]>), "061300", "Value", typeof(int[]));
FieldAt(wrappers.GetMethod("ReadLabels")!, 0, 0x7e, typeof(Roots<int[]>), "060E", "Label", typeof(string));
FieldAt(wrappers.GetMethod("ReadItems")!, 0, 0x7e, typeof(Roots<int[]>), "061D08", "Items", typeof(int[]));
FieldAt(wrappers.GetMethod("ReadOriginal")!, 0, 0x7e, typeof(Roots<int[]>), "061300", "Original", typeof(int[]));
foreach (var closed in new[] { typeof(Seed<float>), typeof(Seed<double>) })
{
    if (closed.TypeInitializer is null || (closed.Attributes & TypeAttributes.BeforeFieldInit) != 0 ||
        !closed.GetField("Initial")!.IsInitOnly || !closed.GetField("Scale")!.IsInitOnly ||
        !closed.GetField("Bias")!.IsInitOnly)
        throw new InvalidDataException($"Expected explicit initializer and readonly fields in {closed}");
    FieldAt(closed.GetMethod("ReadInitial")!, 0, 0x7e, closed, "061300", "Initial", closed.GenericTypeArguments[0]);
}
foreach (var closed in new[] { typeof(Slot<int>), typeof(Slot<string>), typeof(Cell<int>) })
{
    var prop = closed.GetProperty("Current")!;
    string signature = closed == typeof(Cell<int>) ? "061300" : "0608";
    int get = FieldAt(prop.GetMethod!, 0, 0x7e, closed, signature);
    int set = FieldAt(prop.SetMethod!, 1, 0x80, closed, signature);
    if (get != set || prop.PropertyType != typeof(int))
        throw new InvalidDataException($"Mismatched getter and setter in {closed}");
}
if (!typeof(Recursive<int>).GetField("Value")!.IsInitOnly ||
    typeof(Broken<int>).TypeInitializer!.GetMethodBody()!.GetILAsByteArray()![0x13] != 0x5b)
    throw new InvalidDataException("Expected readonly recursion and div in Broken..cctor");

int singles = 0, batches = 0, rows = 0, failures = 0;
var names = new HashSet<string>();
using var output = new StreamWriter("statics.txt");
void Observe(Func<int, int> method, params (int Input, int? Expected)[] inputs)
{
    string name = method.Method.Name;
    names.Add(name);
    if (inputs.Length == 1) ++singles;
    else ++batches;
    output.WriteLine($"{name} {inputs.Length}");
    foreach (var (x, expected) in inputs)
    {
        ++rows;
        int? actual;
        try
        {
            actual = method(x);
        }
        catch (TypeInitializationException error) when (error.InnerException is DivideByZeroException &&
            error.TypeName == typeof(Broken<>).FullName)
        {
            actual = null;
            ++failures;
        }
        if (expected != actual)
            throw new InvalidDataException($"{name}({x}) expected {expected} got {actual}");
        output.WriteLine($"{x} {actual ?? 0} {(actual.HasValue ? 0 : 6)}");
    }
}

var readStamp = wrappers.GetMethod("ReadStamp", BindingFlags.Static | BindingFlags.NonPublic)!;
var stampIl = readStamp.GetMethodBody()!.GetILAsByteArray()!;
int stampToken = BinaryPrimitives.ReadInt32LittleEndian(stampIl.AsSpan(1));
foreach (var argument in new[] { typeof(byte), typeof(sbyte), typeof(short), typeof(ushort) })
{
    var closed = typeof(SmallSeed<>).MakeGenericType(argument);
    var stamp = readStamp.Module.ResolveField(stampToken, null, [argument])!;
    if (stampIl[0] != 0x7e || stampToken >> 24 != 10 || stamp.DeclaringType != closed ||
        stamp.Name != "Stamp" || !stamp.IsStatic || !stamp.IsInitOnly || stamp.FieldType != typeof(ushort) ||
        !closed.GetField("Initial")!.IsInitOnly || closed.GetField("Initial")!.FieldType != argument ||
        closed.TypeInitializer is null || closed.Attributes.HasFlag(TypeAttributes.BeforeFieldInit))
        throw new InvalidDataException($"Expected closed readonly field for {argument}");
}
Observe(SmallState, (0, 0));
Observe(SeedBytes, (255, 327722770));
Observe(SavedBytes, (0, 254999));
Observe(SeedBytes, (128, 327722770), (256, 327722770), (-128, 327722770));
Observe(CurrentBytes, (0, -127872));
Observe(ByteOrder, (0, 327732769));
Observe(SavedBytes, (0, 254999));
Observe(SmallState, (0, 2042));
Observe(FailedStamp, (0, -3), (7, -3));
Observe(SmallState, (0, 3042));
Observe(WordStamp, (-1, 32772), (0, 32772));
Observe(SavedWord, (0, 65535));
Observe(FailedStamp, (3, -4));
Observe(SmallState, (0, 4012));
Observe(ByteOrder, (0, 327732769));
Observe(StoreSmall, (int.MinValue, 0), (0x1234ffff, 65535), (-1, -65535));
Observe(SmallBits, (0, 65534));
Observe(StoreSmall, (int.MaxValue, 65535), (-32768, -32768));
Observe(SmallBits, (0, 32767));
Observe(Starts, (0, 0));
Observe(Word, (0, 100));
Observe(Starts, (0, 1));
Observe(AddWord, (7, 107));
Observe(AddWord, (1, 108), (-8, 100), (3, 103));
Observe(Word, (0, 103));
Observe(Text, (0, 200));
Observe(Starts, (0, 2));
Observe(TextProperty, (-11, -11));
Observe(WordProperty, (-3, 100));
Observe(Both, (0, 689));
Observe(Reverse, (0, 67));

Observe(ReadCell, (0, 0));
Observe(WriteCell, (int.MaxValue, int.MaxValue));
Observe(CellProperty, (1, int.MinValue));
Observe(CellProperty, (1, int.MinValue + 1), (-1, int.MinValue), (0, int.MinValue));
Observe(ReadCell, (0, int.MinValue));
Observe(Word, (0, 100));
Observe(Text, (0, -11));
Observe(Starts, (0, 2));

Observe(WideWord, (0, 1));
Observe(WideText, (0, 2));
Observe(SetWideText, (int.MinValue, 0x76543210));
Observe(SetWideWord, (1, 0x12345678), (-1, 0x12345678), (int.MaxValue, 0x12345678));
Observe(WideReverse, (0, 0x76543210 - 0x12345678));
Observe(WideBoth, (0, 0x12345678 - 0x76543210));
Observe(WideText, (0, int.MinValue));
Observe(WideWord, (0, int.MaxValue));
Observe(BumpWideWord, (1, int.MinValue), (7, int.MinValue + 7));
Observe(WideWord, (0, int.MinValue + 7));
Observe(WideText, (0, int.MinValue));
Observe(ReadWideCell, (0, 0));
Observe(WriteWideCell, (-19, 17));
Observe(ReadCell, (0, int.MinValue));
Observe(ReadWideCell, (0, -19));
Observe(Starts, (0, 2));

Observe(ReadUnsigned, (0, 0));
Observe(SetUnsigned, (int.MaxValue, -1));
Observe(BumpUnsigned, (1, 0));
Observe(ReadUnsigned, (0, int.MinValue));
Observe(ReadWideCell, (0, -19));
Observe(SetUnsigned, (-1, -1));
Observe(BumpUnsigned, (1, 0), (2, 2));
Observe(ReadUnsigned, (0, 0));
Observe(DistinctUnsigned, (37, 37));
Observe(HighNativeOwner, (0, int.MinValue));
Observe(HighUnsignedOwner, (0, -1));
Observe(HighSignedOwner, (0, 37));

Observe(SignedBalance, (0, 0));
Observe(TaggedBalance, (0, 0));
Observe(UnsignedBalance, (0, 0));
// Each transfer adds one low word unit to credit and subtracts it from debit.
Observe(Transfer, (3, 2), (-5, 4), (1, 6));
Observe(TaggedBalance, (0, 0));
Observe(SignedBalance, (0, -1));
Observe(UnsignedBalance, (0, 0));
// Every addition after the first carries from the low word.
Observe(Accumulate, (1, 1), (-2, 0), (7, 8));
Observe(Transfer, (-1, 8), (int.MinValue, 10));
Observe(UnsignedBalance, (0, 8));
Observe(TaggedBalance, (0, -2147483647));
Observe(SignedBalance, (0, 2147483646));
Observe(Accumulate, (-9, 0), (int.MaxValue, int.MinValue));
Observe(UnsignedBalance, (0, int.MinValue));
Observe(SignedBalance, (0, 2147483646));
Observe(TaggedBalance, (0, -2147483647));

Observe(SingleSign, (0, 0));
Observe(DoubleSign, (0, 0));
Observe(SetZeros, (-1, -1));
Observe(SingleSign, (0, 1));
Observe(DoubleSign, (0, 0));
Observe(SetZeros, (1, 1));
Observe(DoubleSign, (0, 1));
Observe(SingleSign, (0, 0));
Observe(StorePrecision, (16777217, 16777217));
Observe(OtherPrecision, (0, 50));
Observe(ReadDouble, (16777217, 2));
Observe(ReadSingle, (0, 16777216));
Observe(BumpSingle, (1, 16777216), (2, 16777218));
Observe(BumpDouble, (1, 16777217), (2, 16777217));
Observe(ReadSingle, (0, 16777218));
Observe(ReadDouble, (16777217, 5));
Observe(OtherPrecision, (0, 50));
Observe(DoubleSign, (0, 1));
Observe(SingleSign, (0, 0));
Observe(FloatStarts, (0, 0));
Observe(SetZeros, (-1, -1));
Observe(SeedSingle, (0, 1));
Observe(FloatStarts, (0, 1));
Observe(SetZeros, (1, 1));
Observe(SingleSign, (0, 0));
Observe(SeedSingle, (0, 1));
Observe(SeedDouble, (0, 1));
Observe(FloatStarts, (0, 2));
Observe(SetZeros, (-1, -1));
Observe(DoubleSign, (0, 0));
Observe(SeedDouble, (0, 1));
Observe(SeedReverse, (0, 24));
Observe(SeedPair, (0, 18), (1, 18), (2, 18));
Observe(FloatStarts, (0, 2));
Observe(TextLength, (0, -1));
Observe(FirstItem, (0, -1));
Observe(ReplaceRoots, (4, 4), (-9, -9));
Observe(KeepAliases, (6, -3));
Observe(ReadLabels, (0, 12));
Observe(ReadItems, (0, 591));
Observe(AddItem, (2, -7), (3, -4), (5, 1));
Observe(ReadOriginal, (0, 3));
Observe(ReadItems, (0, 601));
Observe(ReplaceRoots, (27, 27));
Observe(TextLength, (0, 5));
Observe(FirstItem, (0, 27));
Observe(AddAlias, (7, 8), (-3, 5));
Observe(ReadOriginal, (0, 7));
Observe(ReadLabels, (0, 12));
Observe(ReadItems, (0, 605));
Observe(FirstItem, (0, 27));
Observe(ClearRoots, (0, 0));
Observe(TextLength, (0, -1));
Observe(FirstItem, (0, -1));
Observe(ReadOriginal, (0, 7));
Observe(ReadItems, (0, 605));
Observe(ReadLabels, (0, 12));
Observe(CurrentCounter, (0, -1));
Observe(EmptyActions, (0, 1));
Observe(CurrentPeer, (0, -1));
Observe(ReplaceCounter, (7, 7), (4, 4));
Observe(SaveCounters, (9, 4));
Observe(CurrentCounter, (0, 4));
Observe(CurrentPeer, (0, 10));
Observe(SavedPair, (0, 904));
Observe(AddNext, (1, 10), (-3, 7));
Observe(SavedPair, (0, 704));
Observe(ReplaceCounter, (99, 99));
Observe(OriginalPair, (0, 704));
Observe(BindCounters, (13, 13));
Observe(EmptyActions, (0, 0));
Observe(UpdateOriginal, (2, 6), (3, 9));
Observe(UpdateNext, (1, 8));
Observe(UpdatePrivate, (-1, 12));
Observe(SavedPair, (0, 809));
Observe(CurrentCounter, (0, 99));
Observe(DropCounters, (0, 0));
Observe(CurrentPeer, (0, 10));
Observe(CurrentCounter, (0, -1));
Observe(UpdatePrivate, (7, 19), (-2, 17), (1, 18));
Observe(UpdateNext, (10, 18));
Observe(UpdateOriginal, (-2, 7));
Observe(OriginalPair, (0, 1807));
Observe(DropActions, (0, 0));
Observe(CurrentPeer, (0, -1));
Observe(EmptyActions, (0, 1));
Observe(OriginalPair, (0, 1807));
Observe(LocalScale, (0, 0));
Observe(LocalScale, (1, 1), (2, 3), (-4, -1));
Observe(LocalScale, (3, 2));
Observe(Reentries, (0, 0));
Observe(RecWord, (0, 36));
Observe(RecWord, (1, 36));
Observe(RecText, (0, 37));
Observe(Reentries, (0, 2));

Observe(Attempts, (0, 0));
Observe(Fail, (0, null));
Observe(Attempts, (0, 1));
Observe(SetDivisor, (7, 7));
Observe(Good, (0, 12));
Observe(ReadWideFail, (0, null));
Observe(ReadWideGood, (0, 12));
Observe(Retry, (0, null));
Observe(Attempts, (0, 2));
Observe(SetDivisor, (0, 0));
Observe(Good, (0, 12));
Observe(Fail, (1, null));
Observe(Attempts, (0, 2));
Observe(Word, (0, 100));
// The public ABI is owner-thread only. The internal execution test serializes
// the same image and static state across the same groups of calls.
FieldAt(wrappers.GetMethod("LocalNumber")!, 0, 0x7f, typeof(LocalSlot<int>), "0608", "Number");
FieldAt(wrappers.GetMethod("LocalWide")!, 0, 0x7f, typeof(LocalSlot<int>), "060A", "Wide", typeof(long));
FieldAt(wrappers.GetMethod("LocalIntItem")!, 0, 0x7e, typeof(LocalValue<int>), "061300", "Item");
FieldAt(wrappers.GetMethod("LocalLongItem")!, 0, 0x7e, typeof(LocalValue<long>), "061300", "Item", typeof(long));
if (!typeof(LocalSlot<int>).GetField("Number")!.IsDefined(typeof(ThreadStaticAttribute)) ||
    typeof(ThreadCounts).GetField("Shared")!.IsDefined(typeof(ThreadStaticAttribute)))
    throw new InvalidDataException("Expected the runtime ThreadStatic marker only on the local");
using var threadTrace = new StreamWriter("threads.txt");
void Step(int phase, Func<int, int> method, int input, int expected)
{
    int value = method(input);
    if (value != expected)
        throw new InvalidDataException($"Thread group {phase} {method.Method.Name}: expected {expected}, got {value}");
    threadTrace.WriteLine($"{phase} {method.Method.Name} {input} {value}");
}
void Worker(ThreadStart run)
{
    Exception? failure = null;
    var thread = new Thread(() => { try { run(); } catch (Exception error) { failure = error; } });
    thread.Start();
    thread.Join();
    if (failure != null) throw new InvalidDataException("Thread trace failed", failure);
}

Step(0, ReadLocalRefs, 0, -1);
Step(0, SetLocalRefs, 7, 7);
Step(0, LocalNumber, 7, 107);
Step(0, LocalWide, 2, 3);
Step(0, LocalPlain, 6, 6);
Step(0, LocalShared, 5, 5);
Step(0, LocalIntItem, 11, 11);
Step(0, LocalLongItem, -3, -3);
Worker(() =>
{
    Step(1, LocalNumber, 0, 0);
    Step(1, LocalWide, -1, -1);
    Step(1, LocalText, 2, 202);
    Step(1, LocalFraction, 1, 18);
    Step(1, LocalNumber, 9, 9);
    Step(1, LocalOrder, 0, 202009);
    Step(1, LocalPlain, 12, 12);
    Step(1, LocalShared, 1, 6);
    Step(1, LocalIntItem, 3, 3);
    Step(1, LocalLongItem, 4, 4);
});
Worker(() =>
{
    Step(2, LocalOrder, 0, 0);
    Step(2, LocalCommon, 0, 12);
    Step(2, LocalWide, 0, 0);
    Step(2, LocalFraction, 0, 0);
    Step(2, LocalShared, 1, 7);
    Step(2, LocalPlain, 0, 0);
    Step(2, LocalIntItem, 0, 0);
    Step(2, LocalLongItem, 0, 0);
});
Step(3, LocalOrder, 0, 107);
Step(3, LocalText, -7, -7);
Step(3, LocalNumber, -1, 106);
Step(3, LocalWide, 4, 7);
Step(3, LocalFraction, 3, 3);
Step(3, LocalPlain, -1, 5);
Step(3, LocalShared, 0, 7);
Step(3, LocalCommon, 0, 12);
Step(3, LocalIntItem, 1, 12);
Step(3, LocalLongItem, 1, -2);
// Once both initializers have run, every new worker sees zero in its own
// slots. Work is serialized and each Thread is joined before the next one.
for (int i = 1; i <= 96; ++i)
{
    int value = i;
    Worker(() =>
    {
        int group = value + 3;
        Step(group, ReadLocalRefs, 0, -1);
        Step(group, SetLocalRefs, value, value);
        Step(group, ReadLocalRefs, 0, value * 7 + 15 + ((value & 1) != 0 ? 3 : 1));
        Step(group, LocalNumber, 0, 0);
        Step(group, LocalText, value, value);
        Step(group, LocalWide, -value, -value);
        Step(group, LocalLongItem, value * 2, value * 2);
        Step(group, LocalIntItem, value, value);
        Step(group, LocalOrder, 0, value * 1000);
        Step(group, LocalShared, 1, 7 + value);
    });
}
Step(100, LocalShared, 0, 103);
Step(100, LocalNumber, 0, 106);
Step(100, LocalText, 0, -7);
Step(100, LocalCommon, 0, 12);
Step(100, LocalPlain, 0, 5);
Step(100, LocalLongItem, 0, -2);
Step(100, ReadLocalRefs, 0, 67);
if (!typeof(Roots<string>).GetField("ThreadLabel")!.IsDefined(typeof(ThreadStaticAttribute)) ||
    !typeof(History<int>).GetField("Local")!.IsDefined(typeof(ThreadStaticAttribute)))
    throw new InvalidDataException("Expected a thread-local string and object");
Observe(ThreadRoot, (0, 5));
Observe(TextLength, (0, 12));
Observe(ThreadCounter, (12, 12), (-2, -2));
Observe(CurrentCounter, (0, -2));
Observe(ThreadCheck, (0, 3));
Observe(GetLocal, (0, -1), (1, -1));
Observe(PutLocal, (9, 910), (6, 607), (17, 1718));
Observe(GetLocal, (0, 607), (1, 1718));
Observe(ExportLocal, (0, 17));
Observe(PutLocal, (-1, -1));
Observe(ImportLocal, (0, 1718));
Observe(CurrentCounter, (0, -1));
Observe(PutLocal, (-2, -1));
Observe(GetLocal, (1, -1), (0, -1));
Observe(LocalKinds, (0, -1), (1, -1));
Observe(LocalKinds, (4, 444), (3, 333), (0, 444));
Observe(LocalKinds, (1, 333), (-1, -1), (-2, -1));
var put = wrappers.GetMethod(nameof(PutLocal))!;
var getLocal = wrappers.GetMethod(nameof(GetLocal))!;
int left = FieldAt(put, 5, 0x7f, typeof(LocalPair<string, Counter>), "061301", "Item", typeof(Counter));
int right = FieldAt(put, 12, 0x7f, typeof(LocalPair<int, Counter>), "061301", "Item", typeof(Counter));
if (left == right || left != FieldAt(getLocal, 10, 0x7f, typeof(LocalPair<string, Counter>),
        "061301", "Item", typeof(Counter)) ||
    right != FieldAt(getLocal, 17, 0x7f, typeof(LocalPair<int, Counter>), "061301", "Item", typeof(Counter)) ||
    getLocal.GetMethodBody()!.GetILAsByteArray()![22] != 0x50 || put.GetMethodBody()!.GetILAsByteArray()![23] != 0x51 ||
    !typeof(LocalPair<int, Counter>).GetField("Item")!.IsDefined(typeof(ThreadStaticAttribute)) ||
    !typeof(LocalPair<int, Counter>).GetField("Frozen")!.IsInitOnly)
    throw new InvalidDataException("Expected two typed thread static addresses, ldind.ref and stind.ref");
int frozen = FieldAt(wrappers.GetMethod(nameof(FrozenLocal))!, 0, 0x7e,
    typeof(LocalPair<int, Counter>), "061301", "Frozen", typeof(Counter));
int peer = FieldAt(wrappers.GetMethod(nameof(PeerLocal))!, 0, 0x7e,
    typeof(LocalPair<string, Peer>), "061301", "Item", typeof(Peer));

// Only NovaCLR consumes these two negative copies. Replace a single field
// token on one branch of PutLocal, preserving all other signatures and IL.
void AlterPut(string path, int index, int token)
{
    var bytes = File.ReadAllBytes(wrappers.Assembly.Location);
    var body = put.GetMethodBody()!.GetILAsByteArray()!;
    int start = bytes.AsSpan().IndexOf(body);
    if (start < 0 || bytes.AsSpan(start + 1).IndexOf(body) >= 0 || body[index] != 0x7f)
        throw new InvalidDataException("Missing unique address instruction");
    BinaryPrimitives.WriteInt32LittleEndian(bytes.AsSpan(start + index + 1), token);
    File.WriteAllBytes(path, bytes);
}
AlterPut("readonly.dll", 12, frozen);
AlterPut("mismatch.dll", 5, peer);

using var lifetimes = new StreamWriter("lifetimes.txt");
void Record(int phase, Func<int, int> method, int x, int? expected)
{
    int? value;
    try { value = method(x); }
    catch (DivideByZeroException) when (expected == null) { value = null; }
    if (value != expected)
        throw new InvalidDataException($"Phase {phase} {method.Method.Name}({x}) expected {expected}, got {value}");
    lifetimes.WriteLine($"{phase} {method.Method.Name} {x} {value ?? 0} {(value.HasValue ? 0 : 6)}");
}
Record(0, GetLocal, 0, -1);
Record(0, GetLocal, 1, -1);
Record(0, PutLocal, 2, 203);
Record(0, PutLocal, 1, 102);
Record(0, ExportLocal, 0, 1);
Worker(() =>
{
    Record(1, GetLocal, 1, -1);
    Record(1, ImportLocal, 0, 102);
    Record(1, PutLocal, 11, 1112);
    Record(1, ExportLocal, 0, 11);
    Worker(() =>
    {
        Record(2, GetLocal, 0, -1);
        Record(2, ImportLocal, 0, 1112);
        Record(2, PutLocal, 31, 3132);
        Record(2, ExportLocal, 0, 31);
    });
    Record(3, GetLocal, 0, 102);
    Record(3, GetLocal, 1, 1112);
    Record(3, ImportLocal, 0, 3132);
    Record(3, ExportLocal, 0, 11);
});
Record(4, GetLocal, 1, 102);
Record(4, GetLocal, 0, 203);
Record(4, ImportLocal, 0, 1112);
Record(4, CurrentCounter, 0, -1);
Worker(() =>
{
    Record(5, GetLocal, 1, -1);
    Record(5, FaultLocal, 13, null);
});
Record(6, GetLocal, 0, 1112);
Record(6, GetLocal, 1, 102);
Record(6, PutLocal, -1, -1);
Record(6, PutLocal, -2, -1);
Record(7, LocalKinds, 4, 444);
Record(7, LocalKinds, 3, 333);
Worker(() =>
{
    Record(8, LocalKinds, 0, -1);
    Record(8, LocalKinds, 1, -1);
    Record(8, LocalKinds, 5, 535);
    Record(8, LocalKinds, 6, 646);
});
Record(9, LocalKinds, 1, 333);
Record(9, LocalKinds, 0, 444);
Record(9, LocalKinds, -1, -1);
Record(9, LocalKinds, -2, -1);
Console.WriteLine(Environment.Version);
Console.WriteLine($"StaticCases methods={names.Count} single={singles} batch={batches} rows={rows} failures={failures}");
