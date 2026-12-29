TASK-024 公开 ABI v1 的跨程序集隔离

设计

同一进程的基础 ABI v1 只允许一个活动上下文。用两个同步的 C11 宿主进程，
每个进程依次创建两代上下文。第一代分别装入同名、同版本、方法签名相同而实现
不同的 Leaf.dll，第二代交换实现。只在两个进程都确认已装好完整依赖后才发放
执行许可。进程内跨代试用旧上下文、程序集及方法句柄，必须拒绝且不改写输出。
句柄属于本进程，不能把不同进程的整数值比较当作归属测试。

独立 .NET 10 参照在同一进程同时持有两个可卸载的 AssemblyLoadContext，
从内存流分别加载这两份 Leaf 和相同的 Middle、Root。核对程序集身份、MVID、
上下文归属、方法身份和不同的可观察结果，再比较同一输入的单次及批量执行。
另用两个独立的可卸载上下文，在已有相同身份的 Leaf 存活时分别重演缺件
和预载较低版本。两者都须请求精确身份且抛出 FileNotFoundException。
记录 Resolving 次数，每次请求都须匹配原 AssemblyRef，允许重复解析。
NovaCLR 的补载、重复加载、歧义、拒绝后的恢复和失败哨兵按自身契约验收。
该测试不放宽 ABI，跨进程结果只证明各自进程中的执行和换代。

复验

从仓库根的 x64 Developer PowerShell 运行，需 Python 3.11+、.NET 10 SDK、
MSVC、Ninja 和 CMake。若已有兼容测试目录，可直接使用相应的 $b。

    $b = Join-Path $env:TEMP 'novaclr-context-isolation'
    cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
    cmake --build $b --target load_context_abi_isolation --parallel 1
    ctest --test-dir $b -R '^load_context_abi_isolation$' --no-tests=error --output-on-failure

也可对已链接的 C11 宿主单独重跑。退出 0 表示完成全部比较。工具缺失、断言失败、
子进程报错或超时均以非零状态退出。运行目录按次独立，失败仍保留已生成的输入和输出。
六个 dotnet 步骤每个最多 120 秒，两进程两代的就绪信号和退出各等待 30 秒。
CTest 最外层限时 960 秒，给失败记录和清理子进程留出时间。

    $case = Join-Path $b 'tests/compat/context_isolation'
    python -B tests/compat/context_isolation/verify.py --native "$case/load_context_abi_isolation.exe" --out "$case/runs"

输入和观察

1. 编译 ../linked/Root 的原有三级依赖和 Peer 的两个版本。Root、Middle
   和两个 1.0.0.0 的 Leaf 都在本模块的 0x06000001 定义 Evaluate(int)。
   0.9.0.0 仅供版本拒绝用例。Reference.cs 独立检查真实 MemberRef 目标、
   方法体、程序集名称和 MVID，从两组真实调用得到期望值与受检乘法的 IL 位置。
   对原版和替换版，Root.Evaluate(0) 应分别返回 4 和 21。
2. 每代只装 Root，依次补 Middle、较低版本的 Leaf 和精确版本。前三次求值都
   应返回 5，最后用原方法句柄执行。输入映像在加载返回后立即释放。拒绝同进程
   内第二个活动上下文时返回 8，再次使用过期程序集、方法或上下文应返回 2。
3. 单次 int.MaxValue 和原位批次第三行都应返回 6，保留全部结果哨兵，
   诊断指向 Root.Evaluate 的 IL_0001，origin 应为 Leaf.Evaluate 的
   IL_0002 或 IL_0003，批次另有 row=2。同句柄再次执行成功。再装同身份的
   另一份实现，此时不能替调用方猜选依赖，返回 5。两份 Leaf 显式句柄仍能
   分别单次和批量执行各自的实现，验证已缓存程序不会越过新出现的歧义。
4. 每进程两代共两进程，合计核对 60 个单次结果、60 个批量结果和 8 条跨映像
   溢出诊断。每次执行生成独立的 runs/isolation-*，其中 inputs.sha256 列出
   宿主及所有被测 DLL，sdk.stdout 和 reference.stderr 记录工具链、参照版本
   和 MVID 及两组缺件请求，reference.stdout 为参照，barriers.txt 记录各代就绪信号。
   host0、host1 的 stdout 及 stderr 保留原生输出及拒绝记录。
   进程内已加载上下文的销毁不会替代单程序集卸载或 GC 完成回收的验证。
