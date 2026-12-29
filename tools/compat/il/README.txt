TASK-020 · Windows x64 实现程序集 IL 清点

从仓库根复验

python -B tests/compat/il/verify.py
python -B tests/compat/il/verify.py --patch 10.0.14

需要 Python 3.11、.NET 10 SDK 和所选版本的 Microsoft.NETCore.App win-x64。
--patch 默认 10.0.10，也接受 10.0.14，后者与同补丁引用程序集清点相对应。
可用 --runtime 指向指定的 shared/Microsoft.NETCore.App/<patch> 目录。
默认按 dotnet --list-runtimes 精确选补丁，不自动选择其他版本。
脚本在临时目录构建工具和独立合成测试，将静态清点报告与
tests/compat/il/win-x64-<patch>.json 逐项比较，不覆盖已存证据。
要单独重建新报告，可在 PowerShell 7 执行

$patch = '10.0.14'
$work = Join-Path $env:TEMP ("novaclr-il-" + [guid]::NewGuid().ToString('N'))
$runtime = Join-Path $env:ProgramFiles "dotnet/shared/Microsoft.NETCore.App/$patch"
dotnet build tools/compat/il/IlInventory.csproj --artifacts-path $work -c Release -p:Platform=AnyCPU
if ($LASTEXITCODE -ne 0) { throw 'Inventory build failed' }
dotnet "$work/bin/IlInventory/release/IlInventory.dll" --patch $patch $runtime > "$work/report.json"
if ($LASTEXITCODE -ne 0) { throw 'Inventory failed' }

本次作者自检使用 Windows x64、SDK 10.0.403、C# 14、Release。
工具和目标文件集独立，运行清点工具所用补丁不决定被读取的实现补丁。
每版均含 172 个托管 DLL 和 13 个本机 DLL，观测的 203 种编码中有
99 种超出标量解码范围。两版的具体方法和指令数量分开记录。

补丁       MethodDef   IL 方法  静态指令  超出范围的指令  含这些指令的方法
10.0.10     137847    131771   2850494        806808          108533
10.0.14     137880    131802   2851785        807170          108564

10.0.10 的源修订为 f7d90799ce4ef09a0bb257852a57248d2a8fb8dd。
10.0.14 的源修订为 0427b9abbead3fa64c6655eb4290c537397131fa。
复跑同时验证 7 条错误 IL、未登记补丁、补丁不匹配和不全的 DLL 集合均拒绝。

设计与判定

1. 从所选 shared/Microsoft.NETCore.App 实现目录的 .version 和
   Microsoft.NETCore.App.deps.json 核对补丁和 win-x64 资产清单。用 PEReader
   遍历根目录每个 DLL，逐项核对托管资产与本机资产，缺件或额外 DLL 均失败。
   System.Reflection.Metadata 只读取元数据和 IL，不加载或执行被检查程序集。
2. 统计元数据表原始行数（含私有成员、编译器生成项和 <Module>）。MethodDef
   按有 IL、无 RVA、非 IL 且有 RVA 互斥计数。无 RVA 再细分抽象、外部和其他。
   单独统计 P/Invoke、InternalCall、Runtime 和 Native 标志，标志可能重叠。
   本清点不计算公开 API 覆盖率、可达性或运行时指令频率。
3. 用 Reflection.Emit.OpCodes 的操作数形状遍历每个 IL 方法，前缀单独计数。
   未定义指令、缺操作数、越界 switch 表均使整轮失败。每个编码分别记录
   静态出现次数与包含它的方法数。异常区不当作 IL 指令。
4. 将观测编码与 src/ir/program.cpp 的标量 Decoder::next 对照，记录当前
   语法解码范围。范围内的方法仍可能受签名、调用目标、局部量、异常处理、
   栈和执行后端限制。独立对象等实验路径不计入该范围。更新解码器后应复核
   编码清单和归档。所有被统计方法在 NovaCLR 中的执行状态均为 NOT_RUN。
5. 按文件名的序数排序，对每个 DLL 依次追加 UTF-8 文件名、零字节和原始
   文件的 32 字节 SHA-256 摘要，对整个序列计算 SHA-256。另记录 CoreLib
   的单独摘要。归档无绝对路径或时间戳。验收逐值核对，拒绝只看总数。
