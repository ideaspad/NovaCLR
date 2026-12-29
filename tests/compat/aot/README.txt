TASK-015 / TASK-016　标量 IR 和选择性 AOT 的兼容性验证

目标和设计
使用 .NET 10 SDK、C# 14 从同一份受信源码编译真实静态方法 DLL。微软运行时只运行隔离的参照程序，
写出逐方法、逐参数的值或异常。NovaCLR 的 novaclr_aotc 从 DLL 读取未优化 IR，生成本机 C++。
独立测试程序链接该单元与 novaclr_aot_bridge，直接装载同一 DLL，验证方法体、执行结果和真实进入次数。
运行库不读取预期值，也不依赖微软 CLR。此处仅覆盖原生标量子集，不涉及公开 ABI 或部署审批。

当前复验范围
默认测试保留 50 个方法和 22,134 行微软参照。单映像 AOT 选择 22 个整数方法和 16 个仍有绑定的包装器。
第十二批将 IntIsPow2 的 31 行移入跨映像组，全部保留。AOT 组有 11,408 行，跨映像组有 10,726 行。
已撤销绑定的 12 个包装器分别验证单映像拒绝和真实 CoreLib 解释。使用同补丁 10.0.14 的 System.Runtime 和
System.Private.CoreLib，要求原始调用指向实际方法体，异常来自真实 throw。解释行不能计入 AOT 命中。
原版路径逐次核对实参、调用指令和首条 CoreLib 指令的预算中断，独立于 AOT 组完整的预算检查。

实施顺序与失败断言
1. 构造稠密 switch、checked 整数运算、窄化转换和允许的静态类库调用。按 MethodDef 定位并核对签名与 IR。
   确认 IR 确实包含 Switch、Checked、Convert、Intrinsic，若编译器改写样本则失败。
2. 对 AOT 组对照独立参照、解释器和 AOT。成功必须同值，错误必须同状态、类型、首错方法和 IL 偏移。
   从零逐级截断每条输入的指令预算，确认每次实际进入 AOT，耗尽时报告状态 7 和首停位置。
3. 在基线清单的隔离副本中篡改摘要、版本、身份、指令操作数、类库绑定和跳转表。
   每项都须在调用前拒用错误入口，实际回退到完整解释路径并保持同语义。原始清单仍应通过。
4. 核对有序重复分支目标、非法和缺失跳转目的地。未知方法不可替代已有方法。
   新 IR 示例先验收独立测试，再由主任务决定兼容范围。

当前仓库起点
python -B scripts/check_docs.py
此前基础检查通过。旧生成器缺少四条新指令支持，旧桥仅按 IR 版本 1 和单条指令检查，缺跳转表核验。
新实验使用 IR 版本 2。改变内部头文件后使用独立构建目录，避免增量对象与当前 ABI 不符。

样本与参照
CMake 将 tests/compat/integer/Integer.cs 和 tests/compat/intrinsics/Probe.cs 复制到独立构建目录，
通过 Compatibility.csproj 合编为 Compatibility.dll。两个项目文件都是 CMake 的输入模板。
只在构建目录编译，不直接在源码树执行 dotnet build。上级需同时启用 COMPAT 和 AOT 测试。
独立参照通过反射遍历 22 个整数方法与 28 个类库包装入口。单参数使用 31 个边界输入，
双参数使用笛卡尔积，三参数再遍历三个上界，含 min 大于 max 的异常路径。
每行按空格分隔声明类型、方法名、参数个数、三个实参、返回值、异常全名，空位填 0，正常行以 - 结尾。
首错方法、IL 偏移和预算步骤以无优化解释器交叉检验。微软参照只给出值或异常类型。

从仓库根的 x64 Developer PowerShell 复验
cmake -S . -B build/compat-aot -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_AOT_TESTS=ON -DNOVACLR_COMPAT_TESTS=ON
cmake --build build/compat-aot --target compat_aot_test
ctest --test-dir build/compat-aot -R "^compat_aot_test$" -V

构建和测试均应退出 0。失败时保留构建目录内的输入、参照、生成源码和 CTest 日志，记录第一处差异。
本轮初始检查中，v1 生成器在 06000001 的原始 IL 偏移 1 报 unsupported IL opcode，退出 5。

2026-12-18 作者自检（退役前历史基线）
在 3b234c8 加本轮工作区改动上，使用 Windows x64、MSVC 19.44.35229、Ninja、.NET SDK 10.0.403、
.NET 10.0.14。上述命令使用两个独立构建目录，分别指定 Debug 和 Release，托管输入均为 Release。
两次 compat_aot_test 均通过 1/1，生成器各生成 50 个本机入口。两次输出相同。

AOT v2: 50 methods, 22134 rows, 5410 exceptions, 88931 budget stops, 412 manifest rejections, 2 bad images, switch 1, checked 6, convert 14, MemberRef 28

其中 16724 次正常返回，3162 次 ArgumentException、9 次 ArgumentOutOfRangeException、2239 次 OverflowException。
每种清单篡改均独立测试第一组实参。要求对应入口为 null，原因是 Incompatible，解释回退期间 AOT 进入次数为零。
方法指纹核对包括整份 DLL 的 SHA-256、方法身份、签名、寄存器和完整指令及跳转表比较。
跳转表负例包括表号变化、表缺失、截断、交换顺序、重定向重复目标和越界目标。
另改写真实 DLL 中 switch 的表长为 UINT32_MAX 或首个相对位移为 -1，两者均先拒用旧包，
再由 IR 校验报状态 3，定位到原方法及 switch 的 IL 偏移。
独立复制参照文件，将首行 Dispatch(int.MinValue) 预期从 1234 改为 1235 后运行 Release 测试程序，
观察到实际值 1234、managed oracle mismatch 及退出码 1。

两次构建共用相同内容，以下为 tests/compat/aot 构建子目录下的 SHA-256 记录。
7E8DA4D28915F82CB4AEAF588D7DC302E553A012C7836FF6275E83515E30FB89  inputs/oracle/bin/Release/net10.0/Compatibility.dll
BECAE167A6DDC0198C2FA0DF2A15B6EB1818F40254BA6B46FD2CE23742CF99C8  inputs/cases.txt
E07FE29AB7305F6E1E5120C9BF3A7D9721E32DD85A4CD5C987A724E4625B6BF2  compatibility.cpp

此测试覆盖当前编译器实际发出的 14 种转换和 6 种检查算术指令，限单方法标量入口。
未覆盖全部 CLR 转换、跨方法混合调用、生成机器码的安全认证或 wasm32。后续扩大入口集时，
同步核对参照方法数、样本基数与指令覆盖断言，在独立构建目录复验并记录新摘要。
