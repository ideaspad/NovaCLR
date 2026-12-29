TASK-037 · Monitor 原生同步组件

对应 REQ-037、BR-037、DESIGN-013 和 TEST-037 的锁与条件等待子集。
先用 .NET 10 System.Threading.Monitor 观察异常类型、返回值与递归层数，
再以同样的线程握手驱动 C++17 原生组件。两端分别执行，结果逐行比较。

每个 Monitor 用一个互斥量保护所有者、递归深度和条件等待队列。获取锁的
线程与等待 Pulse 的线程使用不同条件变量。Wait 入队后一次释放全部深度，
即使超时也必须重新获得锁并恢复原深度，重新获取的时间不计入等待期限。
Pulse 从队首选择尚未收到通知的线程，无人等待时不保留信号。PulseAll
通知已有等待者。通知不会移交所有权，不规定获通知者恢复执行的先后顺序。
线程身份在持锁时保持有效，宿主应在所有者退出前释放锁，销毁前排空线程。

中断路径

中断目标绑定到当前原生线程的弱身份，不导出线程地址。多次未消费的请求
合并为一次。递归进入和零时限竞争不消费中断。进入条件等待或阻塞获取时
登记正在等待的同步对象。请求方先发布中断标志，释放登记锁后再唤醒同步
对象上的等待者，以免与等待者持有的内部锁形成环。条件等待被中断时恢复
原递归深度再返回，竞争进入被中断时不取得所有权。中断请求不依赖固定延时。
仅涵盖本 Monitor 组件，不中断系统线程或其他阻塞 API。

复验时打开 Windows x64 Developer PowerShell，在仓库根执行

    cmake -S . -B build-monitor -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
    cmake --build build-monitor --target monitor_test -j 1
    ctest --test-dir build-monitor -R "^monitor_differential$" -j 1 --output-on-failure --no-tests=error

正例和反例均有进程超时。握手使用独立事件和再次进入同一锁来确认等待者
已释放全部深度，不以延时推测调度。检查非所有者、非法负超时、无信号超时、
递归进入、单个唤醒及全体唤醒、等待后深度恢复。原生另用 Coordinator 测试
在阻塞前发布根、收集观察、醒后恢复执行权和关闭。失败时保留首个差异。

此组件不绑定托管对象、byref、异常构造或公共 ABI。仍需接入 VM 全部可能
阻塞的路径、全局线程中断、取消和退出清理。当前未实现托管线程池或等待句柄，
原生对照通过不改变 BCL 公开签名覆盖率。

每次 CTest 会独立构建参考程序，打印 SDK 与两端制品的 SHA-256。默认逐进程
重复三轮，每轮对照 22 条记录。另检查 10 ms 无信号等待和竞争获取均不会
提前返回、四个线程各递增 512 次后的共享计数恰为 2048。增加轮次可用

    python -B tests/compat/monitor/verify.py --native build-monitor/tests/compat/monitor/monitor_test.exe --repeat 12

初版验证记录（追加中断服务前）

2026-12-18 作者自检，在 3b234c8 加未提交工作区中使用 Windows x64、
MSVC 19.44.35229、SDK 10.0.403。根构建改用 Debug，monitor_differential
通过 1/1，3 轮各 17 条对照和原生检查通过。另在独立临时目录用 cl
/std:c++17 /W4 /WX /EHsc /O2 /DNDEBUG /utf-8 加 src 包含目录，直接编译
monitor.cpp、coordinator.cpp 与 monitor_test.cpp，--repeat 12 全部通过。
两次均使用同一参考制品内容。以下为当次 SHA-256，原生路径和链接环境
不同会改变摘要，不能作为后续构建的固定通过条件。

    Reference.dll  ec1a8c29dfa2acb7b1c2f19930d9de1a75cff5b6bc6a8ac952cacec911badfd5
    Debug          e6b0442b23f06faa6cfdab134c5f78abc1af17a45180fb39f552d810bd8bc4c0
    O2             b5f368f5ffc324d8a198884768f6b7192c8db0e662bbfd31410434f858676057

中断服务复验

2026-12-18 作者自检，3b234c8 加未提交工作区，Windows x64、MSVC
19.44.35229、SDK 10.0.403。在隔离临时目录执行上方 Release 构建。
monitor_test 直接编译 monitor.cpp、coordinator.cpp 与 monitor_test.cpp，
并重建使用同一 Monitor 的 tasks_test。构建与 CTest 均为 -j 1，参考构建
使用 dotnet build -m:1。monitor_differential 和 tasks_differential
通过 2/2，分别为 3 轮每轮 22 条和 3 轮每轮 52 条。

新增 5 条由 .NET 10 Thread.Interrupt 对照。两次预中断只触发一次异常。
递归获取不消耗预中断。Wait(-2) 先拒绝参数，随后 Wait(0) 消耗中断，
下一次有限等待正常超时。竞争时 TryEnter(0) 立即失败，阻塞的 TryEnter
收到中断后未取得所有权。另一个线程在 Wait 释放两个递归层后触发中断，
工作线程获得两层所有权才返回，退出一层后仍能再次等待并由 Pulse 唤醒。

原生另查目标线程正常退出后旧中断目标失效，Coordinator 在正常 Pulse 与
中断两条路径均可观察等待中的根，醒后恢复执行权，退出后根清空。尚未验证
脉冲与中断同一时刻竞争时谁优先，未验证其他阻塞 API 或托管异常投递。

    Reference.dll  ab297295b6a5131167f1b4f088188ac917535aea66d3d47538a74a3898ccd18c
    monitor_test   7338981b161ca0aadcf7ad38e421fb442243774b8ad17aa553cc24ae30e6fd49
    tasks_test     0ea8dd8f32ebaf48a755a266ef275b94aaa8939675561420f9b3ede32c3ea7c4
