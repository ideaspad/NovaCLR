TASK-024 与 TASK-025　共享程序集签名中的加载上下文

每次运行在临时目录用 .NET 10 和 C# 14 编译 Data、Provider、Consumer 三个程序集。
Provider 和 Consumer 从两个可卸载上下文引用同一份 Data.dll。两组输入均共享
Provider。第一组分别加载 Data，第二组再显式共享 Data。程序集标识、MVID、
TypeDef 行号和磁盘字节都相同，只有实际加载的类型实例可能不同。

独立 .NET 参照从 Consumer 的真实 IL 读取 MemberRef，先按两个加载上下文中
反射取得的形参和返回类型比较方法身份，再逐项调用 Module.ResolveMethod 核实
实际选择或 MissingMethodException。对照重载、嵌套类型、矩形数组、泛型实参、
byref、托管函数指针和只出现在返回位置的类型。测试不创建或调用任何函数指针。
重载中只含 Int32 的调用在两组都应解析。若 Data 分别加载，其余六处均须拒绝。
若共享 Data，七处签名均应匹配。另有两个以 TypeSpec 为父项的 MemberRef，
分别指向消费方 Local<int> 和提供方 Remote<Family.Tag>。两者均应定位开放
方法定义，签名都含 !0。后者的实参来自消费方的 Data，不隐式替换为提供方的
同名类型。两组共 18 条参照，其中六条为 MissingMethodException。

修改前的失败输入是 Local<int>.Echo(int)。其 TypeSpec 中的泛型定义使用本地
TypeDef，按外部 TypeRef 查找会报 5。选择目标模块时只按外部类型引用跨模块，
明确属于本地的定义沿用调用者视图。随后统一通过方法身份查询核验完整签名。

NovaCLR 先在提供方加载 Provider 和 Data，消费方通过 Share 显式借用程序集。
对每条 MemberRef 调用 LoadContext::describe_member，核对唯一匹配的 MethodDef
和声明类型，或核对拒绝码 4。提供方卸载、重新加载同一份 Provider 与 Data 后
分别重做查询，确认借用者仍使用原闭包，新代不能通过同名、同 MVID 取代旧代。
三次共 54 项身份查询，按每轮 12 项成功及 6 项拒绝核验。
消费方释放后旧句柄失效，之前返回的声明副本仍可读。查询不授予执行资格，
不运行托管代码。这里核对显式卸载请求与定义身份，不证明 GC 已经回收程序集。

TASK-024 发布前的共享来源失效

内部加载器只在整个依赖闭包检查成功后一次发布。先按 Consumer 的 AssemblyRef
行序，向第一个提供方借用 Data 或 Provider。第二个解析回调在返回前撤销首次
借用，分别验证四种时序。

1. 卸载首个提供方，第二项以 Supply 返回真实字节。
2. 卸载首个提供方，第二项由另一个活动上下文 Share。
3. 卸载首个提供方并重载相同字节，第二项仍由另一上下文 Share。
4. 直接销毁首个提供方，第二项仍由另一上下文 Share。

四次都应返回状态 2，错误位置为首个请求的 AssemblyRef 名称列。对失败代
调用 unload 不应产生通知。每次随后在同一消费方重试，两个提供方都保持活动
到发布完成，核对两个定义均来自相应来源。两方都卸载后再查，已发布的定义仍
与原句柄相同。消费方最终卸载恰好通知一次。此处只验证 NovaCLR 的发布契约。
原生程序先输出 PASS pending grants 记录，驱动检查此行后再对比 18 行 CLR
参照。旧版原生程序缺少该记录，须重新编译后配合当前驱动复验。

在仓库根使用已按开发指南启用 NOVACLR_COMPAT_TESTS 的构建目录。

    cmake --build "$b" --target member_scopes_test
    ctest --test-dir "$b" -R "^load_context_member_scopes$" --no-tests=error --output-on-failure

也可把独立链接的可执行文件传给同一驱动。

    python -B tests/compat/member_scopes/verify.py --native "$exe"

2026-12-26 作者自检。Windows x64、MSVC 19.44、.NET SDK 10.0.403。
分别重新编译加载器及其依赖，Release 与 Debug 各 18 条参照均一致。原失败
DLL 未改动，重新链接后复跑也匹配。运行时打印输入摘要，跨批次重建可能改变
MVID，必须在同一批输入上分别生成参照和查询。只验证内部只读查询，不计为
公开宿主方法执行、泛型约束验证或其他平台结果。

2026-12-26 发布时序修正后作者自检。Windows x64、MSVC 19.44 Release。
将新增原生用例链接修正前的库，第二次回调卸载来源后仍发布候选代，
返回进程退出码 1，记录为 published a grant retired by a later resolver。
单独重编 load_context.cpp，用同一测试对象、静态库和原 DLL 重新链接执行，
四次拒绝与重试通过。再用上面的 Python 驱动和 SDK 10.0.403 重建输入，
核对 PASS pending grants 以及 18 条独立参照，退出 0。该次增量验证没有跑
Debug 或完整联合构建。旧快照的 Debug 记录不覆盖本次修正。
