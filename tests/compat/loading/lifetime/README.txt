TASK-024 跨上下文共享的生命周期

输入与判据

复用上一层 Resources.cs 的真实 DLL 和微软 .NET 10 参照。OtherPeer 在第 2 行
AssemblyRef 请求 LoopA，LoopA 与 LoopB 的第 2 行互相引用。提供方只发布
后两个模块及法语卫星，使用方只显式装入 OtherPeer，经解析回调共享 LoopA。
记录每次回调、卸载通知和加载代次，沿环核对原类型身份。直接调用共享的
LoopA.Run，四个输入和结果从微软执行生成的 expected.txt 读取。

Probe.cs 由独立的 .NET 10 进程编译和执行。CMake 将 linked/Leaf、linked/Middle
和原有 Directory.Build.props 复制到构建目录，Probe 从同一个 Middle.dll
取得成功值、失败初始化器 Token 及两次异常的相同内部原因。NovaCLR 的使用方
只装入 Probe.dll，提供方显式装入 Middle.dll、Leaf.dll。两方都启用 ExplicitI32。
先以四条指令和一层调用拒绝未初始化的 Read，在使用方成功初始化后，原预算
必须足以让提供方读出同一值。反过来从提供方触发溢出，卸载后在使用方检查
缓存和首错位置，再在下一代验证这份缓存不会复用。默认拒绝初始化的上下文
不得因共享依赖而获得额外执行能力。

以下按 NovaCLR 内部加载器的所有权契约单独判定。共享授权只用于当前解析
请求。不同上下文不能互用普通句柄。提供方卸载后，已绑定依赖由各自使用方
保活。新借用不能复活提供方旧句柄，即使重新装入完全相同的映像。使用方
卸载后，旧的根、依赖及类型句柄也不得触达下一代。

帧观察器在 LoopA.Run 调入 LoopB.Run 后检查执行方拒绝重入和卸载。此时
卸载提供方应成功，第三层 LoopA.Bump 仍须按原定义执行。用过小的深度预算
强制退出后再次调用以复核恢复。未装入的卫星只允许由定义方追加。使用方
可以在提供方卸载后继续读取已装入的卫星。

Satellite.cs 另行生成只含资源的 fr 卫星。它引用 System.Console，主程序集只
需要 System.Runtime。独立 CLR 从流读取标题并核对额外的 AssemblyRef。提供方
先装入卫星时，未授予 System.Console 的使用方应在共享事务中拒绝它并可再次
尝试。提供方后装入卫星时，未授权使用方读取字节、按键取值和请求解析均
返回 4，仍可调用原模块并读取中性资源。两个平台身份都允许的使用方应能读取
两种时序下的卫星及其区域性回退，提供方卸载后仍可读。平台许可按 NovaCLR
内部闭包约束判定。

失败路径分别验证空句柄、错误定义、回调异常、闭包完成后的卫星错误、回调
重入和错误线程。失败不得发布候选代，不得污染既有绑定，不得多发卸载事件。
拒绝调用须保留输出哨兵。参照结果只用于已执行的托管方法，不将内部错误码
或卸载通知顺序视为微软运行时行为。

从仓库根进入 x64 Developer PowerShell，以新目录单线程复跑

    $out = Join-Path $env:TEMP ("nova-lifetime-" + [guid]::NewGuid().ToString("N"))
    $env:DOTNET_PROCESSOR_COUNT = "1"
    cmake -S tests/compat/loading -B $out -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl
    cmake --build $out --target load_context_lifetime_test --parallel 1
    ctest --test-dir $out -j 1 -R "^load_context_lifetime_test$" --no-tests=error -V --output-on-failure

CTest 会先运行 loading_resources、loading_lifetime_oracle 和
loading_lifetime_satellite 三项参照。复验 Debug 时换新目录重跑。本组不证明
公开 ABI、托管垃圾回收器可回收性或同一个上下文可跨线程并行执行。
