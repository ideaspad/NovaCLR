TASK-024 中性资源集与缺件回调

在仓库根目录用 .NET 10 SDK 和 x64 运行时 10.0.14 执行以下命令。
第二条使用开启 NOVACLR_COMPAT_TESTS 的根工程生成的普通 C11 宿主。
两条命令都可追加 --output 和尚不存在的目录，以保留程序集、微软参考输出、
expected.tsv 及原生结果。

python -B tests/compat/resource_sets/check.py --reference-only
python -B tests/compat/resource_sets/check.py --native <priority_plain.exe>
ctest --test-dir <build> --output-on-failure --no-tests=error -R "^load_context_resource_sets$"

程序集与输入

复用同级 loaded_resources 的 Catalog 工程、生成器、编译选项和五个整数输入。
Catalog.dll 仅作为嵌入资源存放于 ResourceSets.dll。测试先在独立微软进程
取得 25 个方法的输出，核对版本、方法名、结果及行数，再将相同调用方 DLL
与微软进程输出的 25 行表交给 priority_plain。每行依次包含 0、1、-1、
Int32.MinValue、Int32.MaxValue 的结果，共 125 次调用。

每次调用新建 ResourceManager("Labels", Assembly.GetExecutingAssembly())。
AppDomain.ResourceResolve 必须收到当前域、入口程序集与 Labels.resources。
处理器提供资源时，从入口内嵌流将 Catalog 装入默认上下文。查询方法只捕获
MissingManifestResourceException，在 finally 中取消订阅。

判定方法

Pathij 的第一位 i 选择处理器，第二位 j 选择操作。前四列为
GetResourceSet(InvariantCulture, createIfNotExists, tryParents)，0 表示 false，
1 表示 true。最后一列调用 GetString("Title")。

 i   处理器行为          j=0     j=1     j=2     j=3     j=4
                         0,0     0,1     1,0     1,1     字符串
 0   始终拒绝             200     299     200     299     199
 1   仅首次提供           200     299     115     115     115
 2   仅第二次提供         200     200     215     215     199
 3   始终提供             200     200     115     115     115
 4   返回请求者自身       200     299     200     299     199

表内数值为通知次数乘 100 加结果标记。无资源集记 0，标题长度记 15，
捕获缺件异常记 99。每个输入与该值异或。Path21 和 Path22 都会收到两次
通知。前者不创建资源集并返回 null，后者在第二次取得标题。Path04 对同一
缺件只通知一次。每轮通知最多接受一个程序集，返回请求者本身不会递归通知。

此组只测未命中的初次查询。缓存命中、ReleaseAllResources、重新探测、嵌套
异常筛选和 GC 保活另见同级 loaded_resources 的 ResourceResolve.cs 及
load_context_resource_lifetime。此处不验证卫星程序集、文件系统探测或其他文化。
