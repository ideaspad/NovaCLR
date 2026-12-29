TASK-024、025、029 · 已加载映像中的普通类虚槽

复验
  在仓库根目录使用 .NET SDK 10.0.403、Microsoft.NETCore.App 10.0.14、Python 3.11+
  和启用 NOVACLR_COMPAT_TESTS 的 Release 构建。下列命令分别只跑独立参照、使用
  现有 C11 宿主对照和运行单项 CTest。--output 指向新的目录，可保留 DLL、参照表、
  每次执行的输出和错误流。无此选项时仅在失败时保留。

  python -B tests/compat/virtual_images/verify.py --reference-only
  python -B tests/compat/virtual_images/verify.py --native <priority_plain.exe> --output <new-folder>
  ctest --test-dir <build> -R "^imported_virtual_slots$" --output-on-failure -V

正常输入
  SlotBase 与 SlotTwin 都定义 Remote.Kernel，两者实例字段、Score(Int32)、
  Score(Int64)、Relay 和 Probe 同名，计算逻辑不同。SlotClient 使用 extern alias
  同时访问两库。程序集内的 Main 在 .NET 10 下检查模块身份、MethodDef 行号和
  GetBaseDefinition，再打开、关闭分层编译各执行一次静态入口。输入固定为 0、1、
  -1 和 Int32 两端。C11 宿主按原顺序调用同一份 DLL 的 i32(i32) 入口，分两次
  运行交换依赖加载顺序。再只加载 SlotBase，独立执行不需 SlotTwin 的子集。

  Original、External、Override、Sealed 检查原始方法、库内覆盖、本地覆盖、
  封闭覆盖和基类字段读写，Int32 和 Int64 重载分别选槽。
  Nested、NewNested 使用库中方法到调用者覆盖再返回库的嵌套调用。直接 base
  调用不进入虚分派。NewSlot 在库中引入同名新槽，后代只覆盖该槽。
  EqualRid 在调用者引入同名新槽。LocalShadow.Score(Int32) 与两个外库
  Remote.Kernel.Score(Int32) 的 MethodDef 行号相同。LocalSplit 的进一步
  覆盖只改变本地槽，不能把 Hot 继承的旧槽替换掉。
  Alias、AliasNested 在一次调用中同时区分两个库各自的原始方法和覆盖。
  Abstract、AbstractNested 分别在调用者和定义映像中通过抽象声明调用。
  TaskBase 的两个实现分别定义在调用者和依赖映像中。删除本地覆盖对原槽
  的实现后，调用计划必须在执行任何用户 IL 前拒绝缺失的具体方法体。
  把 callvirt 改成对抽象定义的直接 call 也必须返回状态 3。
  Varying 在一个静态调用点按输入使用五种接收者。Save 在同一上下文连续
  五次保存对象，Restore 触发收集后调用最后保存的对象。Null 检查空引用。

受控拒绝
  Mutations.cs 仅在微软参照进程中读取完整 DLL，由反射与 MetadataReader 找到
  所需方法及原始 IL。核对行宽、唯一方法体和目标身份再修改副本。副本仅提交
  给 NovaCLR。修改根方法或中间方法的 Final、缩小覆盖可见性、制造重名
  同签名候选，以及替换调用目标到同名异库、另一重载、错误派生类，均要求
  状态 3。原始签名换成 UInt32 后无法匹配，要求状态 4。删除根方法的 NewSlot
  或仅加载另一个同名类型所在的库要求状态 5。每组五次检查原方法、IL 位置、
  具体原因和未被写入的结果槽。库内 Probe 误用 Hot.Score 时须指向 SlotBase。

范围
  普通类的直接引用和库内继承链，限能通过既有映像绑定与实例校验的类及
  无作用域相关类型令牌的原始元素签名。跨库 MethodImpl、接口、泛型、类型
  转发和委托地址不在本组证明之内。不能据此判定全部任务或发布验收通过。
