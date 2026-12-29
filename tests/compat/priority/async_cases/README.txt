TASK-033、TASK-038、TASK-050  回调、任务异常和异步边界

从仓库根执行。$b 指向已构建 compat_priority 和 priority_plain 的测试树。
两个宿主都通过公开 C ABI 加载同一个真实 DLL，前者额外记录调用和字段轨迹。

    $p = Join-Path $b 'tests/compat/priority'
    python -B tests/compat/priority/async_cases/verify_async.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe"

传入 --output 和一个尚不存在的目录可保留 DLL、oracle.tsv、callbacks.tsv、
all.tsv 和 raw.tsv。默认成功后清理临时目录，失败时打印保留位置。
需要 SDK 10 和共享运行库 10.0.14。编译命令单节点，关闭共享 C# 编译，
子进程 DOTNET_PROCESSOR_COUNT 为 1。无需安装或修改 NovaCLR SDK。

程序以 C# 14 编译。独立参照用 dotnet --fx-version 10.0.14 执行 DLL
的 Main，记录元数据令牌及五个输入 0、1、-1、Int32.MinValue、Int32.MaxValue
的预期值。随后 C 宿主只按 i32(i32) 入口调用。脚本校验 DLL 摘要不变。

默认判据先向每个宿主提交六个同步回调、八个终态任务入口和一个真实挂起入口，必须退出 0。
为兼容旧路径，callbacks.tsv 保存本轮应成功的全部入口。再混排全部 16 个入口，
必须退出 1，并逐项校验每对错误行、输出哨兵、汇总和最后的 Recovery。
两端诊断中的方法令牌须对应真实 DLL，IL 位置须一致。若扩大支持范围使
某项拒绝变成成功，应先审核输出并迁移判据，不能直接吞掉意外成功。

  30 个返回值覆盖 C# 14 扩展成员、空条件赋值、实例委托、多播中断、
  移除处理器、取消异常继承、异常链与 finally。插桩端还检查 Apply 的
  字段写入次数以及 Cancel 抛错次数，避免只比较最终整数。

  5 个未捕获异常要求状态 6，按输入核对 TaskCanceledException 或
  TaskSchedulerException。参照行以异常 HResult 选择宿主哨兵。未捕获
  异常没有成功返回值，该行不作为 HResult 逐值相等的依据。

  40 个终态任务返回值覆盖 CompletedTask、FromResult 的属性及等待器、
  FromException 的失败状态、立即完成的 ValueTask<int>，以及两个已完成任务
  的 WhenAny。Join 由 C# 编译器生成内联数组并通过 ReadOnlySpan<Task<int>>
  调用 WhenAll。Continue 在父任务已经结束时选择 ExecuteSynchronously，
  运行托管回调并返回独立子任务。插桩端校验各入口的 call、callvirt、
  newobj 次数，另核对 Resume 调用和 Apply 的字段写入次数。

  Suspend 的 5 个返回值覆盖 TaskCompletionSource<int> 驱动的挂起与恢复。
  每个输入先检查输出任务未完成，再由调用方完成输入任务。成功输入经过
  unchecked 加法，取消和调度器异常分别进入对应的 catch。插桩端核对
  MoveNext 两次执行之间确实返回了调用方，且在设置输入后恢复。限定
  Release 结构体状态机、同一次调用内的单线程完成。尚未验证线程池、
  后台并行或跨宿主调用挂起。

  脚本另将 Blocked.cs.in 复制到隔离目录作为独立库。该库只编译，不交给
  微软运行库执行，否则会无限等待。两个 C 宿主均应在尚未完成的 Task 的
  Result、Wait、GetAwaiter().GetResult() 和配置等待器 GetResult 处返回
  状态 5。共检查 20 次拒绝、诊断位置、未改写的输出哨兵及任务源构造轨迹。
  Wait(0) 是非阻塞查询，其实际布尔结果由 TaskSourcesCases 另行核对。

  复跑旧版时显式选用以下互斥参数，均保留 30 个回调结果、5 个异常和
  对应诊断，不运行独立阻塞负例。--b18 断言 40 个任务结果与 5 个拒绝，
  --b17 断言 30 个任务结果与 15 个拒绝，--baseline 断言 45 个拒绝。
  脚本不会自动探测宿主或放宽默认判据。

2026-12-18 作者自检，Windows x64，b19 两宿主每端均匹配 30 个回调结果、
45 个任务结果、5 个未捕获异常，另拒绝 20 次无限阻塞操作。原始轨迹
651 行，其中 Suspend 占 161 行。--b18 复跑上一版宿主通过。两次生成的
AsyncCases.dll 摘要均与下方 b10 记录一致。独立 TaskSourcesCases 和
TaskResumeCases 合计 16 个方法、80 个结果在两宿主分别通过，覆盖任务源
的重复完成、已完成路径、两次挂起之间的 GC、同一任务多个等待者和异常身份。

2026-12-18 作者自检，Windows x64，b18 两宿主按默认判据通过。与 b17
使用相同的 AsyncCases.dll 和 .NET 10.0.14 参照。本轮记录 490 行轨迹，
其中 Join 45 行、Continue 60 行。Suspend 保持状态 5，诊断位置 IL_0000。
同一脚本加 --b17 复跑旧宿主也通过。另在 Task18Cases 的八个入口核对
切片、空视图、同步延续链及异常身份，两宿主分别匹配全部 40 个结果。

2026-12-18 作者自检，Windows x64。使用相同 AsyncCases.dll 和 .NET 10.0.14
参照，b17 两宿主默认判据通过，记录 385 行原始轨迹。b16 两宿主带
--baseline 复跑通过，记录 285 行。Continue 入口在 b17 到达 IL_000D 时
拒绝不支持的类型槽，Join 和 Suspend 仍在 IL_0000 拒绝。两次输入映像
摘要与下方 b10 的记录一致。独立 TaskCases 还覆盖显式 Task<int>[] 参数
的 WhenAll，验证结果顺序、任务或等待器跨 GC 持有结果、空数组、空元素
和失败传播。该数组重载不替代本目录 Join 入口的跨度重载。

2026-12-18 作者自检，Windows x64，3b234c8 加未提交工作区，SDK 10.0.403。
b10 两端均通过以上检查，混排重放得到 285 行原始轨迹。另以 fresh10
两端在新目录按默认参数复跑，重新编译的 DLL 摘要一致，全部检查通过。
本目录未汇入 BCL 声明覆盖统计，未验证默认调度器或真实并发。

    AsyncCases.dll 88c715f6ddb67ce5ace96aaa3587ae7974687efe58d857af192c320cfebd6793
    b10 compat_priority.exe 154d742c87c752a0ba3f9c5cbff7bc5fa3fc05134b4200cd7b755a974f2becd0
    b10 priority_plain.exe 0766f77bc4c3eff62ce555bb16c080c44eb0c96a4a7d2ac404e70d31904574ad
