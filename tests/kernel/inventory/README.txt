R8.2 同补丁输入与上游样本

从仓库根运行，使用 Python 3.11+ 和 PATH 中的 Windows x64 SDK 10.0.403，引用包及实现包
均为 Microsoft.NETCore.App 10.0.14。下列命令中的输出目录均须未创建，互不覆盖。
静态清点只读可信文件，不加载被检查程序集，不需要旧运行库或开发版索引。

    $dotnet = (Get-Command dotnet -CommandType Application | Select-Object -First 1).Source
    $fx = Join-Path (Split-Path $dotnet) 'shared/Microsoft.NETCore.App/10.0.14'
    $dir = Join-Path $env:TEMP ('inventory-' + [guid]::NewGuid())
    python -B tests/kernel/inventory/collect.py --runtime $fx --out "$dir/static"
    python -B tests/kernel/inventory/verify.py --inventory "$dir/static"
    python -B tests/kernel/inventory/gaps.py --inventory "$dir/static" --out "$dir/unverified"

前两项应返回 0，第三项在无执行记录时返回 3。参数错误退出 2，输入无效或采集失败退出 1。
verify.py 隔离复制输入再检查重复键、追加用例、混合来源、代跑、截断、摘要损坏和恢复。
人工构造的事件仅测工具。所有输出均为 UTF-8，摘要使用小写 SHA-256。

静态口径

collect.py 重建 tools/compat/surface、coverage/protected.py 和 il 的原始静态清单，与原有
冻结摘要及计数逐项核实。实现目录还用 bcl_audit/paths.py 的校验器独立核对 DLL 集合摘要。
剔除历史标量解码器标记。Boundaries.cs 复用 Signatures.cs，补齐受保护类型的接口身份、
逐类型父类与 InterfaceImpl 行以及各服务候选的标志。输出 summary.json 冻结其余文件摘要，
gaps.py 以独立复跑一致的 summary.json 摘要为输入锁。更换补丁或规则时须重新评审。

2026-12-30 作者在 Windows x64 用 Python 3.11.9 分三次新目录清点，summary.json 一致。
输入错配和输出重用均拒绝。数据细分如下。

* images.csv 锁定 167 份引用 DLL 和 172 托管、13 原生实现 DLL。元数据页 types.jsonl
  包含不可见类型及 <Module>。引用包共有 308 个接口，2,911 条接口实现边。实现包分别为
  509 和 6,795。接口实现边含重复语义可达路径，不代表实例化后实际分派。
* members.csv 逐个保存完整程序集身份、声明类型、种类、名称、签名。case_id 为该顺序五元组
  的紧凑 JSON 数组摘要，按 Python json.dumps 的默认 ASCII 转义、无空格及 UTF-8 计算。
  52,442 个直接公开声明与 2,160 个额外受保护声明合计 54,602，重复键为零。接口声明分别
  占其中 1,267 与 6 项。后者声明在公开接口上。访问器、枚举存储和继承副本不重复计入。
  surface/summary.json 另列 6,077 条转发、935 条外部转发和 20 条隐藏导出。
  这些数据不证明继承、转发、动态目标及实际行为已闭合。
* il.json 记录实现包 137,880 个方法定义、131,802 个 IL 体、2,851,785 条静态指令，
  203 种观测编码。constrained. 5,097 次、readonly. 32 次、unaligned. 1 次、volatile.
  1,814 次。未出现的合法指令仍需另测。services.jsonl 有 2,312 个不同位置，完整服务签名
  重复为零。207 个 InternalCall，894 个 Runtime 和 1,211 个 P/Invoke，后者含 390 个
  模块名为 QCall 的导入。标志分别计数，不能据此推断需要多少个原生实现。

逐项差距

gaps.py 可多次指定 --extra FILE，按五元键追加来源可核实的继承、转发或补充声明，表头为
assembly_identity,type,kind,name,signature,scope
scope 取 inherited、forwarded 或 additional。声明类型填本次查找的类型并在来源材料中保留
原定义。重复声明一律拒绝。已存在的声明应追加事件。输入清单摘要和事件文件摘要另记于 gaps.json。

若有实调证据，在上述命令追加 --events FILE --install SDK目录 --application 业务DLL。
同包同应用可多次给 --events，CSV 列如下，使用双引号转义含逗号的字段。
case_id,runner,target,library,header,application,corpus,backend,source,image,token,call_site,raw

runner 为 NovaCLR，target 为 win-x64。library/header/application 分别为安装库、安装头和
业务 DLL 摘要，corpus 为 summary.json 的 implementation_sha256。backend 为实测 interp 或 aot。
source 取 original_il、vm_service、platform_service、optimization、constant 或 unknown。
image 为实际实现程序集文件摘要，token 为 8 位大写 MethodDef 或 FieldDef 令牌，原版 IL
只接受前者。call_site 是可在原始轨迹定位的调用者与 IL 位置。raw 为非空实调记录摘要，
文件放在 CSV 同目录的 blobs/<raw>。同一声明的多条来源都保留，不重复增加分母。

无事件为 NOT_RUN，含未知为 UNKNOWN，其余为 REVIEW_REQUIRED。前两类非空时退出 3，
全部提交后退出 0 仅表示待人工审查。该工具不解析任意原始记录，不证明调用点、签名映射、
原版路径及结果真实正确，不签发行为通过。审查者须对照 TEST-049、051、054 复核这些事实。
无事件组逐项清点 54,602 个 NOT_RUN，只代表本组未取得候选实调证据。

公开上游试跑

在 x64 MSVC 开发环境将 $install 指向实际 Release 安装根，仅用其 include 和 lib。
--fetch 调用 curl.exe 取指定公开源，原始 URL 和精确摘要见 upstream.py 的 FILES。
可用已有目录离线复跑，不需要网络。下面每个输出目录都独立。

    python -B tests/kernel/inventory/upstream.py --fetch --install $install --out "$dir/online"
    python -B tests/kernel/inventory/upstream.py --cache "$dir/online" --install $install --out "$dir/offline"

四个 dotnet/runtime v10.0.14 原文件位于 https://github.com/dotnet/runtime/tree/v10.0.14/src/tests/JIT
下的 opt/Loops/DownwardsLoopMultiplyExecutedExitingBlock.cs 和 Regression/JitBlue/ 的
Runtime_61908、Runtime_66269、Runtime_88451 各同名源码。保持原文与标记。另取
https://www.nuget.org/packages/xunit.extensibility.core/2.9.3 的 netstandard1.1 xunit.core.dll
作编译引用，未运行 xUnit。直接调用锁定 SDK 的 Roslyn 编译，生产内核无新增依赖。
不将外部源码或 NuGet 包放入 SDK。候选 C11 进程和微软参照进程分别执行同一 Upstream.dll，
逐项新建进程。comparison.json 保存每次结果、拒绝现场与头库摘要。五项均匹配时退出 0，
有差异或拒绝退出 3。单项 UNSUPPORTED 保持失败，不能计为预期成功。

作者试跑的 Upstream.dll 摘要为 90eec1ba4f98461ed15611feef367444c91ccb67825d6c60208f458b551ad007。
微软 .NET 10.0.14 五个方法均返回 100。新内核 Windows x64 Release 安装库分别为
R1 0092666b3ba5d050b838435af908073f38cb9d7baf1f7953629b008fdf5b1276，五项均拒绝。
R2 b22a5dfe5a66cd1ab37458d92ab8c59e8ff5a3f92d45ca3bb0618f1c8b348758，ExitFromNestedLoop
返回 100，另四项在准备阶段拒绝，status=8、stage=8、effects=0、steps=0。两批试跑均退出 3。
此处只比较上游方法的返回值，未验证 JIT 代码生成断言，未覆盖完整上游套件、实际外部应用、
其他目标或后端。不能把这五项映射为任一 BCL 声明通过。
