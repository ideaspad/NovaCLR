TEST-051 · 块操作与托管地址前缀

使用 Windows x64 MSVC 开发环境、Python 3.11+、Microsoft.NETCore.App 10.0.14 与
同安装根的 SDK 10.0.403。运行前必须准备好同一修订的候选静态库和内部头文件。
仓库根目录已有独立 Release 构建时，可执行以下 PowerShell 命令。

    $dn = (Get-Command dotnet -CommandType Application | Select-Object -First 1).Source
    $fx = Join-Path (Split-Path $dn) 'shared/Microsoft.NETCore.App/10.0.14'
    $report = Join-Path $env:TEMP ('nova-block-' + [guid]::NewGuid())
    python -B tests/kernel/block/run.py --source . --runtime $fx --candidate build/novaclr.lib --out $report

Debug 库需追加 --debug 以匹配 CRT。--source 指向直接包含 src 的源码根，--out 必须
是新的输出目录。复用 tests/kernel/coverage/il/managed.cpp，探针需要识别 LimitExceeded。
正常应得到 37 项、零差异并退出 0，任一结果、轨迹或首错不符都会失败。失败后查看
summary.csv、manifest.tsv、observed.tsv 和 hashes.json，换新目录重试。

BlockFixtures.cs 将 methods.tsv 中的独立 IL、局部签名和初始化标志写入标准托管
Coverage.dll，再用 PEReader 回读。微软工具不运行这些方法。每个入口使用独立静态
存储、堆与方法实例目录，框架输入为经核验的原版 CoreLib、Runtime、Collections。
传入整数 0x01020304，以区分部分拷贝的字节序与写入长度。24 项成功用例须命中完整
指令轨迹，含 cpobj 同址、引用和含引用值类型、cpblk、initblk 的零长度与低字节语义、
unaligned. 1/2/4 对块、间接和字段的读写、readonly. ldelema 后读取或充当复制源。
前缀与目标共用一次计费位置。

5 个准备拒绝检查未初始化地址逃逸、整数地址、只读位置写入，包括长度为零的填充。
8 个执行拒绝检查授权范围、单一数组元素借用、超过 16 KiB 上限、非空同址、完整及
部分引用覆盖。每项按图像、Token、IL 位置、状态与步数核对，不以任意失败充数。
此套件没有读取失败后 VM 内存，不证明拒绝前绝无部分提交。该属性须由 VM 专项断言。
结果属于内部解释路径。它不扩大 TEST-051 的 219 个编码分母，也不代表 AOT 或 ABI 验收。
