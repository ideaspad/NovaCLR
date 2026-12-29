TASK-029  跨应用程序集的闭合接口方差与虚调用

在 Windows x64 上以 SDK 10.0.403、.NET 10.0.14、C# 14 运行。由项目的兼容性测试
入口加入本目录后，可运行 ctest -R "^imported_interface_variance$" --output-on-failure。
单独使用时，在本目录执行以下命令。把宿主路径换成同一构建的三个文件。

python -B verify.py --plain <priority_plain.exe> --native <compat_priority.exe> --audit <bcl_audit_host.exe> --output <新目录>

--reference-only 单独核对参照端。--cached 接受已有 bin/VarianceApp/release 目录。
给出 --output 时保留各次输入、标准输出、错误、指令跟踪及跨映像审计。
普通宿主与跟踪宿主由本目录的 CTest 使用，审计宿主可单独传入。额外检查只在
传入对应宿主时执行。只用 .NET 运行未经变更的四个 DLL，生成两个分层编译设置下
的参照表并核对一致性。NovaCLR 通过显式 --load 和标准调用协议执行同一批入口。

VarianceLib 与 VarianceTwin 分别编译同一份 Contracts.cs。两个库保留同名类型和
相同元数据行号，方法结果不同。VarianceBridge 只引用前者，另有继承及回调在
VarianceApp 中实现。Sites.cs 用反射读取真实 IL 和声明归属，读取元数据表位置。
cases.py 验证请求的闭合视图、原始指令和方法身份。普通对象先存后取，委托先绑定
后跨入口取回。每组保存与恢复另在独立的上下文复跑，避免其他入口掩盖绑定问题。

比较覆盖常规调用、虚函数指针、隐式实现、显式 MethodImpl、同一开放槽的不同闭合、
精确实现优先、多个可用变型实现的声明顺序、值类型与不变参数、指定类名的参数与
返回类型、调用方没有直接 TypeRef 的返回类、跨库调用回到调用方覆盖和空值异常。
只将变更后的 IL 或元数据送给 NovaCLR。拒绝必须同时满足状态、错误位置、未污染的
结果哨兵和跟踪要求。每次拒绝后同一宿主进程都要正确执行独立入口。

这些断言针对已加载的普通应用程序集、简单闭合引用参数和可核验的实例实现。
更深层的泛型实例、默认接口方法、任意跨程序集具名类型的重写签名、约束指针、
泛型虚方法或完整 BCL 支持仍需各自的实现与证据。
