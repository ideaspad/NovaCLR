# TASK-004 原生标量基准证据

[负载定义](../development/benchmark-cases.md) · [统计规程](../development/benchmark-suite.md) · [Schema](native-benchmark.schema.json) · [采集与回放](../../benchmarks/native/run.py) · [拒绝测试](../../tests/benchmark_native/rejections.py)

## 复现

在仓库根目录、Windows x64 MSVC Developer PowerShell 使用 [开发环境](../development/DEVELOPMENT.md)中的 Python、jsonschema、.NET 10 SDK、CMake 和 Ninja。先确认同一份源码的 TEST-004 功能测试已通过。供电、后台任务、温度限制由操作者另记，机器标签用匿名短名。以下三步各应退出 0。

```powershell
$report = Join-Path $env:TEMP ("novaclr-native-" + [guid]::NewGuid().ToString("N") + ".json")
python -B benchmarks/native/run.py collect --host lab01 --out "$report"
python -B benchmarks/native/run.py verify "$report"
python -B tests/benchmark_native/rejections.py "$report"
```

第一步生成正样本，第二步离线重算结果，第三步在内存中逐项篡改副本，覆盖错误主体、缺件、重复 ID、乱序、混合频率、错误调用数、预热或正式结果、IL、块、IR 字节和缓存。后两步只需 Python 和 jsonschema。采集失败、输出已存在、回放不符返回 1，命令参数错误返回 2。失败时保留原始标准错误与提示的临时目录，检查第一处失败，不修补 JSON 或删除慢样本。中断留下的不完整文件单独保存。修复后用新路径整组重跑。

## 执行主体与制品

每份 UTF-8 JSON 的 `format=1`、`suite=native-scalar-v1`、`mode=diagnostic`。该格式独立于[微软参考组](benchmark.md)，只接受 Windows x64 自研解释器与同一 C 宿主的两个本地对照。无 AOT、外部 CLR、引擎、GC 实验和跨后端排名。不能从一次诊断推出上线阈值、吞吐改进、单次调用分位数或设备帧率。

- 采集器在临时目录复制源码，以 Ninja Release、MSVC 构建静态 novaclr，独立编译链接[纯 C11 宿主](../../benchmarks/native/host.c)及 [C++17 内部测试](../../tests/benchmark_native/ir_metrics.cpp)，均使用 /O2、/MD、/GL-、/W4、/WX。只用 .NET SDK 构建 [Probe](../examples/Probe/Program.cs) 和生成的 Work，测试进程直接启动原生 EXE。公开 invoke 经过[运行库入口](../../src/host/invoke.cpp)，默认选项只解释。BM-103 另核查实际缓存。后续若默认路由改变须另行记录实际命中，不能沿用本标记。
- `revision` 是 Git HEAD 或 snapshot。工作区可能有未提交修改，以 `runtime_sha256` 标识实际构建源码，顺序为根 CMakeLists.txt、公共头、按路径排序的 src 内 .cpp 与 .h。采集脚本、C 宿主、IR 测试和 Schema 组成 `harness_sha256`。两个工程各按 .cs、.csproj 顺序组成 `input_sha256`，Probe 在前。组内以一个 NUL 字节分隔文件内容。`artifacts` 分别记录两个 DLL、两个 EXE 和静态库的原始字节摘要。回放只验证格式与语义约束，摘要不能证明采集者身份。
- `series_id` 标识整组，`run_id` 标识每次子进程。按种子 37 用 Python Random 每轮打乱 empty、c、interp、startup、ir 共五项，串行启动七轮，再补三次 startup。一共 38 个进程。一项不符合计划或程序退出非零就拒绝整份。QPC 原始刻度除以同一 `frequency` 得到秒，分别取每组进程样本的中位数。保留短样本，短于 1 ms 的测量尤其易受噪声影响。

## 原始数据与判错

**BM-101**　每进程先做完整预检，再计时一批。每批按顺序重复 8192 次输入表 `[INT32_MIN,-1,0,1,4,10,11,INT32_MAX]`，top 固定 10。empty 直接取 x，c 调用禁止内联的同签名 C 限幅函数，interp 预解析 `Probe.Clamp i32(i32,i32)` 后逐次调用公开 ABI。计时包括取参、调用或取值、状态判断、写结果和有符号 64 位累加，结束后逐项对照预期表。Python 另按 min/max 重算两批和。所有计时以 65536 为分母，显示 ns/op，空壳单列不扣除。

**BM-102**　每次预读同一 Probe.dll，五个 ticks 依次围住 create、load、resolve、首次 invoke(4,10)、第二次 invoke(11,10)，以 ms 显示。load 返回即释放输入。结果必须为 4 和 10。最后读到的 PeakWorkingSetSize 为整个进程截至此刻的峰值工作集字节，汇总列出十次最大值。进程新建，磁盘缓存不控制。文件读取、进程创建和销毁不计入五段。两项 Probe 测试均在计时后确认错误签名 `i32(i32)` 返回 4 且不改写哨兵。

单次调用可能接近 QPC 的一个刻度。若只记录到一两个刻度，应明确注明受时钟分辨率与取时开销限制。出现零刻度时拒收该组，保留原始输出，禁止把零改写为最小正值。稳态每项均值用 BM-101 的完整批次估计。

**BM-103**　内部测试针对 Work.dll 中 Short 和 Dense 各 128 项，分别按 i=0…127 取 x=1000+i mod 9。短方法返回 x+1000+i。密集方法连续比较 x 与 1001…1008，命中首个严格小于的阈值就返回 2000+10i+阈值序号，未命中用序号 8。独立预期分别为 2000+i+(i mod 9) 与 2000+10i+(i mod 9)。

- 每组先批量解析，再批量首次调用、重复解析和重复调用。首次无程序，复查同方法句柄与同缓存项各 128 次。重复解析仍含符号查找。另在独立解析映像上批量调用 ir::compile，包含验证、转换、结果存入预留向量，排除执行与析构。五段全部按 128 项换算 µs/方法，不能把首次与重复调用的差值当作纯编译时间。
- 每个 rows 元素依次为方法名、首次值、重复值、可达块数、IL 长度、逐指令相对 IL 偏移。短方法 1 块，8 字节，偏移 0、1、6、7。密集方法 17 块，118 字节，每条条件与返回占 14 字节，组内偏移 0、1、6、8、13，末尾偏移 112、117。逐项核对独立预期以及缓存与直接转换的一致性。有效载荷 `ir_bytes` 是全组指令数乘 28 加块数乘 12，排除容量余量、分配器、程序头和元数据。

## 变更与恢复

本版只做诊断。升级编译器导致 IL 形状变化时，先检查独立反汇编再更新预期。负载、计时边界、IR 布局或后端变化时升级套件，配套保留旧读取器、Schema 和原始样本。恢复时切回对应版本的工具与输入，在新目录重新采集。旧记录只读，禁止合并不同版本。
