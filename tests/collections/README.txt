TASK-007 · BM-302 集合与字符串内部执行诊断

范围
    在 Windows x64 上用 Microsoft.NETCore.App 10.0.10 和 SDK 10.0.403
    编译 Collections.cs。先用微软运行时取得行为对照，再由 NovaCLR 的
    metadata::parse_image 加载相同 DLL，验证并执行 Cases 的包装器 IL。
    NOVACLR_CORELIB_TESTS 开启后，CMake 仅将 src/vm/collections/collections.cpp
    编入 collections_test。此功能未注册到公开 C ABI。

    Profile 先调用 CoreLib::activate 检查实现 DLL 哈希，再核对 8 个公开
    实例方法的类型、名称与签名。应用侧检查 System.Collections 或
    System.Runtime 程序集引用、闭合 TypeSpec 及 MemberRef。只支持
    i32(i32) 静态包装器、整数局部变量、空栈分支、整数加乘、固定子集
    的对象构造及实例调用。每个 Site 持有已验证的寄存器指令和字面量根。
    Site 绑定时只借用模块，调用期间独占 GC 堆，堆必须比 Site 长寿。

    List<int>(capacity) 与 Dictionary<int,int>(capacity) 的构造、
    Add 和索引器，以及 String 的 get_Chars、get_Length 采用 NovaCLR
    原生内部实现。未执行这些 CoreLib 方法自己的 IL。VM 按自己的
    GC 负载布局存储数组与桶链，未映射微软对象内存。方法签名中
    的泛型参数限于上述闭合类型，不支持通用集合、比较器和枚举器。
    容量仅支持 1 至 4096，超过容量返回 5，不回放已发生的 Add。
    #US 字符串按 UTF-16 码元读取，保留零字符与代理对。每个码元占用
    一个 GC i32 槽，字面量只在同一个 Site 内复用。每方法最多 32 个
    不同字面量，每个最多 4096 个码元。单次调用的 GC 负载限制 1 MiB，
    默认 100000 条原始指令预算。状态 6 仅保留异常类型名和 IL 偏移。

从仓库根复验
    离线回放只需 Python 3.11 及以上版本的标准库。
    python -B tests/collections/replay.py

    成功打印 BM-302 offline record OK、6 条拒绝测试和三组中位数。
    脚本验证 diagnostic-20261218.json 的固定源码哈希、托管制品摘要、
    参考行、调用次数、校验和、首调和稳态分配。对副本故意修改末批
    校验和、调用数、耗时、首调对象数、负载字节和计数类型，必须全部
    被拒绝。源码哈希按文件原始字节计算，换行转换也会导致不匹配。
    回放只检查原生程序摘要的格式，无法由归档证明程序真实性或重新
    测出耗时。仅支持当前锁定的 SDK、DLL 和源文件组合。

    真实执行需 VS 2022 x64 Developer PowerShell、Python、Ninja、.NET
    SDK 和 10.0.10 win-x64 运行时与引用包。已有启用 CoreLib 的构建目录
    可跳过配置命令。各步退出码应为 0，失败时先检查首个错误和打印的
    临时目录。不要用失败后的部分输出替换归档。

    $work = Join-Path $env:TEMP ("collections-" + [guid]::NewGuid().ToString("N"))
    cmake -S . -B "$work/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_CORELIB_TESTS=ON
    cmake --build "$work/build" --target collections_test
    ctest --test-dir "$work/build" -R "^managed_collections$" --output-on-failure -V

    也可以直接调用包装器验证驱动。指定 --record 会启动三个独立的
    原生进程，输出文件必须不存在。省略该选项时只运行一个进程。
    $exe = "$work/build/tests/collections/collections_test.exe"
    python -B tests/collections/verify.py --native "$exe" --record "$work/new.json"
    python -B tests/collections/replay.py "$work/new.json"

行为检查
    五行结果逐项与微软对照。ListAt 对 0 至 3 依次返回 31、−2、8、
    901，−1 和 4 均越界。Lookup 从桶链读取四个键，缺失键抛
    KeyNotFoundException。Duplicate 重复加入同键报 ArgumentException。
    At 读取 65、0、20013、55357、56832、66，负索引及尾后位置均
    越界。Scan 对 0、97、−1 三个种子返回各自的 32 位回绕校验和。
    正确性阶段每次分配强制回收。另验错误 CoreLib、List<long>、
    分支落入操作数、错误 #US 令牌、容量不足、预算耗尽和恢复，
    检查根帧退出与移除字面量强根后的堆存活数。

作者自检与计时边界
    2026-12-18，3b234c8 加工作树改动，Windows x64，i9-13900K，
    MSVC 19.44.35229 /std:c++17 /W4 /WX /EHsc /O2 /DNDEBUG /utf-8。
    直接编译链接 collections_test 与当前元数据、类库、GC、语义绑定
    依赖后调用 verify.py --native ... --record，三轮成功。输入哈希、
    实际值及每批原始纳秒见同目录 diagnostic-20261218.json。
    未单独完成跨机器或无上下文接手验证。

    每进程先做拒绝和微软对照结果检查，再为三组分别新建堆和 Site。
    bind_ns 包括包装方法绑定和验证，排除 DLL 解析与 CoreLib 激活。
    first_ns 是这个新 Site 的第一次执行，受前置正确性运行预热影响。
    各组首次执行后先回收，再用 steady_clock 测量连续 4096 次调用，
    期间不触发回收，纳入根帧、调用、分配、结果断言及累加，回收置于
    计时区外。计时不包括微软运行时。校验和与分配值逐组独立核对。

    输入                 绑定 ns   首调 ns   稳态 ns/次   GC 对象/次   GC 负载 B/次
    ListAt(3)               6800       700       481.01            2            32
    Lookup(28)             12100      1100       792.24            3            88
    Scan(97)               17900      1600       443.12            0             0

    上表为三次进程中位值。ListAt 和 Lookup 的单位均包括新建容量为
    4 的集合、4 次 Add 和一次索引读取。Scan 的单位是一次完整六码元
    扫描，首次物化另分配一个 24 B 的对象。负载不含分配器、对象头、
    VM 原生容器及帧开销。未控制并发构建、电源、温度，不能据此判断
    跨运行时速度、发布性能或完整 BM-302 验收。
