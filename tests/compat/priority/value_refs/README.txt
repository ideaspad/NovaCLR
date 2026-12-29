TASK-028、TASK-031  值类型直接调用

Program.cs 用 System.Reflection.Metadata 在独立的 ValueRefs.dll 中生成
16 个静态入口，每个入口只有一个待核对的 MemberRef。Oracle 解析
实际 IL 的 call 指令和目标声明，使用微软 .NET 10.0.14 执行 0、1、
-1、Int32.MinValue、Int32.MaxValue 五个输入，生成 cases.tsv。

TASK-028
  Nullable<int> 的 Equals(object)、GetHashCode、ToString、op_Implicit 和
  op_Explicit，输入均有值。隐式转换再调用 GetValueOrDefault 读出结果。
  System.Enum 的 Equals(object)、GetHashCode、ToString，接收者为本地
  Int32 枚举 Code 的装箱值。Code 没有命名常量，测试数字格式。

TASK-031
  Index 与 Range 的 Equals(object)、GetHashCode、ToString。使用输入的
  低 31 位构造正向和反向索引，与装箱副本比较。Range.GetHashCode
  仅核对同一进程内重复调用的一致性，第二次调用令牌为 0A000016。
  ArraySegment<int> 的 Equals(object) 和 GetHashCode。仅验证默认值与
  装箱整数比较为假和无底层数组时的零哈希。

ToString 均比较返回值的 UTF-16 长度。这里的计数只反映实际命中的
声明，不覆盖所有字符串内容、区域设置、参数类型或异常路径。

在仓库根目录运行。$build 为含优先组双宿主的 CMake 构建目录，
$out 为尚未创建的证据目录。

    $p = "$build/tests/compat/priority"
    python -B tests/compat/priority/value_refs/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output $out

普通与插桩宿主都必须匹配全部参考输出。sites.tsv 是无头的六列目标
清单，依次为调用者、IL 偏移、操作码、目标令牌、入口、方法令牌。
raw.tsv 保留完整执行记录，target.tsv 按目标令牌筛选，并逐行验证其
内容和顺序。每一目标在独立方法中连续执行五次，辅助调用不计数。

Windows x64 Release 作者复验，两个宿主均通过 16 个入口、80 组输入。
原始 190 条命中，目标 80 条。SHA-256 如下。

    ValueRefs.dll  bb0d1ad6c924dd2e2269fbcfa802bbec5b6034a3010f56a235a1e0dffc8ef570
    cases.tsv      336ca327aa1bc73f5d5b8afd2bc26c03b84b5c6adcc24b31c0f8dffb44e44388
    sites.tsv      57e06a8f9426fd9810bf3c5e44aa97e988c9b3cbabc4e27f963c1f8dbaad7597
    raw.tsv        66e6a2c9f91ee6fe859ba7938445c9d07a3f40c111251098879f001ac5dee02f
    target.tsv     b9ee1fb9e6c4a6fc0c260ce1086904f3141c15e0da9e4042e399a015006b62e4
