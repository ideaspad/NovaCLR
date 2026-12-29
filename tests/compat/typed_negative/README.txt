TASK-026 / TASK-027 / TASK-030 / TASK-031  带类型调用路径的公开 C11 负例

地址与异常扩展设计
  继续复用 typed_negative_host、原始程序集和公开标量及批量调用。
  根据 BR-026、BR-027、BR-030、BR-031 先在 .NET 10 核对字段地址、
  间接写入、catch 重新抛出和 finally 清理。原始输入只能在出错时
  触发合法的除零重抛。所有变异只交给 NovaCLR。
  以元数据中真实的字段、方法和 System.Int32 TypeRef 构造地址反例，
  包括字段接收者、静态性、只读写入和被调方法返回帧内地址。
  以 PEReader 独立读取有异常表的方法体，固定长度改写处理器内容，
  保留 fat 头、异常区间和子句。分别核对 rethrow、endfinally 的
  区域与空栈限制，禁止 leave 从 finally 跳出。对非法 throw 检查
  首个错误指令，不允许后续的运行时失败覆盖原位置。
  原始输入触发除零后，经 catch 重抛，期待返回 6 且保留最初除法的
  方法 Token 与 IL 偏移。批量第二行失败时不得提交第一行结果。

设计
  遵循 BR-026、BR-027、DESIGN-013 第 6 至 8 节和基础 C ABI。
  仅使用本目录生成的 C# 14、net10.0 Release DLL。独立的 .NET 进程执行
  原始 Build、Choose、Wide 和 Property，核对构造、字段、分支和 C# 14 的 field
  属性结果。另用 PEReader 和反射读取实际 MethodDef、FieldDef 和 tiny
  方法体位置，按 ECMA-335 第 III 部分
  改动隔离副本。原始输入保留，绝不把变异体交给微软 VM 执行。
  公开 C11 宿主只包含 novaclr.h，链接 novaclr。加载后释放宿主输入。
  合法与变异 DLL 保留同一模块名与 MVID，不允许方法缓存跨程序集串用。

断言
  原始入口按 TypedCases、方法名、i32(i32) 解析，执行返回 0 并逐项对照。
  每个副本结构与声明有效，load 和 resolve 均须成功。以下非法 CIL 必须在
  invoke 阶段返回 3。诊断须包含对应方法 Token、原始 IL 偏移、模块和
  方法名。不可把不支持的状态 5 计为校验通过。合法句柄和失败输出均有
  哨兵。连续两次以不同参数尝试同一非法方法，必须在执行前稳定拒绝。
  每次失败后用原始程序集中的同名方法重新执行，核对正确结果。

  newobj  指向同签名、非构造的实例 void 方法，位置为 newobj。
  stfld / ldfld  使用另一类型中同名同偏移的 i32 字段，位置为字段指令。
  branch  分支指向 newobj 操作数内部，位置为源分支。
  join  两条边携带 Cell 和 Other，合流在 IL_0010 的 nop。IL_0011 的
         实例字段要求 Cell 接收者，确保只做字段检查的实现不能误通过。
         另测引用与 i32 同栈高合流。位置为合流目标。
  ret  方法声明返回 i32，实际返回新建引用，位置为 ret。
  getter  Property 调用的 get_Adjusted 返回 this。诊断必须保留被调方法
          自身的 Token、IL 偏移、类型和方法，不能误报调用方。
  宽引用  在 Build 中将 long 地址作为 double 读取、向只读字段间接写入、
          使用非法 unaligned. 操作数 3，须分别定位 IL_0005、IL_0007、
          IL_0005。WideSlot 的 ldarga.s 越界须定位 IL_0000，返回当前
          调用帧内参数地址须定位 IL_0002 的 ret。

  每一份副本还要通过两行的 novaclr_invoke_i32_batch 重试，失败时检查
  row=0、首错位置和两个独立输出哨兵，随后对原始方法执行成功批次。

  只测经公开入口的受控子集。未覆盖虚派发、一般继承合流、线程静态、
  通用异常处理或其他后端。发生漏拒、返回值污染或诊断漂移时保留 DLL、
  生成记录和宿主输出，从首个失败样本定位，不修改期望以接纳当前实现。

复跑
  在仓库根目录的 MSVC x64 开发环境使用 .NET 10 SDK、Python 3.11+
  和 Ninja。可换用已有且配置相同的构建目录。

  $out = Join-Path $env:TEMP ("novaclr-typed-" + [guid]::NewGuid())
  cmake -S . -B $out -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
  cmake --build $out --target typed_negative_host -j 2
  ctest --test-dir $out -R '^typed_negative$' --no-tests=error -V

  直接复用已编译的宿主时运行
  python -B tests/compat/typed_negative/verify.py "$out/tests/compat/typed_negative/typed_negative_host.exe"

  生成器在一次性临时目录构建。每次从原始 DLL 单独生成十三份变异。
  标准输出列出 SDK、原始 DLL 的 SHA-256、用例名、公开入口、预期
  Token 和方法内偏移、实际出错方法。失败时按打印的路径查看 manifest.tsv、
  build.log 和 host.log。遇到 SDK 生成的 CIL 形状改变应先复核变异位置。

作者自检，2026-12-18
  基于 3b234c8 和本次未提交的类型执行路径，Windows x64、MSVC
  19.44.35229、Release、Python 3.14.6、.NET SDK 10.0.403。
  首次构建遇到 typed/execute.cpp(465) 的 C4267，修复后按上述命令
  验证 CTest typed_negative 通过 1/1。原始 TypedFixture.dll 的 SHA-256
  为 bb007c26d4787e7ad5d8026e865cc753af137bd95e6dec19072becca31e803d3。

  NovaCLR 解释执行合法 Build、Choose、Property。下列八个变异各拒绝
  两次标量和一次批量调用，合计 24 次，返回 3 并保留输出，随后原始
  方法恢复成功。各处方法内 IL 偏移均为十六进制。
    TypedCases.Build   0x06000007   0000 newobj，0007 stfld，000C ldfld，0005 ret
    TypedCases.Choose  0x06000008   0001 分支，0010 异类合流，000B 引用与整数合流
    Cell.get_Adjusted  0x06000001   0001 ret，调用入口为 TypedCases.Property
  两组合流均实际报告 incompatible stack types at join。此处 Token 仅记录
  当次构建，生成器每次从当次程序集读取。未运行全套兼容性用例。
