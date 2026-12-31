TASK-079 区域、线程与异常消息对照

在 Windows x64 的 MSVC 开发环境使用 PowerShell 7。PATH 中应有 Python 3.11 以上、
cl.exe 以及 .NET SDK 10.0.403 的 dotnet.exe。使用 Microsoft.NETCore.App 和
Microsoft.NETCore.App.Ref 10.0.14，C# 14。不要修改系统区域和启动配置。

从仓库根执行。$debug 和 $release 为同一候选的两个独立安装前缀。
输出目录必须不存在。

    $dest = Join-Path $env:TEMP ([Guid]::NewGuid().ToString())
    python -B tests/kernel/culture_cases/run.py $dest --debug $debug --release $release
    python -B tests/kernel/culture_cases/test_observer.py "$dest/reference"

省略两个安装参数时只生成微软参照。双安装复跑用 coverage/csharp 的纯 C11
宿主及三份固定实现程序集。只把用户映像、入口和输入传给宿主。任一标量对照
或正例不匹配、调用拒绝、两安装配置不一致都返回非零。出现拒绝仍保留全部
原始观测。test_observer.py 检查参照记录的读回、缺件和错误路径，不执行产品。

default 进程不设置 CurrentCulture 或 CurrentUICulture。按实际名称逐个记录
UTF-16 码元、五级父区域长度、只读标记、显式创建与缓存取得的文化对象差异，
以及 Array.Fill 成功与两种坏范围。异常时验证 HResult、参数名、过滤器、
处理器、finally 和数组未改。公开标量接口只比较 FailMessage 返回的长度。
完整文本仅由微软进程逐码元记录，不能把长度相同计作全文验证。

explicit 进程用普通托管赋值、拒绝 null、同一异常反复格式化、线程启动与
抑制 ExecutionContext 流动对照。所有显式设置均在测试进程内恢复。子线程
赋值不改变父线程指向的对象。子线程改动共享的可变 NumberFormat 会反映到
父线程。转移位按 ThreadCases.cs 解释。线程依赖 System.Threading.Thread 和
System.Threading，固定三实现不含这两份转发程序集。依赖缺失仍保留为拒绝。

微软另外执行 data、ui、both、script 四条进程内文化差分。测试用生成器构造
真实中性资源和 zh、zh-Hans、fr 卫星，逐键检查回退、释放后重取、同进程
切换后新旧异常的资源来源，并记录加载的卫星身份。用户资源程序集仅供微软
参照，不计入 NovaCLR 通过。两种直接构造异常的文本相同也不能证明原生资源
来源。

reference/reference.json 汇集微软原始行和独立预期。各优化目录中的 *.out
保留码元和路径，images.json 记录输入摘要。default、explicit 分目录记录
各安装配置的 build.json、*.in、*.tsv 和 observations.jsonl。summary.json
分别列 markers 对照和 probes 测项，clean_refusals 是准备阶段零步、零效果、
健康可继续的拒绝。各组和各优化、配置单独核对，不叠加到其他验收集。
