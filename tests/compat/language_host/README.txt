TASK-014   C# 14 DLL 的公开 C11 宿主覆盖矩阵

设计和边界

只接收仓库自建的可信输入。../csharp14/verify.py 负责独立参照，产物为
CSharp14.dll、reference.json 和无表头的 cases.tsv。每行是方法名、Tab 和
十进制 i32 期望值。先核对同一 DLL 的 SHA-256、方法定义和参照结果。
宿主只接收 DLL 和方法名，不读取参照值或已知拒绝表。它链接 novaclr，
只包含公开 C 头，创建一个上下文，加载后释放输入，对每个方法按
Language14、原名、i32() 解析并调用。遇错在下一次运行库调用前保存诊断，
核对普通输出哨兵。不替换执行主体，不尝试运行 SDK 文件式应用。

verify.py 先核对用例清单，再逐项比较宿主返回值、首错阶段、状态和诊断。
当前可执行项必须继续返回参照值。已知拒绝只有在与人工核定的基线一致时
才可保留，也可改进为正确返回。错误结果、清单缺失或重复、异常退出、
输出被失败污染、诊断缺失或拒绝原因改变均失败。新增通过项在评审后从
拒绝基线升为必过项。不得以自动采集的输出覆盖基线。

baseline.tsv 每行第一列为方法名。其后为 pass 或原始 IL 位置、原因。
仅允许 invoke 阶段返回 5，诊断中的模块、类型、方法、位置、原因须一致。
Token 逐次对照该 DLL 的 reference.json，允许跨构建重排。数组初始化、
异常区或编译器常量折叠等降级路径应结合独立参照解读。只有返回值正确
的入口计入执行覆盖，不能据此推断所有语言形式或全部 BCL 均受支持。

复验

在仓库根的 x64 Developer PowerShell 中运行。需要 .NET 10 SDK 和
Python 3.11 以上，具体参照依赖见 ../csharp14/README.txt。

cmake -S . -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
cmake --build <build> --target language_host
ctest --test-dir <build> -R '^csharp14_' -V

也可单独运行

python -B tests/compat/language_host/verify.py <host.exe> <new-out>

--reference <已有参照目录> 可复用本机可信参照。--strict 或 CMake 选项
NOVACLR_CSHARP14_STRICT=ON 要求所有入口都由 NovaCLR 执行正确。
新 CMake 构建默认开启严格模式。baseline.tsv 的 17 项均为 pass，任何拒绝均失败。
strict-before-typed.json 和 baseline-before-typed.tsv 保留引入带类型计划前的结果。
strict.json 为最新复验。还须运行 ../language_variants 的跨配置测试。
这些入口覆盖列出的语言形式，无法证明历史语言特性和完整框架支持。

每次 CTest 在 tests/compat/language_host/runs 下新建唯一输出目录，
位于构建树内，测试打印实际路径。host.tsv 保存逐行原始记录，matrix.tsv
并列参照值、执行阶段、状态、实测值、分类和首错。summary.json 保存计数、
执行主体、后端、Git 基线及实际二进制和参照文件摘要。源码未提交时不能
只靠 HEAD 复现。严格模式有拒绝或回归时退出 1，保留本次失败记录。
python -B tests/compat/language_host/test_matrix.py 只验证判定逻辑。
