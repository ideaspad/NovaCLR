TASK-027   Object.ReferenceEquals(Object, Object) 的显式调用

前置需要 Python 3.11+、.NET SDK 10、.NET 10.0.14 运行时以及启用 NOVACLR_COMPAT_TESTS
的根构建目录 $b。Windows x64 Developer PowerShell 复验方法如下。

cmake --build $b --target compat_priority priority_plain
$p = "$b/tests/compat/priority"
python -B tests/compat/priority/object_refs/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"

使用 --output 指定新目录可保留全部输入和实跑轨迹。程序退出 0 表示普通、插桩两种宿主均通过。
异常退出会保留当前工作目录并报告路径。此组件单独生成 ObjectRefs.dll，不改动 Priority.dll。

直接编译 C# 的 ReferenceEquals 调用可能生成比较指令。Oracle.csproj 使用 C# 14 调用
System.Reflection.Metadata 写出标准 DLL。每个标量入口都包含真实 call，MemberRef 指向
[System.Runtime]System.Object.ReferenceEquals，签名 0002021C1C。PEReader 复核程序集版本、
公钥令牌、类型、成员、签名及每个方法末尾的 call 和 ret，将位置与令牌写入 sites.tsv。

输入为 0、1、-1、Int32.MinValue 和 Int32.MaxValue。八个入口分别测试两端为空、左空、右空、
同一装箱引用、同值的两个装箱、两个新建零长数组、同一字符串字面量和分支合流后的引用。
微软 .NET 10.0.14 在本地加载 DLL 得到 cases.tsv。两个 NovaCLR 进程分别通过 C ABI 重放，
各自核对全部结果。插桩进程写 raw.tsv，每条调用的调用者、偏移、操作码、成员令牌、
入口及方法令牌都必须与预期匹配且各出现五次。

wrong.dll 只改签名返回类型，令 Boolean 变成同栈宽的 Int32。反例只给 NovaCLR。
每行须报告状态 5，输出哨兵完好，诊断命中原始方法与调用偏移，wrong-raw.tsv 为空。
Windows x64 作者自检两个宿主各通过 40 行正例和 40 行错签拒绝。生成的 ObjectRefs.dll
SHA256 为 98ba6f5fbea3f2b39c26b191e662393f9afa57435f472c79b33506a4fc8a674c。
此验证不覆盖跨映像持久化对象、线程静态字段和垃圾回收行为。
