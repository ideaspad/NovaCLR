同模块泛型静态字段 · 闭合类型的独立状态

设计与边界
  用 C# 14 编译单独的 StaticExec.dll。微软 .NET 10.0.14 先按确定顺序
  调用每个 i32(i32) 入口，记录实际结果和异常。公开 C11 宿主从同样的
  初态按顺序重放，同一批次内各行也要看到上一行的写入。不重复提交
  已有副作用的标量调用。直接字段访问和静态属性访问交替读写同一闭合，
  在同一方法中改用另一闭合，并验证同名字段不会合并。

  Slot<int> 和 Slot<string> 的 int 与 long 均按闭合类型和字段隔离。
  Cell<int> 和 Cell<long> 的静态 !0 分别绑定为 int 和 long。
  Recursive<T> 在初始化中再次调用自身的静态方法，观察已写入值。
  Broken<int> 首次类型初始化除零。改变分母后，Broken<string> 应成功，
  Broken<int> 应继续报告原始失败，计数器不得再次增加。
  静态引用覆盖 string、int[]、同模块普通非泛型类及本地非泛型委托。
  可直接声明或通过 !n 闭合。此夹具未覆盖泛型实例字段、任意 System.Object、
  跨模块泛型和并发初始化。线程静态引用详见第 20 至 26 条。
  另见 vectors/README.txt 中独立的 T[] 静态字段夹具，覆盖 int 与 object
  两种元素替换、双映像隔离和工作线程退出后的对象图保活与回收。
  线程静态另由内部 C++ 宿主依序切换 99 条线程，共用一个映像的
  StaticState。额外的生存期对照让多个线程同时存活，逐次交接执行权。
  公开 C ABI 仍拒绝跨线程调用，未测试并行写同一状态。

验收判据
  1. 微软端核对闭合字段 MemberRef。Slot<int> 和 Slot<string> 的 Value
     分别通过不同的令牌访问，字段签名为 0608。Cell<int>.Value 的声明
     签名为 061300，替换后为 Int32。静态属性的 get 和 set 分别解出
     同一声明和闭合参数，读写必须共享同一字段。
  2. Slot<int> 首次读取为 100，三行批次内连续修改到 103，Slot<string>
     首次读取为 200。两个闭合分别改为 100 和 -11，Both 和 Reverse
     在一个入口内按相反顺序读二者，按权重应得 689 和 67。Cell<int>
     首先读到 0，写入 Int32 最大值并经属性自增，应回绕到最小值，
     两种 Slot 的值和初始化次数均不变。
  3. Recursive<T>.Value 为 readonly。构造器首次写入后调用 Read，读取
     部分初始化结果，第二次在构造器内写入。两种闭合结果为 36、37，
     合计只进入两次构造器。Broken<int> 首次初始化时分母为 0，
     将分母改为 7 后 Broken<string> 应得到 12。首次失败、经只读 long 字段、
     经 Read 重试和再次直接读取四次均须返回状态 6，保留输出并定位到
     .cctor 的 IL_0013。两种闭合合计只有两次初始化尝试。
  4. 两个 Slot 的 Wide 字段签名为 060A，初始化的高半部应分别为 1、2。
     按相反顺序访问并交错改写，高半部分别取 Int32 最大值、最小值。
     WideReverse 和 WideBoth 以相反顺序读取低半部。BumpWideWord 以
     ldsflda 取同一字段的地址，跨越有符号边界后再次直接读取，不能改变
     另一实例。Cell<long>.Value 的声明签名仍为 061300，应从 0 变到
     高半部为 -19，Cell<int>.Value 保留原值。
  5. Cell<ulong>.Value 的签名 061300 闭合为 UInt64。经 ldsflda 取址写入，
     从 0x7FFFFFFFFFFFFFFF 加 1 后高位应为 0x80000000，UInt64 最大值
     加 1 应回绕到 0，Cell<long> 的高位仍为 -19。Unsigned<T>.Value
     声明为 060B，分别在 T 为 long、ulong、nuint 时写入不同值，
     按逆序读出的高位依次为 0x80000000、0xFFFFFFFF 和 37。
     这里 nuint 是闭合类型实参。原生整数字段存储本身仍不在本组范围内。
  6. Cell<float> 与 Cell<double> 的 !0 字段从正零开始，交错写入异号
     零后跨调用以倒数的正负核对符号位。Floating<int> 静态字段的签名为
     060C 和 060D。写入 16777217 与 16777217.25 后，Single 应舍入到
     16777216，Double 应保留小数。分别取址、批次累加，再从独立入口读取，
     结果为 16777218 和 16777217.625。Floating<string> 的两个同名字段
     依逆序读取，组合后仍为 50。最后再次核对两种零的符号。
  7. Seed<float> 先经静态方法初始化，Seed<double> 后经字段读取初始化。
     两种闭合的显式构造器均将当时 Cell<T>.Value 的负零复制到只读 !0
     字段 Initial。改变源字段为正零后，先前的负零必须仍可观察。每次
     构造还回调自身静态方法读取已写入的 Single 字段来计算 Double 字段。
     两组 Scale、Bias 分别为 (1.5, 1.625) 和 (2.5, 2.625)。逆序、正序
     组合读取应为 24、18。批次调用后两种闭合合计仍仅初始化两次。
  8. Account<TTag, TValue>.Balance 的签名为 061301，按 !1 选择字段类型。
     (long, long)、(ulong, long)、(long, ulong) 三种闭合各有独立的
     MemberRef。每种闭合的 ldsflda 与 ldsfld 应指向相同字段。Transfer
     同时对前两种闭合取址，一加一减，低 32 位之差应为 2、4、6，穿插
     第三种闭合的累加后续为 8、10。Accumulate 每次加数的低 32 位
     均为 UInt32 最大值，第二次开始每行产生进位。两批结束后三者的
     高 32 位按 Int32 读取分别为 2147483646、-2147483647 和 Int32 最小值。
  9. Cell<string>.Value 和 Cell<int[]>.Value 初始均为 null。ReplaceRoots
     批量写入后，Roots<string> 与 Roots<int[]> 的显式初始化器分别把
     当时的字符串和数组引用写入 readonly !0。KeepAliases 同时访问两个
     闭合，按相反次序读 Label、Items，核对 060E 和 061D08 的独立字段。
     从源数组入口累加到 1，更换源数组后从别名入口继续累加到 5。新数组
     首项仍为 27。将两种源引用都置空并执行 GC.Collect 后，源应回到 null，
     通过只读引用读取的首项加字符串长度仍为 7，两个 Items 加权为 605，
     两个 Label 的长度加权为 12。本组未断言原对象已被回收。
 10. ThreadRoot 先写普通字段再写线程静态字符串。微软核对字段标记，
     两个宿主都核对结果 5 和普通字段长度 12。ThreadUnsupported 改用
     LocalValue<object>，先尝试写入普通字段。原生单次及两行批次均应
     返回状态 5，哨兵不变，后续第一次 TextLength 仍应观察到 null。
 11. Counter 与 Peer 的字段布局相同。两者的 Cell<T>.Value 都声明为 !0，
     闭合后 MemberRef 必须不同，写入 4 和 10 后分别读回。History<T>
     的 Saved 和 Action 直接声明为本地类和委托，按字段签名中的 TypeDef
     令牌校验。Roots<Counter>.Original 在显式初始化时保留首次引用，
     先更新关联对象 Next，再替换源对象，原引用对加权读数仍为 704。
 12. 三个委托调用同一 Add 方法，目标分别是原对象、关联对象与仅由委托
     持有的独立对象。清除源及 Saved 引用并执行 GC.Collect 后，独立对象
     经三行批次的值为 19、17、18，Peer 仍为 10。更新另两个目标后读取
     Original 及 Next，加权为 1807。清空委托和 Peer 后再次强制回收，
     委托与 Peer 均应为 null，原对象及其 Next 仍可通过 Original 读取。
     不据此推断不再可达的对象已经释放。
 13. ThreadCounter 在访问线程静态 Counter 前写入普通 Cell<Counter>。
     批次写入 12 和 -2 后 CurrentCounter 应为 -2。ThreadCheck 触发
     GC 后从线程静态字符串和对象分别取出长度 5 和字段 -2，相加为 3。
 14. statics.txt 每组第一行是方法名和行数。后续每行依次记录输入、
     微软返回值及预期 ABI 状态。异常行的数值列为占位，C11 另设哨兵
     比对。重复解析同一方法应得相同句柄，批次结果后额外检查一项哨兵。

 15. LocalScale 在公开 C11 单次和批量调用间保留 LocalValue<double>.Item。
     初始读数为 0，批次内依次为 1、3、-1，末次为 2。下个上下文重新从
     0 开始。
 16. 微软另以主线程、第一条工作线程、第二条工作线程、主线程的次序
     写入 threads.txt，每行依次为组号、入口名、输入和实际返回。每一
     工作线程完成后才继续。C++ 使用同一 DLL 的 12 个已验证计划重放，
     再换全新的 StaticState 复跑。前四组分别为 8、10、8、10 行。
     LocalSlot<int> 的初始化在主线程首次触发，LocalSlot<string> 则在
     第一条工作线程触发。初始化器写入的线程静态值只在触发线程可见，
     普通字段 Common 则跨线程共享，组合读数应为 12。取址后传入另一
     方法修改、宽整数和 Double、!0 分别闭合为 int 与 long 都要隔离。
     自定义同名 Decoy.ThreadStaticAttribute 不应触发隔离，最终共享值为 7。
 17. 利用内部静态状态把已有键数补到 65536。新线程静态槽应拒绝并返回
     状态 7，同一线程已有的槽仍能更新到 22，普通非泛型字段仍可写入。
     另在 65535 个键时启动工作线程，占用最后一个宽槽并验证新增槽拒绝。
     该线程退出后主线程应能申请新的整型槽，原来的宽值也要从存储中消失。
 18. 第 4 至 99 组各用一条新工作线程，每组 10 行。第 100 组主线程复读
     7 行，普通共享值为 103，原线程的 LocalNumber 仍为 106，共 1003 行。
     比较第 3 和第 100 组结束时的键数、整数槽数及宽槽数，三者均须相等。
     微软只给出返回值参照，槽位计数属于内部资源断言。
 19. 嵌套两层工作线程，内层退出后保留外层与主线程的独立值。再让同一
     工作线程依次访问两份状态并强制 GC，主线程在两份状态下仍隔离。
     普通泛型静态字段可复用空槽，已有字段和初始化器的槽号不得冲突。
     回收点为退出后同一状态的下一次串行执行，或随映像销毁释放。
 20. 同一 LocalValue<T>.Item 分别闭合为 int[]、string、Counter，两个
     History<T>.Local 字段声明相同而闭合拥有者不同。ThreadCounts.Work
     直接用非泛型 FieldDef，只有委托持有对应的第五个 Counter。工作线程
     首次读取必须全部为空。写入后强制 GC，通过数组长度与首元素、字符串
     长度、对象及其子对象、两个 Local 字段和委托目标的值计算结果。
     主线程写入 7，其他线程依次写入 1 至 96，最后主线程仍应得到 67。
 21. 独立检查读写真实 DLL 的 LocalBytes 入口，强制 GC 后查看该映像的
     GC.GetTotalMemory(false)。工作线程退出后对象图应在下一次串行调用
     撤去根，回收后恢复基线。工作线程的 1 MiB 数组另被普通静态字段
     持有时，退出后仍应保活，清空普通字段后才释放。主线程数组不受影响。
 22. 标量和引用槽共用同一个 65536 键上限，满时申请新引用槽返回状态 7。
     新建状态，顺序启动工作线程，每次分配 1 MiB 数组后退出。每轮强制 GC
     使活字节回到空状态，至多 16 次仍应触发原有累计分配上限并返回状态 7。
     本组不把微软进程内存数值当作 NovaCLR 堆大小，也不测量进程驻留集。
     字符串仍由映像字符串池管理，撤去线程根不代表池内字面量释放。
 23. LocalPair<TTag, TValue>.Item 是标记 ThreadStatic 的 !1 字段。PutLocal
     在 IL_0005 与 IL_000C 分别为 string 和 int 标签的 Counter 字段取址。
     两个地址在 IL_0011 合流。右侧托管调用先执行 GC 再创建一对互相引用
     的节点，IL_0017 用 stind.ref 写回。GetLocal 从对应的两个字段取址，
     在 IL_0016 通过 ldind.ref 读取。闭合目标按实际分支选择，读取两条
     字段链应得到各自的值。仅验证求值栈内借用，不涵盖任意 ref 传参、
     持久化托管地址、跨映像字段、异步上下文或任意数组元素类型。
 24. 微软对照先验证字段签名和令牌，再从原 DLL 各生成一份拒绝用副本。
     readonly.dll 把写入目标的一条分支改为只读的 Frozen，必须在
     IL_0017 拒绝间接写。mismatch.dll 改为布局相同的不同类 Peer，
     必须在 IL_0011 拒绝合流。仅 NovaCLR 消费这两份副本。单次及两行
     批次都应返回 3，保留结果哨兵，随后 GetLocal 两个分支仍读到空值。
 25. lifetimes.txt 依次记录阶段、入口、输入、微软结果和状态。主线程、
     外层和内层工作线程在阶段 0 至 4 通过普通静态字段转交引用，内层
     退出后外层仍能取得它发布的环。阶段 5 在写入后除零，工作线程
     退出后其私有环必须释放。阶段 6 清空最后的根，强制 GC 后回到初值。
     按同一映像两个环的存活量求单环大小，阶段 0 至 6 逐项核对存活环数
     2、3、4、4、2、3、0，独立核对静态槽数 3、5、7、5、3、4、3。
     阶段 7 至 9 用条件 ref 在普通 FieldDef 与闭合泛型 MemberRef 间
     选择线程静态 string、int[] 和委托。退出工作线程后仅主线程仍保有
     两组引用。全部清空后回到相同基线。共 37 行、4 个工作线程。
 26. 内部宿主另通过公开 ABI v1 创建独立上下文，在工作线程上依次调用
     解析、单次调用、批量调用和销毁，均应返回 8，输出哨兵和所有者值不变。
     所有者销毁后，另一个线程重新创建上下文，再完整验证一次。

复验从根目录执行，需 Python 3.11+、.NET 10 SDK、MSVC x64 和 Ninja
  python -B tests/compat/generic_static_exec/verify.py --reference-only
  cmake -S . -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
  cmake --build <build> --target compat_generic_static_exec -j1
  ctest --test-dir <build> -j1 -R "^compat_generic_static_exec$" --output-on-failure -V
  python -B tests/compat/generic_static_exec/verify.py --native <exe> --threads <thread-exe> --output <新目录>
  <exe> <新目录>/bin/Oracle/release/StaticExec.dll <新目录>/statics.txt <新目录>/readonly.dll <新目录>/mismatch.dll
  <thread-exe> <新目录>/bin/Oracle/release/StaticExec.dll <新目录>/threads.txt <新目录>/lifetimes.txt
  <thread-exe> 是 compat_generic_thread_statics，只有 --native 时只跑公开宿主。
  微软参照和宿主实测分别判定。撤回涉及本目录与上级注册。

2026-12-18 作者自检及独立链接
  3b234c8 工作树，Windows x64、SDK 10.0.403、Microsoft .NET 10.0.14、
  C# 14 Release。首轮参照误将异常的 TypeName 与构造后的类型全名比较，
  微软实际抛出 The type initializer for 'Broken`1' threw an exception.
  改按泛型定义名核对，保留内部 DivideByZeroException 和两种闭合分开
  观测的断言。两次生成得到相同文件，SHA-256 如下。
  StaticExec.dll 89fcde49f0d6ee83a62e33aac57ca3981a5fb775685947f937cf981df1b4252a
  statics.txt    12bb0fce175e484e07f56ee15c7882d816c0aae59f167f8934652b2f41b89b6c

  在 F:/nclr-build/generic-static-1797567884644 以 MSVC 19.44.35229
  /std:c11 /W4 /WX /utf-8 /O2 /DNDEBUG /MD 直链公开 C11 宿主。
  首次链接 next-1797567376774/all/novaclr.lib，摘要为
  20d534bdd5e189719f55fce97935cc95cd08d20255194ce50eecce13840ce693。
  旧库首个差异如下。
  Word step=1 row=0 input=0 expected=100 actual=591751049 status=5 expected_status=0
  generic static line 94: mismatched call
  invoke: 0x0600000D IL_0000: unsupported IL opcode [StaticExec.dll!StaticCases.Word]

  更换为 next-1797567376774/rapid/novaclr.lib，摘要为
  c3fbfa1467cda183581d6684a8b8fd48395c8a99844cffaeba960fd65cc51485。
  对保留文件离线回放和 --native 重新生成输入均通过，输出为
  StaticCases methods=19 single=35 batch=2 rows=41 failures=3。
  其中 failures 指预期的类型初始化异常行。上述证据为独立链接复跑，
  根 CMake 注册和安装树消费需以对应集成检查为准。


2026-12-27 宽字段作者自检
  Windows x64、SDK 10.0.403、微软 .NET 10.0.14、MSVC 19.44 Release。
  对同一份 DLL 和 statics.txt 使用公开 C11 宿主重放。起始工作树在 Word
  的第一行返回状态 5，输出保留为哨兵，初始诊断如下。
  invoke: 0x06000001 IL_0029: expected closed Int32 static field [StaticExec.dll!Slot`1..cctor]

  重编译 generic_field.cpp、plan.cpp、verify.cpp 和 execute.cpp，链接
  同一基线的其余对象后，宿主与微软参照输出一致。
  StaticCases methods=30 single=51 batch=4 rows=62 failures=4
  StaticExec.dll d20defd1eae15cc17250120c7d821fc9bbc780260a5916885cceb54aace8b7da
  statics.txt    247e7bcef5145055e7f1f31442175247f037d0895deb064f1f9927182bb0d261
  上述摘要为 SHA-256。仅验证同模块普通静态 Int32 和 Int64 的解释执行。

2026-12-27 UInt64 增量作者自检
  Windows x64、SDK 10.0.403、微软 .NET 10.0.14、MSVC 19.44 Release。
  原库 ReadUnsigned 的第一行在 IL_0000 返回状态 5，保留输出哨兵。
  单独重编译 generic_field.cpp 与同一基线静态库链接，微软与宿主结果一致。
  StaticCases methods=37 single=62 batch=5 rows=75 failures=4
  SHA-256
  StaticExec.dll 340448aad0cc4a642b9b61ae62b30594a3d1a4562c6645ac82bc1039689e84e7
  statics.txt    c46869953a02944ec2a7aefa1c3a8ecefd84eee8012fde38b99afd1cba5319aa

2026-12-27 浮点字段增量作者自检
  Windows x64、SDK 10.0.403、微软 .NET 10.0.14、MSVC 19.44 Release。
  原库 SingleSign 首次在 IL_0005 拒绝闭合浮点字段，返回状态 5，哨兵未变。
  单独重编译 generic_field.cpp 和 verify.cpp，链接同一基线其余对象。
  公开 C11 宿主与微软结果一致，4 个异常行均为预期的初始化失败。
  StaticCases methods=46 single=79 batch=7 rows=96 failures=4
  SHA-256
  StaticExec.dll 8dd847e38f74d4f6ca991cb8f175d1312388b5c824324e19c66720102453b29a
  statics.txt    9d3b3b2ea72ede1b06b19e24dad87b0a26d052056b6b2575241bf05ae9536d8e

2026-12-27 闭合泛型浮点类型初始化自检
  Windows x64、SDK 10.0.403、微软 .NET 10.0.14、MSVC 19.44 Release。
  预先构建的运行库与新增公开 C11 宿主直接链接。同一份 DLL 的 113 行
  结果均与微软参照一致，未发现新的运行时差异。4 行预期失败仍属于
  Broken<int>，新增 Seed<T> 的显式初始化均成功。
  StaticCases methods=51 single=93 batch=8 rows=113 failures=4
  SHA-256
  StaticExec.dll 56e6ea33a0f66dba7f45bafaaca3c76b23e789ee8268127db72c1848c17637e0
  statics.txt    4270643419602b00d78516ff65bd1f4def10b4420c144201de967ac7e3f83dd7

2026-12-27 双参数闭合静态字段作者自检
  Windows x64，SDK 10.0.403，微软 .NET 10.0.14，MSVC x64 Release。
  C11 宿主链接本轮预编译静态库，在两个新上下文中各重放同一份输入。
  每次 135 行与参照一致，其中 4 行为原有的预期初始化异常。将第二批
  Transfer 首行的预期结果改为重置后的 2，宿主在该行检测到实际值为 8。
  StaticCases methods=56 single=105 batch=12 rows=135 failures=4
  SHA-256
  StaticExec.dll 5a25ad5805eaf149da4ded973d4f95997d0bbc40fd044f90d0422a54ef67cf1b
  statics.txt    66a140cdb470ec422b6a770711ddb0cbae3089e075933d3de1602b337667fa60

2026-12-27 闭合泛型静态引用作者自检
  Windows x64，SDK 10.0.403，微软 .NET 10.0.14，MSVC x64。
  原库首次读 TextLength 在 IL_0000 返回 5，输出哨兵不变。允许字段
  闭合后，缺少映像堆标记或沿用计划内编号均在 KeepAliases 的 IL_0033
  触发 NullReferenceException。分别重编 generic_field.cpp、verify.cpp、
  plan.cpp、execute.cpp，链接同一基线的其余对象，两个新上下文均通过。
  StaticCases methods=66 single=125 batch=15 rows=162 failures=4
  4 行为预期的初始化异常，ThreadRoot 的单次及批量拒绝另行检查。
  SHA-256
  StaticExec.dll 23447d3da399a78c7b173c24af855fbb1c2bd54600c12f48d927b81d59c66173
  statics.txt    ce6cc03f45d24844c80a1214d65e57ee2ea81201cce5965ab1b9ed062be22ab2

2026-12-27 闭合泛型静态对象与委托作者自检
  Windows x64，SDK 10.0.403，微软 .NET 10.0.14，MSVC x64。
  初始库在 CurrentCounter 的 IL_0000 返回状态 5，输出保留哨兵。
  局部重编 generic_field.cpp、plan.cpp 和 verify.cpp 后链接原库，
  两个新上下文重放及离线复跑均通过。4 行为预期初始化异常，
  ThreadRoot 和 ThreadCounter 的单次及批量拒绝在轨迹外单独核对。
  StaticCases methods=80 single=151 batch=19 rows=197 failures=4
  SHA-256
  StaticExec.dll 80842d99365c1974cbd19aa9e8dde42725ea9fedcbd4e711f0ca802115326009
  statics.txt    295fcf24bab6bd41b518b355af3966c2ebf8aed15a0464c25d3a1a0798e2db0d

2026-12-27 标量线程静态作者自检
  Windows x64，SDK 10.0.403，微软 .NET 10.0.14，MSVC 19.44。
  未改库在第一条工作线程 LocalNumber(0) 返回主线程的 107，预期为 0。
  重编 plan.cpp、verify.cpp、execute.cpp，链接同一基线的其他对象。
  微软生成两次输入及两种宿主离线复跑结果一致。4 行初始化异常与
  内部槽位上限拒绝均属预期。公开 C11 与内部串行线程分别计数。
  StaticCases methods=81 single=153 batch=20 rows=202 failures=4
  ThreadStatics methods=10 states=2 threads_per_state=3 rows_per_state=34 budget_refusals=1
  SHA-256
  StaticExec.dll d598ac73684be123430f0aa659f9c0e91a025d65bb9534612d924a8cfea8ae2b
  statics.txt    6782b6e3da2f89a55ad0a0a5901012f75d045ac2ea79882cc03f8bf7b364e5a2
  threads.txt    f23f38799f412c19aca8e422d96a704efa00df4b0883146e908d6f1d302982f0

2026-12-27 线程退出后标量槽回收作者自检
  沿用上节环境及静态字段 DLL。原实现通过工作线程返回值对照，但
  96 条工作线程退出后，键数从 27 增至 507。修复后两份独立状态下
  第 3 组与第 100 组的三种计数均一致。两次生成的参照输入哈希一致。
  本次为局部重编并链接同基线静态库，公开宿主及线程宿主均通过。
  StaticCases methods=81 single=153 batch=20 rows=202 failures=4
  ThreadStatics methods=10 states=2 threads_per_state=99 rows_per_state=712 budget_refusals=2
  SHA-256
  StaticExec.dll d598ac73684be123430f0aa659f9c0e91a025d65bb9534612d924a8cfea8ae2b
  statics.txt    6782b6e3da2f89a55ad0a0a5901012f75d045ac2ea79882cc03f8bf7b364e5a2
  threads.txt    82496b1bf22d8b7115aabd3d242769fda60334f09d89bdac81ddfa16489ad561

2026-12-27 线程静态引用作者自检
  Windows x64，SDK 10.0.403，微软 .NET 10.0.14，MSVC 19.44。
  已有标量回收实现首次遇到 ThreadRoot 的 IL_000F 返回状态 5，预期
  返回值为 5 且调用成功。仅放行验证而不清理引用根时，重复使用槽号
  暴露了旧值。修复后普通 C11 和内部串行宿主局部重编验证通过。
  两份状态中，第 3 和第 100 组各保留 18 个键。额外内部探针实测工作
  线程对象图活字节 0→112→0，主线程有 256 字节数组时工作线程加入
  后共 1048832 字节。普通字段仍持有时退出后不降，清空后回到 256。
  以上数字仅限此夹具和构建，4 个限额拒绝与 4 行初始化异常分别计数。
  StaticCases methods=84 single=157 batch=21 rows=208 failures=4
  ThreadStatics methods=12 states=2 threads_per_state=99 rows_per_state=1003 budget_refusals=4
  SHA-256
  StaticExec.dll 3bc14d3680e2f0f1d32e480832f2d5bb65fc5cebd117810ef9d6c4630a5b2b81
  statics.txt    edb7b01e223151babf33726e15a949df20300351b6d1de3e490d7283ed031562
  threads.txt    c740249d57c607da5f32c07695008f8e432091f0b7e1324e26a7f16447a967b4
