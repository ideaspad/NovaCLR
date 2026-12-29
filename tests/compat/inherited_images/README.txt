TASK-027 · 跨映像自动布局类

目标与输入
  使用 SDK 10.0.403、C# 14、net10.0 Release 编译 FieldClient、FieldBase 和
  FieldTwin。两个依赖都声明 Models.Root，构造器、Read、Seed 与 Value 的名称
  和签名相同，行为不同。客户端用 extern alias 在一个方法中同时引用两者。
  三份 DLL 由同一个 C11 上下文显式载入。交换两个依赖的加载顺序各跑一次。
  每轮在同一上下文按 Main 中的顺序通过 novaclr_invoke_i32 运行静态入口。
  程序集内的对象和地址只在执行计划与托管堆中传递。

断言
  Chain、External、Hidden 核对基类的只读初值、受保护构造链、this 链、
  各级隐藏字段、调用者和被调用者的读写别名、宽字段及带环引用的 GC 保活。
  Alias 和 Casts 对照两套同名字段、非虚方法、isinst 和 castclass 的类型身份。
  UnnamedBase 的外库基类未出现在调用者 TypeRef 表中，仍保留独立字段前缀。
  BooleanAddress 经局部托管辅助方法跨 GC 原地翻转外部 Boolean 字段两次。
  Interior 经三个托管地址修改两个 Int32 和一个 Int64，中途触发 GC，同时
  验证浮点字段。Recovery 核对空引用以及来自定义映像方法体的除零异常。
  CollectBefore、Store、CollectAfter、Recall 验证普通计划和可访问依赖实例
  的计划共享同一映像堆。先保留对象及其唯一字段引用，再经过独立入口收集。
  输入为 0、1、-1、Int32 两端。Microsoft.NETCore.App 10.0.14 的分层编译
  开关分别取 0 和 1。两份参照均应通过内部断言。原生宿主读取参照生成的表。
  第二组把客户端及依赖库中紧贴窄字段 stfld 的六条转换替换成 nop，让
  完整 I4 进入存储路径。只允许这组等价副本进入微软对照程序。

拒绝与恢复
  十五个隔离副本仅供 NovaCLR 验证。普通写和派生构造器写基类只读字段、
  定义映像内非法写、同名异库错误接收者、错误地址宽度及非公开成员返回 3。
  有符号字段改成同宽无符号字段后无法匹配，返回 4。Int16 字段地址、顺序布局类、错误程序集
  版本或只有另一个同名类型的依赖返回 5。每组五次都检查未覆盖的 Int32
  结果哨兵、诊断原因及原方法。元数据或指令定位失配时停止并保留输入。

边界
  仅覆盖显式加载的无签名应用程序集、直接公有普通类型、同库基类链、
  消费端派生类以及受支持的非虚方法和字段。不能推断任意泛型、虚分派、
  类型转发、程序集间静态字段访问、显式布局、跨库终结器或整个任务通过。
  依赖库的签名限图中受检的原始元素，不把相同 RID 当作跨库命名类型的证据。

复验
  从仓库根运行，下列命令依次为单独微软参照和 C11 差分。--output 需要新目录，
  其中保存编译记录、参照、输入、诊断和实际输出。失败返回非零并保留工作目录。
  python -B tests/compat/inherited_images/verify.py --reference-only
  python -B tests/compat/inherited_images/verify.py --native <priority_plain.exe> --output <new-directory>
  已注册且启用兼容测试时可运行 ctest --test-dir <build> -R "^inherited_image_fields$" -V
  安装与主库构建按 docs/development/DEVELOPMENT.md 执行。另跑 typed_storage
  检查接入失败的原子性，以及继承前缀和字段标识在后续计划中的一致性。
