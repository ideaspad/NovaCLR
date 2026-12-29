TASK-039  动态整数集合内部组件差分

设计
  原 tests/collections 对应 BM-302，绑定固定容量 List<int> 与
  Dictionary<int,int> 的构造、Add 和取值。该执行器的 Access 仅在其
  源文件内部可见，且离线回放固定源码哈希。本轮保留旧路径，新增
  src/vm/collections/runtime/containers.h，供 VM 在已确认类型后调用。
  复用现有 GC 的整数数组、强句柄和回收，不另写字节码执行器。
  本组件没有托管调用绑定，不改变原 Site 语义或公开 ABI。

  动态 List 维护连续槽，Dictionary 用桶和带链接的条目处理碰撞，
  删除槽按后进先出复用。默认 int 哈希和相等比较。扩容先完成新数组
  的填充再替换旧根。枚举器保留集合身份、版本、位置和已返回的值。
  各操作分别核对是否导致正在使用的枚举器失效。集合由 VM 独占使用，
  堆必须比集合长寿，枚举器只在所属集合存活期间使用。

  微软 .NET 10 与 C++ 组件分别执行同一份操作序列。逐步核对返回值、
  异常类型及参数名、数量、容量、枚举结果与顺序。失败后继续核对
  剩余状态。原生进程每次分配前和每步结束后强制回收。

已实现的调用
  IntList 支持显式容量构造、Add、Insert、读写索引、IndexOf、Remove、
  RemoveAt、RemoveRange、Reverse、Clear、EnsureCapacity、Capacity、
  TrimExcess 和枚举。索引与计数同时无效时先报 index，之后才是 count，
  最后检查区间是否超过集合。空范围 RemoveRange 不改变枚举版本，
  空范围 Reverse 改变版本。改写同值、清空空列表也使旧枚举失效。

  IntDictionary 支持显式容量构造、Add、TryAdd、读写索引、TryGetValue、
  Remove(key, out value)、Clear、EnsureCapacity、TrimExcess(int) 和枚举。
  先查重复键再扩容。覆盖已有值、删除和清空保留枚举版本，新增键、
  实际扩容或收缩使旧枚举失效。删除后的空槽在扩容时保留，在收缩时
  按枚举顺序合并。对照使用键值对枚举，核对末尾与失败后的 Current。
  容量序列由 .NET 10 的 EnsureCapacity 实测，并对 1 至 8419 逐项检查。

  限定 List 容量不超过 8192，Dictionary 容量不超过 8419。自动增长若
  下一个容量超界也报 std::length_error。这是当前组件的独立资源限制。
  资源上限检查只在 C++ 内执行，与 .NET 容量上限无关。另验满容量
  和无效索引或重复键同时存在时的失败优先级、失败后的版本和值不变、
  枚举器按值复制、跨对象误用、旧存储回收以及释放后无残留根。
  集合错误携带类型全名和参数名，未创建异常对象或比较本地化消息。
  目前没有自定义比较器、其他类型参数、并发/不可变/冻结集合、池与序列。

复验
  从仓库根使用 Python 3.11+ 与 .NET 10 SDK。按开发指南在 x64 开发环境
  配置 NOVACLR_COMPAT_TESTS=ON。目标链接 novaclr 静态库。

    cmake --build <build> --target compat_collections_runtime
    ctest --test-dir <build> -R "^compat_collections_runtime$" --output-on-failure
    python -B tests/compat/collections_runtime/verify.py --native <exe> --out <new-out>
    python -B tests/collections/replay.py

  第三条可单独验证客户端，省略 --out 时自动分配临时目录。输出目录保留
  commands.txt、Reference.dll 及其工程、原生客户端、reference.tsv、
  native.tsv 和日志。TSV 每行依次给出结果或异常、Count、Capacity、
  当前保存的枚举值、完整有序内容。两边按同一行号对应命令，行数或任一
  字段不同都失败。成功退出 0 并生成 summary.json，工具失败或差异退出
  非零。最后一条单独检查旧 BM-302 记录。

2026-12-18 Windows x64 作者隔离复验
  HEAD 3b234c8 加工作区修改。使用 MSVC /EHsc /O2 /MD /W4 /WX /utf-8
  /std:c++17 直接编译 containers.cpp 与 collections_runtime.cpp，链接
  本地 Release novaclr.lib 的 GC 实现。微软参照为 SDK 10.0.403、.NET
  10.0.14 X64。原始目录 F:/nclr-build/collections-run-39/run2，本目录
  的 summary.json 归档本次输入、制品和输出摘要。

  共 10605 步，列表 1211 步，字典 9394 步。包含上述 8419 次容量检查、
  定向碰撞与边界、两个集合各 100 次增长输入，以及种子 39073 的
  1800 次混合操作。所有步骤与七种异常及参数组合一致，两个结果文件的
  SHA-256 相同。旧 BM-302 离线回放与六个损坏检查均通过。本次未计时。
