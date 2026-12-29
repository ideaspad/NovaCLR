# TASK-026 同程序集原生整数引用参数

从仓库根目录使用 CMake、Python 3.11+ 和 .NET 10 SDK。Windows x64 在 MSVC 开发者终端中执行以下命令。

```powershell
$build = Join-Path $env:TEMP novaclr-native-ref
cmake -S . -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
cmake --build $build --target compat_native_ref
ctest --test-dir $build -R '^compat_native_ref$' --output-on-failure
```

目标依赖 [priority_plain](../priority/consumer.c) 公共 C 宿主。测试在独立目录以 C# 14 Release、AnyCPU 和非受检整数运算构建 [样本](NativeRef.cs)。[参照程序](Oracle/Program.cs) 用微软 .NET 10 运行每个公开入口，写出原始 IL 与预期值。帧检查器和 ABI v1 宿主随后使用同一份 DLL。公共入口均为 `i32(i32)`，依次传入 `0, 1, -1, Int32.MinValue, Int32.MaxValue`，逐行核对 14 个方法的 70 个返回值和结果哨兵。

## 路径与判定

每组原生整数用例都有 `ref nint` 与 `ref nuint` 两版，后者的入口名以 U 结尾。以下位置为 SDK 10.0.403 的十六进制 IL 字节偏移。编译器改变形状时先复核 `il.tsv` 中的方法标识、签名和 IL。

| 入口 | 取址与传递 | 关键调用 |
| --- | --- | --- |
| Local | 在两个局部的 `ldloca.s` 中选取地址 | 0011 调用 Relay |
| Argument | 先按值调用 Choose，给入参附加高 32 位，再选择两个 `ldarga.s` 之一 | Choose 的 000a 调用 Relay |
| Field | 在同一结构体的两个 `ldflda` 中选择地址 | 0027 调用 Relay |
| Alias | 将同一个局部的地址同时传给 Share 两次，写入后通过别名回读 | 0007 调用 Share |
| Return | Borrow 返回原参数的地址，调用方再转传并读回局部 | 0005 调用 Borrow，000a 调用 Relay |

前三组按参数符号选择目标，分支直接在调用处合流。Relay 将借用地址继续转传给 Mutate，在其内部执行 `ldind.i` 和 `stind.i`。调用方回读两个槽并使用不同权重组合，用来发现写错槽或只改了副本。Argument 的高位在 64 位改变结果，在 32 位应与 Local 相同。另有 Int32、Int64、UInt64 三个定宽对照和一个调用全部重载的 Identity。

[帧检查器](frames.cpp) 核对本帧地址、被调方借用地址、转传和返回时的权限与生命周期，以及声明中的存储类型。Identity 的五个重载接收 `ref nint`、`ref nuint`、`ref int`、`ref long` 和 `ref ulong`。验证器副本每次仅将一个调用改连到另一个实际可达的重载，覆盖全部 20 个有序错配。每个错配都应在该调用处报状态 3，同宽时为 `managed reference storage mismatch`，异宽时为 `operand type mismatch`。逐次恢复原调用并重新验证，原始 DLL 和已发布的帧图保持不变。所有反例都只在验证器上运行。

另有六个副本复用同一程序集的真实局部签名和方法声明。四个在 `starg.s` 处检查同宽定长地址与原生整数引用之间的双向错误赋值，两个在 `ret` 处检查把当前帧内地址返回给调用者。都应在 IL_0002 报状态 3，前者为 `managed reference storage mismatch`，后者为 `escaping frame or readonly address`。改回借用原参数地址后，验证器应接受且标记该引用来自外部帧。这六组单独检查，不计入重载交换的 20 次拒绝与恢复。

## 重建与保留证据

[verify.py](verify.py) 复用 [typed_frames 的隔离执行函数](../typed_frames/verify.py)。不指定输出目录时成功清理，失败自动保留。指定 `--output` 使用新目录保留 SDK 与运行时版本、构建日志、DLL、`cases.tsv`、`il.tsv` 和两种宿主的输出。退出码 0 表示所选步骤通过，非零表示失败。第一条命令只生成微软参照。

```powershell
python -B tests/compat/native_ref/verify.py --reference-only --output "$build/reference"
python -B tests/compat/native_ref/verify.py --native "$build/tests/compat/priority/priority_plain.exe" --verifier "$build/tests/compat/native_ref/compat_native_ref.exe" --output "$build/replay"
```

[Wasm32 联测入口](../typed_frames/wasm_replay.py) 可以重建静态库和宿主。准备独立的 .NET Emscripten 3.1.56 工具包目录、Node.js 和 x86 的 .NET 10.0.14 运行时，分别将前者和运行时的 `dotnet.exe` 路径传给 `--packs` 与 `--runtime`。

```powershell
python -B tests/compat/typed_frames/wasm_replay.py --packs $packs --runtime $dotnetX86 --output "$build/wasm-suite"
```

单独复跑本组时，两个宿主须使用同一套 Emscripten 头文件与静态库、启用 C++ 异常和 Node 原生文件系统。传入对应的 JavaScript 入口，使用实际 x86 的 `dotnet.exe` 生成 32 位预期值。脚本核对参照进程和帧检查器的位宽。此组覆盖同一程序集普通静态方法，跨程序集引用和浏览器环境需单独验证。

```powershell
python -B tests/compat/native_ref/verify.py --native $plainJs --verifier $framesJs --runtime $dotnetX86 --node $nodeExe --output "$build/wasm32"
```
