TASK-034 关闭硬件加速时的异常路径

范围
    固定 Windows x64、SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
    只在 .NET 参照进程中设置 DOTNET_EnableHWIntrinsic=0，并检查所有 ISA 类型的 IsSupported。
    每个入口直接调用一个方法，参数均为该类型默认值。正常返回映射为 x，
    捕获 PlatformNotSupportedException 映射为 ~x，五个输入仅用于检查控制流。
    不据此判断硬件可用、算术数值或指针访问是否正确。
    CpuId 的 .25 参照在同一环境下正常返回，须另建寄存器值参照，因此不进入本组。

输入与证据
    isa26.csv 从 .25 的成员预检 members.csv 按 isa.select 的公开静态调用范围提取。
    原清单 SHA256 f3900aee9517f4a427f365c3626d26e1f9751401a3d22c6a3694e96a4ccf25fb。
    保持原顺序，排除 System.Runtime.Intrinsics.X86.X86Base.CpuId 后用 UTF-8、LF 写出。
    不从被测运行时的契约表生成期望。build 在独立空目录使用 Calls.cs 解码真实调用边界，
    核对程序集身份、类型、签名、方法令牌和直接成员引用的唯一性。使用 .NET 参照生成 reference.out。
    调用清单 members.csv 与参照程序集 priority/Isa.dll 构成两宿主的共同输入。
    原始调用轨迹 raw.tsv 必须按 TSV 顺序逐入口连续五次匹配。trace.tsv 仅保留每个站点一条。
    任意入口失败都令采集失败。保留原始失败输出，不能按部分成功生成新索引。

复现命令
    在仓库根目录运行，以下 R 代表新的空输出目录。P 和 T 是使用同一运行时构建的
    priority_plain.exe 和 compat_priority.exe 的完整路径。run 与 reject 目录不得预先存在。

    python -B tests/compat/priority/hardware/test_isa.py
    python -B tests/compat/priority/hardware/test_isa_direct.py
    python -B tests/compat/priority/hardware/isa_direct.py build --directory R
    python -B tests/compat/priority/hardware/isa_direct.py collect --directory R --run R/run --plain P --native T
    python -B tests/compat/priority/hardware/isa_direct.py verify --directory R --run R/run --plain P --native T
    python -B tests/compat/priority/hardware/isa_negative.py --directory R --run R/run --plain P --native T --output R/reject

    verify 检查保留的产物与指定宿主，不能替代独立执行。独立复跑应在另一空目录用同一
    宿主重新执行 build 和 collect，再逐字节比对 summary.json。
    最后一条命令在临时副本上替换证据，另将同长修改过的 DLL 仅交给 NovaCLR 测试宿主。
    负例要求无成功入口、无调用轨迹、拒绝码为 3 或 5，输出哨兵保持不变。
    .25 全部 7259 个入口的原始诊断仍使用 isa.py。

指针参数独立对照
    以 .28 冻结分组的 partition28/other.csv 为 W，沿用上方两套宿主和新空目录 R。
    清单 SHA256 为 28973ade0234e254a6a7254fa3d5027ecf0bbf65c6aeb7b89e056da4109f5882。

    python -B tests/compat/priority/hardware/isa_pointer.py --members W --directory R --plain P --native T

    添加 --write 可在参照执行通过后重建 isa_pointer_catalog.inc。省略两个宿主参数时
    仅重建参照并检查目录表。独立重跑使用另一新目录，同一宿主下比对 run/summary.json。
    此组的 1756 个静态方法均在指令不可用时接收由 ldc.i4.0 转换的空指针。签名区分
    指针目标类型，运行时不读取地址。AVX2 的 48 个 Gather 重载按 unchecked((byte)x)
    传递 scale，合法的 1 触发 PlatformNotSupportedException，非法的 0 和 255
    先触发 ArgumentOutOfRangeException，分别返回 ~x 和 x ^ 555。其余入口的非指针
    参数均取默认值。结果只记录异常控制流，不进入 isa26.csv 或算术能力统计。
    两套宿主还要拒绝将首个调用里的 ldc.i4.0 改为 ldc.i4.1 的独立 DLL。
    每组五次输入都须返回状态 5，保持输出哨兵且不产生轨迹。变异副本只交给 NovaCLR。

正式成员预检
    由 isa_pointer.inventory(W) 的第一项得到 1756 行，保留 W 表头和原序，按 UTF-8、
    LF、csv.DictWriter 保存为 isa_pointer29.csv。清单 SHA256 为
    c08478c994922799af2825ecdcab44d3174c6becdd951eb2a55e41284f03bb7f。
    正式采集使用 tools/compat/coverage/isa_pointer_refs.py，见该目录 README.txt。
    采集会重建 DLL 并执行普通、插桩宿主和变异拒绝对照。重建索引时另用 SRM 重读
    真实成员令牌和调用点。该组仅证明关闭硬件加速时的异常路径。
