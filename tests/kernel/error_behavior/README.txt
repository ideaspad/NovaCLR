TEST-071 / TEST-079  数组错误路径、可见写入和真实异常

在 Windows x64 的 MSVC 开发环境中使用 Python 3.11+、SDK 10.0.403 和 10.0.14
的微软实现与引用包。先在仓库根按 docs/tasks/077-r5-closure.md 生成同一候选的
两个独立安装前缀。$debug、$release 分别指向含 include 和 lib 的前缀。每次输出到
新目录。保留机器默认文化、资源键与事件源。每条命令执行后检查退出码。

    $p = 'tests/kernel/error_behavior'
    $dir = Join-Path $env:TEMP ('nova-faults-' + [guid]::NewGuid())
    python -B "$p/run.py" "$dir/index" --debug $debug --release $release
    python -B "$p/run.py" "$dir/snapshot" --debug $debug --release $release --observer snapshot
    python -B "$p/test_observer.py" "$dir/index/reference" "$dir/snapshot/reference"

run.py 退出 0 要求每配置所有场景完整匹配，且配置间逐行一致。退出 1 并存在
summary.json 表示该轮未全部通过。缺少报告或有进程异常须检查原始日志，不能
把半轮输出列为结果。两个观察器的输出和判定分别保留。test_observer.py 核对
两个微软参照的语义一致性，并用改序、改值、缺件、漏状态与错码元等反例自检。

后续候选在同机同文化环境下按原观察器复用原始输入，使用全新的结果路径。

    python -B "$p/run.py" "$dir/again" --debug $debug --release $release --reuse "$dir/index/reference"
    python -B "$p/run.py" "$dir/again-copy" --debug $debug --release $release --observer snapshot --reuse "$dir/snapshot/reference"

用例和观察口径

每个观察器在两种托管优化下分别编译 11 份 C# 14 用户 DLL，逐份独立测量 17 个
场景。每个本机配置的分母为 34 场。两种托管优化共 22 份 DLL。Debug 表示关闭
托管优化，Release 表示开启托管优化。本机模式以安装库和实际编译命令为准。

    CUSTOM、CUSTOM_CAST    先写一个元素再抛出同一密封用户异常。分别由强类型字段
                           和对保存异常的显式转换获取 Message，包含零和孤立代理。
    START、COUNT           Array.Fill 的负数、越过上界和 Int32.MaxValue。
    COVARIANT              协变视图尝试写入错误类型，目标应全保留。
    PARTIAL、RELIABLE      同一组源元素的第二项不可转换。普通复制保留首项写入，
                           ConstrainedCopy 应在第一次写入前拒绝。
    MISMATCH               元素声明不兼容，即使零长度也要比较实际异常。
    COPY_START             负源起点。
    COPY_DESTINATION       负目标起点和目标剩余空间不足。
    COPY_LENGTH            负长度和源剩余空间不足。

index 仅显式装载 System.Private.CoreLib、System.Runtime、System.Collections，
使用实际字符串下标。snapshot 是单独编译的观测程序，额外装载原版 System.Memory，
用 AsSpan().ToArray() 建立每个被测字符串的只读观测副本。两种程序保持各自原版
DLL，禁止用一个观察器通过补齐另一个的失败，或把新增用例合入旧 K09 分母。

证据与失败归因

每份 DLL 的 Oracle 仅在微软进程运行。它调用两遍，直接读取原异常的精确类型、
HResult、参数名和消息，复核供 C11 调用的标量读取方法。UTF-16 各码元原样比较，
未经过文本编码回退。原始十六进制输出中减号表示 null，空串保留空列。
reference/reference.json 记录文化与 UI 文化、来源摘要、输入 DLL 摘要和预期。
同名方法在不同 DLL 代表不同操作，必须按观察器、托管优化、用例和输入关联。

每个输入启动一个独立的安装包 C11 消费进程。复用 ../coverage/csharp 里的
host.c、observe.py 与 reference.py。宿主只得到安装库、程序集、入口与参数。
Execute 每次只执行一次。两个筛选器分别拒绝和接受同一异常。记录次序为调用前、
两个筛选器、内层 finally、catch、外层 finally、GC.Collect 后。每个时间点记录
两个源对象和三个目标对象的引用身份。五个初始不可变对象编号 1 到 5。0 表示
null，-1 表示未登记对象。捕获后在同一上下文先读取 35 格快照、HResult 与精确
类型，再逐项读出名称与消息。类型码由密封类型检查或精确运行时类型比较产生。
后续调用 FollowUp(29) 检查已提交顺序。在进入前拒绝且可继续时应保持 29。

Debug、Release 各保留 build.json、逐请求 .in、原始 .tsv、.err 与 events.jsonl。
behavior_matched 只表示顺序、数组、HResult、类型和后续调用相同。消息或参数
仍可失败。observation_failed 表示执行后读取不完整，prepare_rejected 须有阶段 8、
零步、零效果与可继续的后续调用。只有 match 计入完整匹配。成功行不含真实步数。
本组没有替代内部压力回收、支持服务逐项撤除或资源生命周期的专项证据。
