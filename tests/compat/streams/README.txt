TASK-044 · MemoryStream 原生组件

对应 REQ-044、BR-044、DESIGN-013、TEST-044。仅验证 .NET 10 同步内存流，
不涉及文件系统、压缩、管道、异步、取消、托管对象字段或公共 ABI。
此处的异常是原生错误类别与参数名，托管异常绑定、类型身份和 GC 另验。
测试只用生成的字节和独立临时目录，不打开用户文件。

设计

第二批先独立对照同步内存流之间的 CopyTo 与 WriteTo。CopyTo 校验目标和
bufferSize 后读取源流剩余字节，先推进源位置，再一次性写目标。目标容量
不足时保留源端已发生的推进。WriteTo 从视图起点写全部有效字节，零长度也
调用目标写入，源位置不因读取而变化。覆盖同一流和共享数组的重叠视图，
以及关闭、只读、空源、目标写入失败。ReadExactly 和 ReadAtLeast 在不足时
保留已复制的部分，后者允许按参数返回短读。核对与普通数组读取不同的重叠
语义。所有用例只用自有内存缓冲，不访问外部文件或网络。

固定数组由共享所有权持有，存储地址和容量在数组存活期间不变。固定视图
保留数组中的起点、长度、读写权限与公开权限。可增长流在扩容时换用新数组，
旧数组即使被借出仍然有效。先校验参数和状态，再申请新容量、填零及复制。
读写允许同一数组内重叠。原生流按单线程使用，外部同步由宿主提供。

先用 C# 14 驱动 System.IO.MemoryStream，记录每一步返回值、异常类型和参数，
以及可访问的状态、流内容、外部数组和读缓冲区。再在独立进程向 C++17 发送
相同操作，仅传输入，不传参考输出。核对短读、EOF、空读写、递增容量、
截短后重扩、固定视图起点、关闭后可用操作及多处参数同时非法的首错。
差异应报告触发它的操作序列，以同一输入重现。此项不计托管签名覆盖率。

在仓库根的 Windows x64 Developer PowerShell 执行

    cmake -S . -B build-stream -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
    cmake --build build-stream --target streams_test -j1
    ctest --test-dir build-stream -j1 -R "^streams_differential$" --output-on-failure --no-tests=error

实测与边界

2026-12-18 作者自检，基于 3b234c8 及未提交工作区。Windows x64，MSVC
19.44.35229，.NET SDK 10.0.403。上述命令改用 Debug，通过 1/1。另用
cl /std:c++17 /W4 /WX /EHsc /MP2 /O2 /DNDEBUG /utf-8 加 src 包含目录
在隔离目录编译 memory_stream.cpp 与 streams_test.cpp 后执行

    python -B tests/compat/streams/verify.py --native <streams_test.exe>

两次均通过 133 个序列，合计每次 3963 行，其中 1149 行为预期异常，另有
5 个无效测试协议输入被拒绝。每行核对返回值或异常及参数名、读写与定位
能力、开放状态的 Position/Length/Capacity、ToArray、外部数组及读缓冲。
输入由 verify.py 生成，包括种子 0x4400 的 40 组连续操作。原生另检查扩容
时借用旧数组写入自身，旧数组在换代后仍有效，改动不会覆盖新数组。

首次差异可用 reset、fixed 4 12 1 1、read-own 2 4 三行重放。初版 memmove
读后外部数组前六字节为 01 02 05 06 07 08，.NET 为 01 02 07 08 07 08。
数组重叠且实际读取至多 8 字节时使用逆序复制，改后覆盖请求 1 至 13 字节
和请求 12 实读 8 的边界。非零起点视图的 Seek 返回相对位置。关闭后
SetLength(2) 返回 NotSupportedException，而 WriteByte 返回
ObjectDisposedException。最大位置的单字节与数组写入也分别核验。

当次 SHA-256

    输入序列      bb53b5a234a32ae4deaab436647b1b4b6c5cfa089f5d57a9c3893d8c4c99083b
    Reference.dll c3d3956d587e2f0ba91fd9b3b9faa5b6965b9197e1670cdb052ebb0a55ffd4d9
    Debug         79e5e0b7a7a94996b2585fec9075a4522cd5e4c8620501ab97885acbb8a08ad5
    O2            cb8ae1a9b5c086a61ad1b753cc4de740ac44b5104df9261991dc81481dd611c2

第一批只测 byte[] 同步重载。以下第二批保留原有 133 个序列并追加新序列。

第二批实测与边界

copy_to(destination, buffer_size) 和 write_to(destination) 只接受本组件的
MemoryStream 目标。空指针代表空目标参数，参数名依次为 destination、stream。
CopyTo 先检查空目标、bufferSize、目标是否可写，再检查源是否关闭。非空且
容量不足的固定目标会拒绝写入，此时目标未改，源位置已到末尾。bufferSize
只参与校验，内存流快路径不切块。例如将四字节源复制至两字节固定目标，
bufferSize 设为 1，源位置变成 4，目标位置仍是 0。空源复制到位置为 3、
长度为 0 的可增长流时，CopyTo 保留长度 0，WriteTo 使目标长度变成 3。
自复制按同一对象操作，WriteTo 的目标写入也会改变该流位置。

read_exactly(buffer, offset, count) 对应数组重载。read_at_least(segment,
minimum_bytes, throw_on_end) 使用现有非空数组的有效视图区间模拟 Span<byte>。
最小值是 0 时不会读取，关闭后仍可成功。短读时保留已写入字节和源位置。
不足时按参数报告 EndOfStreamException 或返回实读数。两者经视图读取路径
处理重叠，不沿用 Read(byte[], ...) 对至多 8 字节重叠区的逆序复制。

复验仍用上述 streams_differential。协议中 split 保留当前流为目标并新建
活动流，swap 对调两端。copy、copy-default 和 transfer 的首参数 0 表示空，
1 表示另一端，2 表示自身。每步追加另一端的读写能力、位置、长度、容量和
ToArray 内容。以下输入可单独重放固定目标写入失败与源位置变化。

    reset
    fixed 0 2 1 1
    split
    fixed 1 4 0 0
    copy 1 1

2026-12-18 作者自检使用独立临时 CMake 项目，仅加入 tests/compat/streams，
MSVC x64 19.44.35229、Ninja Release、C++17 /W4 /WX、Python 3.14.6、
.NET SDK 10.0.403 和 Microsoft.NETCore.App 10.0.10。构建和 CTest 均用 -j1，
1/1 通过。305 个序列、5700 行状态与结果逐项相符，其中 1431 行为预期异常。
另验 9 个无效测试协议输入均被拒绝。

    输入序列      c56d2808197749d4301050790cd472b3fa5310451e54d14ea76a9e651aa72c1a
    Reference.dll 5aeac0ccbf1018a5a688dd3f8bc0532e040d7a58b043aa9ee7494e8ea5890da0
    Release       86abf9fccd013e1e5e91eef884d625e15265f0d08ed2864bd4ad860ab0f55aae

未测超大数组实际分配、分配失败和并发访问。没有实现通用 Stream 子类、
异步复制、任意栈上 Span 或托管调用绑定。本批只复验独立组件。
