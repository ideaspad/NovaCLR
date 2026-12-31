TEST-078　用户程序集中的写入、别名与异常

适用 Windows x64，PowerShell 7，MSVC x64 开发环境，Python 3.11+，SDK 10.0.403
和 .NET 10.0.14。由同一候选分别构建并安装 Debug、Release，参见仓库根
docs/tasks/077-r5-closure.md。以下 $work 指实施单使用的工作目录。输出必须使用新路径。

    $script = 'tests/kernel/arguments/run.py'
    $before = Join-Path $work 'arguments'
    python -B $script $before --debug "$work/sdk-Debug" --release "$work/sdk-Release"

重验下一候选可沿用第一次成功生成的微软参照及原始 DLL。把 $next 指向下一候选的工作目录。

    $after = Join-Path $next 'arguments'
    python -B $script $after --debug "$next/sdk-Debug" --release "$next/sdk-Release" --reuse "$before/reference"

两次都须核对退出码。0 要求每个本机配置独立得到 320 行匹配且记录一致。非零时核对
summary.json 中的首差和计数。构建、参照或输入校验失败时先查报错和对应子目录的日志。
任一正例被拒绝、抛出未捕获异常或返回错误结果都失败。保留旧目录，不用下一候选覆盖原始失败。

输入

应用程序集 Parcel.dll 只使用 C# 14 的普通托管方法。Roslyn 的 /unsafe+ 仅用于允许
SkipLocalsInit 属性。没有 unsafe 代码块。Oracle.dll 在独立微软进程中执行每个公开入口
两次并校验手算结果。编译器、运行时、宏和命令记录在 reference 目录。宿主与比较器复用
../coverage/csharp/observe.py 和 host.c，仅传入业务 DLL、入口、实参及三份固定框架实现。
宿主不知道期望值，未配置额外启动开关。

同一批入口分别关闭及开启托管优化。每个优化下，原版和 REWRITE 版保持公开调用者的 CIL
一致，改动 Split、Put 和 Write 的控制流或参数转发。脚本对照真实方法体，检查四份图像
摘要彼此不同、局部初始化标志符合预期且每份手算参照的 80 行摘要固定。每个原生配置
运行 2 种优化 × 2 份实现 × 20 个入口 × 4 个输入。两种原生配置分开计数。

    Shipping.Ledger 的前 11 个入口输入 -15、-7、0、23。
    Initialized 与 Seeded 分别用默认清零和显式赋值作为对照。
    First、Last、Direct、Reversed、Joined、Wrapped 和 Generic 测试完整赋值、普通尾参、
    分支、两层转发及泛型。Alias 与 AliasReversed 把同一局部传入两个 out 位置，交换写入
    顺序后最终值分别是整箱数和散件数。

    Ledger 的 Interrupted、Cleanup、Filter 以及 Shipping.Inventory 的六个入口
    输入 -1、0、1、2，区分写前抛、部分写后抛、写完后抛、正常返回、筛选和 finally 顺序。
    Inventory.Fresh 的未赋值结构体含两个引用。先写第一字段，强制 GC 后读取第一字段，
    再写第二字段或抛出。异常时只观察已初始化的旁路计数。Previous 预置两个字段，
    由筛选器和 catch 分别读取。Conditional 的负输入保留原值。Distinct 与 Shared
    在两个不同字段或同一字段接收写入。AlwaysThrows 在写前或写后抛出。

复核

reference/manifest.json 保留微软期望值、入口令牌、来源和 DLL 摘要。每份输入的 rows.csv
和 methods.csv 分别记录结果与方法体、局部初始化和异常区数量。Debug、Release 下的
build.json 记录宿主、头文件和库摘要。image-*.in、.tsv、.err 和 observations.jsonl
保留顺序和原始结果。比较前后版本时先核对 reference 摘要和每行的 asm_hash、entry、
argument、method_token 及 expected。拒绝移动到新位置仍计失败。成功时宿主的诊断占位
零不能证明执行步数、屏障或回收次数。测试验证程序可见结果。非法 IL、只读借用、
真实根图与压力回收还需 TEST-078 的其他测试。
