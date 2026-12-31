TEST-051 · 静态帧转移与前缀目标差异

前置 Windows x64 MSVC、PowerShell 7、Python 3.11+，SDK 10.0.403 及其 .NET 10.0.14
框架和引用包。候选静态库及私有头必须来自相同源码。已有 Release 构建时在仓库根运行。

    $dn = (Get-Command dotnet -CommandType Application | Select-Object -First 1).Source
    $fx = Join-Path (Split-Path $dn) 'shared/Microsoft.NETCore.App/10.0.14'
    $report = Join-Path $env:TEMP ('nova-tail-' + [guid]::NewGuid())
    python -B tests/kernel/tail/run.py --source . --runtime $fx --candidate build/novaclr.lib --out $report

--source 指向含 src 的源快照根目录。Debug 静态库另加 --debug。输出位置必须是新目录。
预期 40 项通过、18 项独立参考结果、12 项单条件突变均被拒绝，恢复原件通过并退出 0。
失败先查 summary.csv，核对 oracle.tsv、observed.tsv、manifest.tsv、hashes.json。
预算为零时还没进入入口，IL 偏移未知（以 4294967295 表示），图像索引与方法令牌指向入口（图像 0）。
预算为正时要求拒绝点精确指向第一个未获计费的真实图像、方法及 IL 偏移。

TailFixtures.cs 使用 metadata API 生成确定性的 Transfers.dll，并回读方法签名、IL、
异常节数。仅在独立 .NET 10.0.14 进程运行明确选择的 18 个方法，保留结果和异常类型。
候选单独链接 novaclr.lib，三份框架实现文件通过 FrameworkInput 认证。每个入口独立建域内
实例、静态存储和堆。参考结果只用于差分，候选轨迹来自实际槽位计费回调和 CallStatus。

- 16 个候选正例中，15 个正常结果与参考实现逐项比对。break 在无调试器的候选进程检查
  一次计费、一次中断通知计数和继续后的结果。为避免触发平台调试器，该项不调用参考实现。
- jmp 转发当前参数，包括 starg.s 修改后的值。tail. call 可换用不同数量的整数实参。
  两种转移各递归 4096 次，最大帧数限制为 1。逐项比较令牌与偏移，要求转移后目标执行，
  不能补算调用者 ret。另验证普通父调用的继续点、父帧异常处理、无返回值及压力回收期间
  挂起帧中引用的有效性。压力用例会核对实际回收次数大于零。
- 13 项准备期拒绝必须零步且首错精确，覆盖非法栈、签名、异常区域、错误前缀及当前
  不支持的实例和借用形态。另 11 个预算断点分别校验完整执行轨迹的前缀，禁止重放。
- no. 三组用例使用类型正确的对象、数组内有效索引、非空接收者，分别对应掩码 1、2、4。
  去掉前缀的三个对照均正常返回。当前 .NET 10.0.14 的三个前缀形式均为
  System.InvalidProgramException，候选则在准备期以 Unsupported 拒绝。这里记录的是
  目标接纳差异并保持红项，不能视为异常等价或 FE19 执行命中。无效掩码另判 BadImage。
  此结论只对应实测补丁和具体操作数组合，不能代表其他实现、版本或平台。

本套件仅检验内部解释路径。在 tests/kernel/coverage/il 的 219 个原始编码对账中，
只有独立成功运行和转移证据才可计入覆盖。局部测试通过不抵扣剩余缺项。
