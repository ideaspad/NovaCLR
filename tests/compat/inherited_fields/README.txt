TASK-027  自动布局类的继承字段和构造器链

从源码根目录执行。需要 Python 3、.NET SDK 10、Microsoft.NETCore.App 10.0.14，
以及启用 NOVACLR_COMPAT_TESTS 后产生的 priority_plain 宿主。

python -B tests/compat/inherited_fields/verify.py --reference-only
python -B tests/compat/inherited_fields/verify.py --native <priority_plain.exe> --output <新目录>
ctest --test-dir <build> --no-tests=error --output-on-failure -R "^inherited_value_fields$"

--output 为可选参数。指定时保留每次运行的 DLL、两次微软输出、输入表和原生
输出。省略时使用独立临时目录，成功后清理，失败时报告保留位置。记录输出的
DLL 哈希和对应宿主版本。原生执行只使用公开的标量入口。

Root、Branch、Leaf 在同一模块依次派生。各层均定义 Code、Count、Flag 和 Link，
有符号字节、无符号字节、UInt16、Char 和 UInt32 分别与布尔和对象字段共存。
声明上的 FieldDef 决定存储宽度和所属层次。通过父类变量读写子类实例时，
同名字段不能相互覆盖，既有引用槽和基类布局前缀仍须保留。

六个入口分别使用 0、1、-1、Int32.MinValue、Int32.MaxValue，每个入口都以输入
异或 15 为成功条件。微软进程分别开启和关闭分层编译并核对固定断言。

* ConstructorChain 经 this 和 base 调用四个构造函数，ref 与 out 参数继续传递，
  各层保存不同时刻的标记，最外层再复制基类只读字段并更新本层计数。
* HiddenFields 将同一对象分别作为 Root、Branch 传给静态方法，改写窄字段，
  收集后从三个不同声明类型读取整数、标记和关联对象。
* ShallowCopy 从父类方法创建 MemberwiseClone，检查实际派生类型、初始值和
  对象引用共享。改写副本、清空一处引用并收集后，原对象字段仍保持原值。
* ShortWrite 改写子类的 Int16 字段，确认父类只读 Int16 和相邻字段不受影响。
* AssociatedRoots 只清空中间层 Link，把父类 Flag 的地址交给另一个方法。
  两次收集期间，首尾两层的目标存活，中间层目标已回收。地址所属帧退出后，
  再收集释放剩余目标。弱引用通过不可内联方法创建，避免分层编译临时值延长
  被观察对象的寿命。
* NullFields 分别检查父层读和子层写的空接收者异常，再构造合法实例继续调用。

原版主组和 raw 副本各有 30 次调用。raw 将十二处紧接窄字段写入的 conv.i1、
conv.i2、conv.u1 或 conv.u2 换成 nop，以完整 I4 验证存储处的截断及符号扩展。
两个版本都独立对照 .NET。Release 指令序列、字段对应关系不符时停止。

另有三个仅供 NovaCLR 的拒绝副本。outside 将普通方法的可写字段改为父类
只读字段。derived 将子类构造器内对自身字段的写入改为父类只读字段。
receiver 让声明为 Root 的参数直接写 Branch 的同名字段，即使传入实例实际
是 Leaf，也应在验证期拒绝。三组共十五次，逐项检查状态 3、拒绝原因和
Int32.MinValue 结果哨兵，不计入兼容通过。

范围限同模块、非泛型、自动布局引用类的按值访问和已有布尔字段借用。
未开放其余窄字段取址、静态字段、显式布局类和跨模块继承。
