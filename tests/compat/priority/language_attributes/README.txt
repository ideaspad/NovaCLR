TASK-050、051 · 语言特性实例及 MethodImplAttribute 字段

从仓库根目录运行。$p 为同版 MSVC x64 Release 的 tests/compat/priority
二进制目录，$run 指向新建证据目录。需要 SDK 10.0.403 和运行时 10.0.14。

    python -B tests/compat/priority/language_attributes/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output $run

省略 --output 时在临时目录执行。这是独立步骤，不在 CTest 默认集合中。
工具通过 System.Reflection.Metadata 生成一个 Fields.dll。微软参照只运行
正确的实例读写方法。五个输入包括 Int32 两端，结果应逐位保留。两个
NovaCLR 宿主按相同顺序执行，追踪宿主额外核对每次 newobj、stfld、ldfld
的操作数和 IL 偏移，共 15 条记录。

拒绝组单独运行。NullableContextAttribute.Flag 写入、错误接收者、错误
静态访问、取址及带 volatile. 前缀的写入应在验证阶段以状态 3 拒绝。
同宽异枚举、错误程序集版本、把枚举换成 I4、字段名大小写变化及尾随
签名字节应以状态 5 拒绝。逐输入检查方法、IL 位置、状态和未改动输出，
拒绝组宿主退出 1、执行轨迹为空。取址与前缀仍在当前支持范围之外。
拒绝组和正确方法分别启动宿主进程。脚本整体成功退出 0。

同批主组 ../Language23.cs 另测 C# 14 扩展属性与编译器特性的组合，
包括 MethodImplAttribute 三种构造、枚举读写与引用别名、空接收者、
CompilationRelaxationsAttribute、FixedBufferAttribute、可空性标记及
程序集元数据的构造和属性读取。按 ../README.txt 复跑主组。支持范围限于
显式构造的受支持特性实例，未证明自定义特性全量反射、所有 IL 前缀、
任意字段写入或这些特性所描述的 JIT 优化效果。
