TASK-008 · Wasm32 标量桥与回边 · 2026-12-18

Windows x64 作者复验。inputs.txt 记录本次构建前的源文件 SHA-256，
build.txt 为 tests/aot/wasm.py 的标准输出，node.txt 由 record.py 复跑
同两份 JS 和模块产生。工作区含未提交更改，不能只用 Git 基线重现。
保留原始字节摘要，换行风格变化也会影响输入摘要。

复验入口（x64 Developer PowerShell，仓库根目录，Python 3.11）。
先在新目录记录源码，再按 docs/tasks/008-aot.md 构建 novaclr_aotc 和
Scalar.dll。$b 指向该新构建目录，$d 是 $b/tools/aot/aot_test。
各步失败后停止，保留子进程诊断，不得使用残留模块。

    $p = 'tests/aot/wasm_scalar'
    $run = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("scalar-" + [guid]::NewGuid()))
    python -B "$p/record.py" --snapshot "$run/inputs.txt"
    # 在此按 TASK-008 从当前源码新建生成器和 DLL
    $compiler = "$b/tools/aot/Debug/novaclr_aotc.exe"
    $dll = "$d/fixture/bin/Release/net10.0/Scalar.dll"
    python -B -u tests/aot/wasm.py $compiler $dll "$run/wasm" --packs "$env:ProgramFiles/dotnet/packs"
    python -B "$p/record.py" --inputs "$run/inputs.txt" --compiler $compiler --dll $dll --out "$run/wasm"

2026-12-18 的记录复用了经源码与工程字节核对的 Release Scalar.dll，
另在独立空目录直接用 MSVC 19.44.35229 重编生成器。下面给出当前源码的
本地编译步骤，$repo 是仓库根目录。映像解析现依赖 assembly_refs.cpp，
复验时应生成新的 inputs.txt，原目录内的摘要只对应当时的输入。

    Push-Location $run
    $flags = '/std:c++17','/EHsc','/O2','/MT','/DNDEBUG','/W4','/WX','/utf-8',"/I$repo/src"
    cl @flags /c "$repo/src/aot/bridge.cpp" "$repo/src/base/sha256.cpp" "$repo/src/interp/execute.cpp" "$repo/src/ir/program.cpp" "$repo/src/metadata/assembly_refs.cpp" "$repo/src/metadata/image.cpp" "$repo/src/metadata/signature.cpp" "$repo/src/metadata/tables.cpp" "$repo/src/metadata/pe.cpp"
    lib /OUT:base.lib *.obj
    cl @flags "$repo/tools/aot/emit.cpp" base.lib /Feaotc.exe
    Pop-Location
    $compiler = "$run/aotc.exe"

生成目标为 Emscripten 3.1.56 的 wasm32，SDK 包版本 10.0.14。
count 用 -O0 -fno-inline，final 用 -O2，两者都有 -g2、-fexceptions、
测试驱动及嵌入 DLL。调用由 Node v26.13.0 触发。结果只涉及自研标量
后端，未覆盖目标平台的 CoreLib、引用类型、浏览器、发布体积和性能。
检查器只适用于上述 Binaryen 命名输出和 JS 胶水格式，不能从摘要验证
来源或证明其它制品的绑定。生成器和 Node 自身的摘要仅供本次追溯。

本次复验在驱动的缺参数和文件打开失败分支改为正常返回后执行。对比前后
源码清单，只有 tests/aot/bridge_test.cpp 改动。复用同源生成器，在新的
空目录重编 count 和 final。旧版 Node 缺文件时退出码 1，stderr 为驱动行号
断言，count 另有 keepRuntimeAlive 警告。在 Node 没有复现浏览器 stackRestore
断言。新版逐个检查无参数、/missing.dll、/dev/null，要求退出码分别为 2、1、1，
stdout 为空，stderr 仅有一条指定诊断。命令结果与实际表下标见 node.txt。

两版模块均按 06000001 至 06000004 顺序保留 Top、Scale、Divide 和 Mix 四个
i32 → i32 桥。不得跨产物复用表下标。两个调用点均保留
Frame::call 及表派发，Mix 实际回边次数、原始 IL 位置、预算与解释执行
一致。检查器在内存中的 WAT 副本改名一个入口、把表段移到越界偏移后
均拒绝，原始 JS、Wasm、WAT 保持不变。
