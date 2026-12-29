# TASK-026 原生整数间接读写

从仓库根目录使用 CMake、C++17、Python 3.11+ 和 .NET 10 SDK。Windows x64 在 MSVC 开发者终端中执行以下命令。

```powershell
$build = Join-Path $env:TEMP novaclr-native-indirect
cmake -S . -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
cmake --build $build --target compat_native_indirect
ctest --test-dir $build -R '^compat_native_indirect$' --output-on-failure
```

目标自动构建 [priority_plain 公共 C 宿主](../priority/consumer.c)。测试在独立目录内以 C# 14 Release 编译 [样本](NativeIndirect.cs)，关闭调试符号和 SDK 自动附加的 Git 修订号，避免相同输入因输出目录或源码快照不同而改变 DLL 摘要。由 [微软 .NET 参照程序](Oracle/Program.cs) 执行该 DLL，写入 `cases.tsv` 和方法体十六进制 `il.tsv`。随后 [帧检查器](frames.cpp) 编译同一 DLL 的九个入口，公共宿主通过 ABI v1 调用 `i32(i32)`，按 `0, 1, -1, Int32.MinValue, Int32.MaxValue` 比较 45 个返回值并检查结果缓冲区哨兵。

## 断言

每组原生整数入口均包含 `nint` 与 `nuint` 两版。以下偏移来自 SDK 10.0.403，单位为十六进制 IL 字节偏移。测试按实际解码指令和分支目标检查形状。

| 入口 | 取址 | `ldind.i` | `stind.i` |
| --- | --- | --- | --- |
| Direct、DirectU | 单个局部的 `ldloca.s` | 0006 | 0012 |
| Local、LocalU | 两个局部的 `ldloca.s` | 0012 | 001e |
| Argument、ArgumentU | 按值调用 Update、UpdateU，内部对两个参数执行 `ldarga.s` | 000b | 0017 |
| Field、FieldU | 同一结构体两个字段的 `ldflda` | 0028 | 0034 |

条件取址按参数符号选槽，在 `dup` 合流。检查地址为可写的帧内引用，读取和异或后的值为无根的 NativeInt。回读两个槽并用不同移位和权重组合，区分写错槽、漏写和高位截断。Argument 入站另带高 32 位，参照程序在 32 位时应得到与 Local 相同的结果，在 64 位时应有差异。

Fixed 使用真实的 `int`、`long` 局部及定宽间接指令。仅在验证器副本上将四个读写点逐个替换为原生整数指令，验证同宽地址返回 `native integer address required`，异宽返回 `operand type mismatch`。另外两个副本验证未初始化局部读取和只读字段写入。六个拒绝均核对状态 3、方法、IL 偏移和原因，保留原有帧图。恢复时重新检查原始定宽方法、首次写入后的局部读取与恢复可写的字段。副本不交给执行器。

## 保留证据与 32 位复跑

[verify.py](verify.py) 复用 [typed_frames](../typed_frames/verify.py) 的隔离子进程和日志约定。默认失败保留目录，成功清理。指定 `--output` 使用新目录保留日志、输入和输出。退出码 0 表示所选步骤通过，非零表示失败。以下第一条仅生成参照，不计入 NovaCLR 执行验证。

```powershell
python -B tests/compat/native_indirect/verify.py --reference-only --output "$build/reference"
python -B tests/compat/native_indirect/verify.py --native "$build/tests/compat/priority/priority_plain.exe" --verifier "$build/tests/compat/native_indirect/compat_native_indirect.exe" --output "$build/replay"
```

`--runtime` 选择与目标位宽匹配的 .NET 10 运行时，构建仍使用 PATH 上的 SDK。复跑 Wasm32 时用实际 x86 的 `dotnet.exe` 生成参照，另传 `--node` 指向 Node.js，将 `--native`、`--verifier` 分别指向使用同一套头文件和库、启用异常与 Node 原生文件系统的 Emscripten 宿主脚本。帧检查器位宽须与参照进程一致。覆盖范围限于当前方法帧中的间接读写，未验证跨方法传递 `ref nint`、原始指针或浏览器运行。
