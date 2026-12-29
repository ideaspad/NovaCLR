TASK-018 · ldstr 用户字符串读取

从仓库根运行。Windows x64 Developer PowerShell、Ninja、CMake 3.20+、
Python 3.11+、.NET 10 SDK。全部制品保留在源码树之外。

    $work = Join-Path $env:TEMP ("nova-us-" + [guid]::NewGuid().ToString("N"))
    cmake -S . -B $work -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
    cmake --build $work --target user_string_test -j 3
    ctest --test-dir $work -R '^managed_user_strings$' --output-on-failure -V

若已编译，可直接用独立驱动重建托管输入。

    python -B tests/compat/user_strings/verify.py --native "$work/tests/compat/user_strings/user_string_test.exe"

预期退出 0。失败时保留驱动打印的临时目录、Literals.dll、expected.bin 及首错。
PowerShell 中任何一步退出非零，应停止并排查该步。

输入与执行主体

Literals.csproj 用 net10.0、C# 14、Release 生成真实应用程序集。微软运行时
执行 13 个只含 ldstr 和 ret 的字符串方法。反射取得原始 IL、MethodDef、
用户字符串 Token，核对 Module.ResolveString 与返回值。expected.bin 逐条
保存这两个四字节 Token、四字节码元数和小端 uint16 码元，无 UTF-8 转码。
测试驱动只运行受控样本，不能把未知程序集当作微软参考程序执行。

独立 C++ 程序调用 NovaCLR parse_image，核对方法体与操作数，再以受检
Image 的字节构造 UserStringHeap。逐个码元比对返回值，覆盖空字符串、
嵌入 NUL、中日韩文字、有效代理对、孤立高低代理项、倒序代理项、不同
正规化形式、重复 Token，及 64 和 8192 码元的两字节和四字节压缩长度。
逐一破坏真实负载的尾标记，核对 ParseError 绝对文件偏移及原映像可复用。
此测试只证明元数据读取，未实现托管驻留、分配字符串对象或解释 ldstr。

接口与拒绝

    #include "metadata/user_string.h"
    novaclr::metadata::UserStringHeap heap(pe);
    auto text = heap.read(token, operand_file_offset, max_code_units);
    auto range = heap.payload(token, operand_file_offset, max_code_units);

构造时借用 PeView 背后的只读字节，也可传 bytes 和 FileRange。映像须在
最后一次使用堆或 range 后才释放。operand_file_offset 指向四字节操作数
首字节。text 是独立拥有的 std::u16string。range 从首码元开始，包含末尾
标记，排除压缩前缀。空串的 range.size 为 1。默认上限为 0x00ffffff 个
码元。VM 可传入更小的剩余额度。超限报 7，损坏报 3。错误 Token 报操作数
位置，损坏的堆项报对应前缀、负载或标记的文件位置。

ECMA-335 II.24.2.4 允许不可达堆区有无用字节，因此只检查保留的零字节
和 Token 引用的完整项。没有 #US 时允许构造空视图，任何读取都拒绝。
拒绝零索引、非 0x70 Token、越界、截断、保留长度前缀、非最短压缩长度、
偶数字节数、尾标记非法或与码元不符。任何字节读取均受 #US 自身范围限制。
按 UTF-16LE 码元保存，不做 Unicode 标量有效性修补。SDK 10.0.403 实测
U+00E9 的条目为 03 E9 00 01，U+0080 和 U+00FF 所在的 Plain 也标为 1。
规范按高字节非零和指定低字节判定，U+0080 至 U+00FF 的高字节为零。
当这段 Latin-1 是唯一分歧时允许标记 0 或 1。若同时含必须标 1 的码元，
仍拒绝标记 0。标记不进入字符串内容。

2026-12-18 作者自检

Windows x64，VS 2022 17.14.44，MSVC /std:c++17 /W4 /WX /O2 /DNDEBUG，
SDK 10.0.403。独立编译 C++ 测试、metadata/{image,pe,tables,signature,
user_string}.cpp 及 base/sha256.cpp。在两个临时目录编译的 Literals.dll
SHA-256 均为 b77aa291df2ec37fc74a7ffba9ff2be8c88cb260576f6ee28ae6ce54f1149b80。
两次原生比对均退出 0，13 个方法共享 12 个不同 Token，共比对 8292 个
码元，13 次尾标记变异均按预期拒绝。哈希与 Token 仅为该次样本取证。
