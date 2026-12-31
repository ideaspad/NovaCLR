# .NET 10 弱目标与终结器等待参照

本目录仅运行微软 .NET 10.0.14 的 Windows x64 进程。不加载 NovaCLR，不授予终结器或句柄服务。参照用于说明行为预期，不能据此将任何运行时能力记为已验收。

使用 PowerShell 7，在仓库根执行以下命令。dotnet.exe 需与 SDK 10.0.403、引用程序集 10.0.14、运行时 10.0.14 位于同一安装目录。若默认 dotnet 不符合，可把 `-Dotnet dotnet` 改为准确的 dotnet.exe 路径。

```powershell
./tests/kernel/gc/reference/WaitCases.ps1 -Dotnet dotnet -Repeats 30
```

默认使用新的临时目录，或用 `-OutDir` 指定尚不存在的目录。脚本验证 CoreLib 的 SHA256，禁用运行时前滚，保存源码、可执行程序集、配置、输入摘要、每次退出码和标准输出及错误。单个进程超过 60 秒视为实验超时。该保护只约束参照采集。每轮启动一次弱引用试验和三个独立等待试验。加 `-WeakOnly` 可只运行前者。

- `WeakReferenceCases.cs` 在独立进程观察 16 行。前三行覆盖短弱、长弱、复活、依赖链和孤立环，接着十行覆盖重复登记、抑制位及回调中的再登记，最后三行覆盖空键、依赖值更新与解除关联。任一行数不符、运行失败或多轮结果不稳定时停止，保留 `reference-*.txt` 等原始输出。与内核模型进行逐行比较请另用上级 `verify_deferred.ps1`，提供独立编译的 `-Kernel`。
- `WaitCases.cs` 让父终结器重登自身、触发收集并调用等待，用 `GC.KeepAlive` 保持接收者活到方法末尾。模式 0 只进行这些操作。模式 1 在父回收前增加子对象。模式 2 在子回调内再分配孙对象并回收。脚本为每个模式保存 `wait-轮次-模式.txt`。三个时间点依次为首次 GC 后等待、仅再等待、下一次 GC 后等待。下表每格按父、子、孙累计回调数排列。

| 模式 | 首次等待 | 仅再等待 | 下一次 GC 后等待 |
| --- | --- | --- | --- |
| 0 | 1、0、0 | 1、0、0 | 2、0、0 |
| 1 | 1、1、0 | 1、1、0 | 2、1、0 |
| 2 | 2、1、1 | 2、1、1 | 2、1、1 |

模式 2 中，子回收时父回调已结束，所以父重登记可在首轮排空期间再次被提升。终结器自身调用等待返回时子回调均未开始。参照还核对父回调不在调用方线程，存在子回调时父子使用同一终结线程。源码依据为 [CoreCLR 轮次与等待](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/vm/finalizerthread.cpp#L573-L618)和[托管终结循环](https://github.com/dotnet/runtime/blob/v10.0.14/src/coreclr/System.Private.CoreLib/src/System/GC.CoreCLR.cs#L282-L316)。这些观察限于锁定的版本及环境。
