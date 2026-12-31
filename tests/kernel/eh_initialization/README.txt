R5 异常与类型初始化联合回归

适用 TASK-077、TASK-078 与 TASK-079。Windows x64、MSVC 开发环境、PowerShell 7.2 以上、
.NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14。脚本从当前源码编译内部测试驱动，
必须指定由同一版源码构建的已安装静态库。入口从仓库根目录执行，先按 docs/tasks/077-r5-closure.md 创建 $work 下的两份安装包。
输出子目录须未使用。

    $dn = (Get-Command dotnet.exe -CommandType Application).Source
    foreach ($mode in 'Debug','Release') {
        & ./tests/kernel/eh_initialization/verify.ps1 -Prefix "$work/sdk-$mode" -Configuration $mode -Dotnet $dn -OutDir "$work/eh-init-$mode"
    }

每种原生配置均编译 /optimize+ 和 /optimize- 两个版本。微软进程和内核读取同一 Cases.dll。
微软进程固定 .NET 10.0.14。脚本按 38 条有序参考记录核对，保留冷、热访问和失败后的后续调用，
禁止排序或去重。参考摘要使用 UTF-8，每行后写 LF，改输入时需重新审阅托管输出与各条 EH 计数。
两份 DLL 的原始 IL 位置和步数可以不同，行为与效果次序保持一致。

每版 DLL 先用仅依赖安装头库的 C11 宿主顺序执行 38 次，再分别进行常规、压力回收和两种装载
顺序的四轮内部执行。每轮共享该轮的类型与静态状态。C11 运行一次，不按内部模式重复计数。
异常对象及原因链由托管逻辑和内部驱动共同核验。C11 独立验证写入前后状态、托管异常状态码、
最初的 throw 位置、预算和继续调用资格。两个 Escape 都须抛出并在下一次 CheckEscaped 观察写入。

    FailedFilter     过滤器触发初始化失败，其 finally 的 ref 写入在下一过滤器及源帧清理中可见。
    CachedRethrow    含嵌套 catch 的重抛保持异常对象与缓存，外层筛选早于内层 finally。
    InInitializer    初始化器内部筛选重入当前类型，保留部分状态并捕获另一类型的初始化异常。
    Replacement      展开时新的初始化错误替换已选中的异常，按新异常的类型重新筛选。
    LocalAlias       过滤器写入和挂起帧使用同一局部别名，筛选失败仍可观察已发生的写入。
    Nested           两层过滤器中的异常与已有清理动作独立。内层拒绝不得取代外部异常。
    InCleanup        正常留存返回值的 finally 可出现异常，检验是否保留或取消旧续点。
    DoubleRethrow    内层重抛被捕获以后，外层 throw 仍重抛外层实例。
    Escape           过滤器初始化失败后重抛原对象，检查原指令、异常类型和后续静态读取。
    ReadAttempts     每个闭合 Broken<T> 只初始化一次，热访问不能重做其构造器或清理。

    RefOrder         默认 ref 字段实际为空，正数把它改绑到值为 7 的数组元素。
                     WriteOnce 通过另一个 ref 参数写静态字段。正常路径依次写 1、12、123，
                     数组值变为 10，返回 12310。空地址分支先写 1 与 14，显式抛出，
                     finally 写 143，catch 写 1435，数组值仍为 7，返回 143507。
                     如果错误地略过空地址分支，实际解引用即使抛出同类异常也会缺少数字 4。

正序内部驱动对七次冷访问和两次 RefOrder 分别另建独立类型状态，逐个尝试严格非空预算前缀与恰好足够的额度。
内部轨迹只用于检查相同执行的前缀一致性，功能结果仍来自独立微软参考。严格前缀检查每步的
实际方法、槽 PC、原始 IL 偏移及过滤器、清理、处理器、显式回收累计数。额度用尽不能进入
托管 catch，也不能发布返回值或托管异常。已产生效果的域须保留首错，再次调用零步拒绝。
RefOrder 另在每条原始指令边界核对经 ref 改写的静态值和堆、静态写入标志。
blocked 行统计该入口已实际观察到非零写入后，因额度耗尽停止且再调用零步拒绝的前缀数。
该数包含在严格非空前缀内。逆序执行不重复预算试验。

成功时每个优化版本有 4 行 matched。核对 inputs.csv、expected+/cases.csv、expected-/cases.csv、
microsoft.stdout、public.tsv 和各轮 stdout、stderr。若失败，按记录查第一条实际差异并保留整个
独立目录。此测试覆盖用户 DLL 的联合语义，不代替默认配置的 TEST-071 或其他平台的实物验证。
