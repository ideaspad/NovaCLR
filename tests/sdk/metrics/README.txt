TASK-010 · Windows x64 本地标量 SDK 诊断 · 2026-12-18

范围

BM-601、BM-602 的部分负载已测。可用制品为本地自建的 trial 包，支持 C01 和 C02。
本记录不作发行许可、跨目标比较、性能回归或优化结论。完整 P6 配套包仍未测。
使用文档见 docs/tasks/010-sdk.md 与 docs/development/benchmark-cases.md。

复验

从仓库根用 Python 3.11+ 回放归档即可核对原始样本、计数、校验和与汇总。
第二条命令另验证 11 个拒绝用例。退出 0 表示检查通过。

python -B tests/sdk/metrics/run.py verify tests/sdk/metrics/local-scalar.json
python -B tests/sdk/metrics/rejections.py tests/sdk/metrics/local-scalar.json

原始文件 SHA-256 为 00a4ee8f4d503a1f786bd64d445fb394260900e1ffab15d9529157bfedc90b6b。
归档只含原始计数、文件长度和摘要。回放不运行制品，无法证明采集者身份或从摘要重建 ZIP。
核对本份证据的字节完整性可用 Get-FileHash tests/sdk/metrics/local-scalar.json。

在 x64 Developer PowerShell 另做一组需可信 /O2 包及构建时单独留存的清单摘要。
下列示例复用 tests/sdk/verify_package.py --output 产出的 local.2 及摘要，$out 指向该输出目录。
保持原包只读，无并发写入。新版本的构建输入、SDK 摘要及压缩大小可能不同。

$pkg = Join-Path $out 'local.2'
$pin = (Get-Content -Raw (Join-Path $out 'local.2.sha256')).Trim()
$result = Join-Path $env:TEMP ("sdk-" + [guid]::NewGuid() + ".json")
python -B tests/sdk/metrics/run.py collect $pkg --sha256 $pin --host lab01 --out $result
python -B tests/sdk/metrics/run.py verify $result
python -B tests/sdk/metrics/rejections.py $result

每条命令需退出 0。采集与回放失败退出 1，参数错误退出 2。保留标准错误，失败后用新路径重跑。
采集先由 tools/sdk/local_sdk.py 核对原包及独立链接。新 C11 宿主只使用安装头和库。
本次基础提交 3b234c8a32865b00aeed15e7933c849a217d358e，实际未提交构建输入另见
manifest.inputs_sha256。trial 清单 SHA-256 为 12cad5c4954722ab0e51112cf0a000c2c04bf367e3f26a054c20f4b541b70a1e。
环境为 Windows 10 19045、32 逻辑处理器、MSVC 工具集 14.44.35207、.NET SDK 10.0.403 生成的
Probe.dll。存在并行开发与构建，未测供电和温度。所有采样结果仅用于本地功能与计时链路复验。

BM-601

同一 .obj 用 /DEBUG:FULL 带宿主 PDB 和 /DEBUG:NONE 分别链接验证，均 /OPT:REF,ICF。
空宿主直接返回成功，VM 宿主强制引入七个 C 符号并执行版本、创建与销毁检查。
Probe 组改用包内 scalar_consumer.c 执行 C01、C02、边界与拒绝检查，并带 Probe.dll。
从 VM 到 Probe 的差额包括宿主代码变化。系统和 VC 运行库由宿主提供。

组合                 EXE 加 PDB 等原始字节    无调试符号字节    无调试符号 ZIP 字节    较前组 ZIP 差额
空宿主                            456192               9728                   4096                  —
加 VM                            1217024             131584                  56142              52046
标量宿主和 Probe.dll             1237504             143360                  61531               5389

另测本地开发 SDK 整个目录八个文件共 2690682 字节，含静态库 2675492 字节，ZIP 为 462704 字节。
ZIP 按路径排序、固定时间戳、DEFLATE 9，含 ZIP 文件头。增量为两次整包压缩字节之差，
未测网络协议或差分更新。原包没有带运行库 PDB 与剥离静态库的成对版本，也没有受验的
BCL 或 AOT 发布组合，这几项保持 NOT_RUN。补齐配套包、对应自检与许可后需独立扩展记录格式。

BM-602

batch.c 对已解析的 Probe.Clamp 每轮执行 65536 项。输入 x 为 ((37*i+37) mod 256)-64，
top 为 100。先将 i16 扩展为两个 i32 参数，再复制请求、逐项调用标量解释器、范围检查并转回 i16。
每一项在计时后按限幅语义验证，全部通过。Python 独立按周期核算预热及正式样本校验和 3622400。
每宽 7 个新进程，每轮用种子 37 的同一随机序列打乱宽度顺序。每进程预热 5 轮、正式 11 轮。
每列先取进程内正式中位数，再取 7 个进程结果的中位数。MAD 为总耗时相对中位绝对偏差。

宿主宽度   每轮分组     编码      拷贝      执行      解码     总 ns/项      ns/组     每轮 ms     MAD
       1      65536    9.467     9.981    40.147     9.518       78.856      78.856       5.168   0.87%
      64       1024    0.395     0.177    28.020     0.479       29.233    1870.898       1.916   0.69%
    1024         64    0.275     0.044    27.568     0.279       28.162   28837.500       1.846   1.25%

四段单位均为 ns/项，每组分别读取五次 QueryPerformanceCounter，记录的是整轮累计刻度。
执行段含分派、参数校验、标量 C ABI、解释器及返回码检查。总计另含循环、计数与计时器开销。
短阶段可能低于时钟分辨率。不同分组的计时器读取次数不同，不能从差值推断 VM 提速。
三种宽度每轮均实际调用 65536 次 novaclr_invoke_i32。ABI v1 无批量入口，单次真正跨界
处理 64 或 1024 项仍为 NOT_RUN，需另行约定批量参数与结果协议并记录实际调用次数后复测。
