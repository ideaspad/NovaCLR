TASK-024 · 跨程序集静态调用的继承查找

如何保留派生类型上的 MemberRef

C# 编译器通常会把继承调用写成直接引用基类声明。这里用 C# 14 编译两份同名、
同版本的 InheritedTarget。Caller 只引用 Contract，确保 MemberRefParent
指向派生类型。Oracle 在独立 .NET 10 进程内用流装入 Target 和 Caller。
Target 提供实际继承层次。原生测试读取相同字节。Caller 目录中复制的
InheritedTarget.dll 是编译契约，不得用它替换 Target 目录的运行实现。
所有映像来自本目录源文件，复用 linked/Directory.Build.props，不改写 PE。

Oracle 按调用方 IL 读取 call 操作数，解开 MethodSpec 后核对 MemberRef
原始起点。Module.ResolveMethod 给出实际声明，委托执行给出值或异常类别。
每个入口使用 17、-3、0、Int32.MinValue、Int32.MaxValue 五个输入。
expected.txt 和 foreign.txt 来自同一次运行，不能与其他构建的 DLL 混用。

直接引用与泛型调用方

· Derived 通过 Middle 继承 Base。Step(Int64) 不能遮住签名匹配的 Step(Int32)，
  Shadow 则必须命中更近的同签名声明。Derived 和 Closed<Int32> 分别调用
  普通静态方法及 Echo<Int32>。Control 直接调用 Derived 自己的 Local，用于
  在先前解析失败后重新确认跨程序集调用正常。
· Projected<UInt32,Int32> 经过 Swap<Int32,UInt32> 继承 ProjectBase<Int32>。
  Fixed 直接继承同一闭合类型。Through 在一个包装器中分别进入 Inner<Int32>
  和 Inner<UInt32>，两种实例都调用 Closed<T>.Step 和 Fixed.Project。
· HiddenStart 和 HiddenMember 分别验证起始类型不可见、实际声明方法不可见。
  微软执行两者都抛出 MethodAccessException。Missing 抛出 MissingMethodException。
  内部元数据查询能描述已定位的开放声明，调用权限另行判定。
· 该组含 11 个直接引用和一个组合入口，共 60 次调用。公开 i32 ABI 应有
  45 次成功，另 15 次拒绝。内部 i32 路径不执行实际声明类含泛型参数或
  方法实参含 UInt32 的情况，按自身边界验收 30 次成功和 30 次拒绝。

跨 PE 的基类

Caller.dll 中 Entry.ForeignBase 的查找起点是 InheritedTarget 中的 Sample.Foreign，
实际方法在 Outside 中的 Sample.OutsideBase。Neighbor 也提供同名类型和同签名
方法，返回值不同。NeighborControl 直接引用该方法，保证 Neighbor 在依赖闭包内。
InheritedTarget 的 Base.Step、Outside 与 Neighbor 的 OutsideBase.OtherStep 具有
相同的类型和方法行号，三份映像的 MVID 不同。内部查询同时比较实际模块的
MVID、类型行号和方法令牌。

· 缺 Outside 时即使已提供 Neighbor，CLR 仍抛出 FileNotFoundException。
  追加 Outside 后原委托调用成功。内部加载是事务，缺件时应拒绝装入，再在
  同一上下文以完整集合重试。公开 ABI 先解析包装器，调用失败后显式补载
  Outside，复用原方法句柄重试。
· Wrong 与 Outside 具有相同程序集身份，只把目标参数改成 Int64。CLR 抛出
  MissingMethodException。NovaCLR 不得转用 Neighbor 的同名方法。失败后仍能
  调用 Control，下一次用正确的 Outside 新建上下文可以恢复。
· InheritedRead 从 StaticChild 查找 StaticBase.Read。显式初始化基类写入 13，
  派生类的初始化器则会溢出。CLR 单独触发派生类异常后，继承调用仍能读到 13。
  内部路径打开 ExplicitI32，必须只初始化实际声明类。公开 ABI 对这一外部静态
  初始化路径仍应拒绝。
· 复跑补载、错误重载、新上下文恢复三个场景。每个场景执行 ForeignBase 和
  NeighborControl。正确映像再执行 InheritedRead，错误映像再执行 Control。
  每个原生入口共 45 次结果比对，另行核对缺件。内部应有 40 次成功和 5 次
  拒绝，公开 ABI 应有 30 次成功和 15 次拒绝。失败不改写输出哨兵。公开 ABI
  和内部加载器的失败时点与状态码分别验收。本组只覆盖跨 PE 非泛型类间的
  普通静态方法引用。

独立复验

从仓库根进入 x64 Developer PowerShell，用以下命令复跑内部加载器。

    $out = Join-Path $env:TEMP ("nova-inherited-" + [guid]::NewGuid().ToString("N"))
    $env:DOTNET_PROCESSOR_COUNT = "1"
    cmake -S tests/compat/loading -B $out -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl
    cmake --build $out --target load_context_inherited --parallel 1
    ctest --test-dir $out -j 1 -R "^load_context_inherited(_foreign)?(_abi)?$" --no-tests=error -V --output-on-failure

公开 ABI 需要仓库根工程。另选空目录，配置并运行同一个目标。

    $out = Join-Path $env:TEMP ("nova-inherited-abi-" + [guid]::NewGuid().ToString("N"))
    cmake -S . -B $out -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DNOVACLR_COMPAT_TESTS=ON
    cmake --build $out --target load_context_inherited --parallel 1
    ctest --test-dir $out -j 1 -R "^load_context_inherited(_foreign)?(_abi)?$" --no-tests=error -V --output-on-failure

两种配置均由 CTest 自动运行 loading_inherited_oracle。独立加载器工程共三项，
根工程共五项，含 load_context_inherited_abi 与 load_context_inherited_foreign_abi。
跨程序集泛型基类的另两条继承边由 generics/README.txt 单独说明和复验。
