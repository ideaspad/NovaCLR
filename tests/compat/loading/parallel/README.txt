TASK-024 · 同进程独立加载上下文

两个线程各自拥有一个内部 LoadContext。每轮两个上下文在解析 Impl 的回调中
会合，在首次跨库调用进入第二层 Impl 方法时再次会合，确保装载过程和
被调帧的活动期各自相交。只使用有条件的同步，超时用于报告阻塞。前 16 轮
交换 Impl 映像，保留相同程序集身份、类型和方法行号。比较 MVID、嵌套类型、
同名资源、直接调用和真实跨程序集调用。通过 describe_member 检查指向
Facade 的 MemberRef 是否落到本代 Impl 的 MethodDef，核对归属、Token、
方法标志、实现标志和签名字节。双方仍活动时交换一份句柄副本，
要求对方的句柄被拒绝。先卸载的一侧尝试缺件装载，另一侧保持活动并复验。
旧代句柄在卸载后和下一代发布后都必须失效。最后两轮双方使用完全相同的
DLL，在卸载回调中会合，即使 MVID 和 Token 相同也要拒绝对方的句柄。

Probe.cs 使用 System.Reflection.Metadata 生成 Caller 和两份 Impl。转发链
Facade → Relay 来自 tests/compat/assemblies/Program.cs。微软 .NET 10 的
两个可回收 AssemblyLoadContext 各装入一条完整闭包，读取真实类型、资源和
调用结果生成 expected.txt。再为两份实现各创建一个同映像副本，核对
MVID 和 Token 相同而类型及方法身份独立。NovaCLR 自行解释同一批 DLL。状态码、哨兵、
通知次数及隔离验证按内部加载器约束独立断言。测试不改变 ABI v1 的
单进程单活动宿主约定，也不证明 GC 已回收卸载代。

在仓库根和 x64 Developer PowerShell 中执行

    $out = Join-Path $env:TEMP "nova-loading-parallel"
    cmake -S tests/compat/loading -B $out -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build $out --target load_context_parallel_test --parallel 1
    ctest --test-dir $out -R "^load_context_parallel_test$" --no-tests=error --output-on-failure -V

CTest 自动运行 assembly_oracle 和 loading_parallel_oracle。三个测试都须通过。
要求 36 个成功装载代、16 个缺件拒绝、52 次成员查询、260 次直接调用及 260 次联编调用。
5 个输入含两个 Int32 端点。校验 780 次进入的 Token 与深度，包括 18 组
同时活动的 Impl 帧。成员查询及过期句柄必须零次进入。所有失败调用
必须保持输出哨兵。保留构建目录内
parallel/probe/fixtures 和 Testing/Temporary/LastTest.log 供失败复查。
