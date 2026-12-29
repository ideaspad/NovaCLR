TASK-026 第一阶段 · 共享 IR 类型校验

依据为 BR-026、TEST-026 和 DESIGN-013 第 6、7 节。起始的 program.cpp
以栈高度验证全 i32 路径，不能区分同深度的 i32、对象和托管地址。这里
只给现有解码、分块和工作队列提供编译期状态操作，不解释 IL 或执行调用。

接口边界

    src/ir/stack_types.h 复用 metadata::ElementType 与 ir::Error。绑定层提供
    已闭合的签名、模块身份和该模块中的完整类型身份。两个编号均须非零，
    不能只给未解析的 Token。含引用的值类型另带已验证的根布局编号。
    参数按求值顺序排列，实例接收者由绑定方显式放在参数首位。

    入口建立 State，沿控制流复制。每步传入当前指令原始 IL 偏移，合流
    用目标偏移。merge 返回 true 时应重新入队。所有输入状态来自同一入口
    的副本。异常直接向上传播，调用方在首错处停止构建，不发布部分 IR。
    栈、参数和局部均使用验证槽；后端自行映射物理寄存器和目标指针宽度。

    求值时小整数归一到 I4，I8/U8 归一到 I8，R4/R8 归一到 F，native int
    单独处理。取址不归一，托管地址以存储元素类型、精确身份和读写权限
    校验。局部地址不得返回或写入堆。当前切片只承认已验证且不把托管地址
    持久化的被调方。若调用接收当前帧地址，返回的地址也按当前帧处理。
    合流前使用 I4、I8、R8 和 NativeInt 表示对应求值种类，R8 代表 F，
    不决定浮点执行精度。绑定层必须标记 byref_like 值类型；未能证明其
    内部地址均不逃逸时，本阶段拒绝该类型。尚不推导引用类型层次，也
    不支持任意指针、泛型替换和地址内再存地址。

    合流要求栈高一致，null 与特定引用合流为该引用。值类型身份和布局须
    一致。托管地址取更短的生命周期和更严格的权限。局部初始化状态取交集，
    未初始化局部不可读也不可取址。声明含 GC 根的物理槽在首次暴露给 GC
    前必须清零，与允许读取的验证状态分离。根分类只描述槽语义，不持有对象。
    不把本项合成单测作为真实程序集、托管帧或 GC 根枚举已贯通的证据。

复验方法

    仓库根的 x64 Developer PowerShell 中运行。只编译无参 C++17 测试，
    不需要链接库。任一命令报错即停止，保留失败行和输出目录。

    $repo = (Get-Location).Path
    $out = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("nclr-stack-" + [guid]::NewGuid()))
    $source = "$repo/tests/compat/stack_types/stack_types_test.cpp"
    $flags = '/W4','/WX','/utf-8','/EHsc','/std:c++17','/permissive-',"/I$repo/src"
    Push-Location $out
    cl @flags /Od /MDd /RTC1 $source /Fe:debug.exe
    .\debug.exe
    cl @flags /O2 /MD /DNDEBUG $source /Fe:release.exe
    .\release.exe
    Pop-Location

    合成类型与手算的控制流期望由 stack_types_test.cpp 固定，不依赖实际
    程序集或 CLR。模块 11、12 和类型 21、22、23 为测试编号。验证相同
    类型从两条边合流、跨模块同号拒绝、根布局不同拒绝和初始化交集。
    检查局部地址经参数、局部、合流和调用返回后仍不能逃逸，以及只读
    地址的写入拒绝。每个拒绝用例在调用前复制状态，捕获 ir::Error 并
    验证原方法 Token、IL 偏移、状态、诊断与栈和变量逐槽不变。

    生成 IR 的调用方须在 ret 处调用 check_return 后终止该块。首次到达
    某块用输入状态的副本初始化入口，在已发现的入口上执行 merge。验证
    失败丢弃该方法的暂存计划，沿用现有调用方的预算和错误提交约定。

    2026-12-18 作者自检，Windows x64、MSVC 19.44、3b234c8 加工作区
    未提交源码。上述两种配置均退出 0，并输出
    TASK-026 typed stack, joins, calls, roots and managed addresses OK
    基础文档检查通过。未进行独立接手、WebAssembly 或执行后端联验。
