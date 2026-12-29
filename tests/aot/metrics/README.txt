BM-401 · TASK-008 · Windows x64 标量混调诊断

从仓库根目录回放，Python 3.11 或更新版本，成功退出 0。日志属于本地
BM401-v1 诊断，不能送入微软参考基准的 verify 或 compare。

    python -B tests/aot/metrics/test_measure.py
    python -B tests/aot/metrics/measure.py tests/aot/metrics/samples.txt --replay
    python -B tests/aot/metrics/measure.py tests/aot/metrics/repeat.txt --replay

工作量和断言

    入口为 ../Scalar.cs 编译得到的 Scalar.Top(i32,i32)。按实参依次进入
    Top、Scale、Divide，在 Divide 完成有符号整数除法后返回。III 全走解释器，
    AAA 全走生成的 AOT，AIA 和 IAI 逐层交替。missing 从静态包副本按 Token
    删除 Scale，三个方法均请求 AOT。每个进程用独立事件确认实际进入的
    方法、调用边和已编译入口，核对每个计划槽的理由。先测 (10,2)、(10,0)、
    (INT32_MIN,-1) 和 (-10,2)，分别检查成功、除零、溢出和错误后的恢复。
    错误与纯解释路径核对类型、方法、原始 IL 偏移和步数。

    trace 行依次为路由、进入方法数、实际 AOT 命中掩码、调用边数、缺失
    入口数。掩码从最低位起对应 Top、Scale、Divide。记录最后一次恢复调用，
    四次诊断均须满足同一掩码。主动请求解释不计入回退。missing 的结果为
    2/3 命中、1/3 回退。AIA 是 2/2 AOT 请求命中和 1 次主动解释。

    预先创建相同的 aot::Plan，测量时禁用诊断回调。计入参数准备、选路、
    帧、两条调用边、业务计算、状态检查及归并，不计入解析、编译、计划构造、
    异常、诊断和输出。每批调用 65,536 次 Top(i,2)，i 从 0 到 65,535，
    预热也校验和为 3,221,225,472。sample 行是 steady_clock 整批纳秒和校验和。
    给出整链 ns/Top，不能从差值拆出纯桥接成本或单次调用的尾延迟。

    每次采集用种子 37 将每组的 5 条路径打乱。7 组，每路独立进程，5 批
    预热和 11 批计时。每进程先取中位数，再取 7 组中位数和相对 MAD。
    绝对差、比值分别按同组 III 配对后取中位数。保留所有批次。任一路
    正式批次短于 1 ms 或相对 MAD 超过 5% 会标 REMEASURE。回放会检查
    进程顺序、样本数、路径及校验和，无法证明日志或二进制来源。

增量重建与重新采集

    用 VS 2022 x64 开发环境、.NET 10 SDK 和 PowerShell。已有同修订
    /MT 的 base.lib、aotc.exe 和 Scalar.dll 可跳到 build_msvc.py。
    路径中的输出目录需全新，任何步骤失败后停止，保留失败日志。

    $repo = (Get-Location).Path
    $work = Join-Path $env:TEMP ("bm401-" + [guid]::NewGuid().ToString("N"))
    $fixture = New-Item -ItemType Directory -Path "$work/fixture" -Force
    Copy-Item tests/aot/Scalar.cs,tests/aot/Scalar.csproj -Destination $fixture
    dotnet build "$fixture/Scalar.csproj" -c Release --nologo
    $dll = "$fixture/bin/Release/net10.0/Scalar.dll"
    Push-Location $work
    $flags = '/std:c++17','/EHsc','/O2','/MT','/DNDEBUG','/W4','/WX','/utf-8',"/I$repo/src"
    cl @flags /c "$repo/src/aot/bridge.cpp" "$repo/src/base/sha256.cpp" "$repo/src/interp/execute.cpp" "$repo/src/ir/program.cpp" "$repo/src/metadata/assembly_refs.cpp" "$repo/src/metadata/image.cpp" "$repo/src/metadata/signature.cpp" "$repo/src/metadata/tables.cpp" "$repo/src/metadata/pe.cpp"
    lib /OUT:base.lib *.obj
    cl @flags "$repo/tools/aot/emit.cpp" base.lib /Feaotc.exe
    Pop-Location
    python -B tests/aot/metrics/build_msvc.py "$work/aotc.exe" $dll "$work/trial" "$work/base.lib"
    python -B tests/aot/metrics/measure.py "$work/new.txt" --exe "$work/trial/full.exe" --dll $dll --host lab-ac

    将 lab-ac 换成实际匿名环境标签。采集脚本不覆盖已有日志。命令中的
    build_msvc.py 只计生成、编译和链接的单次子进程墙钟时间，包含启动和
    文件读写。MSVC /OPT:REF /OPT:ICF /INCREMENTAL:NO，无 /GL 和 /LTCG。
    用同一份 driver.obj 和运行库，比较只生成 Mix 的包与增加 Top、Scale、
    Divide 的包。仅用于体积比较的 mix.exe 不运行五路诊断。本次固定样本
    Mix 为 06000004，改变样本必须重新核对方法行号与调用结构。
    若只需运行诊断，可配置 NOVACLR_AOT_TESTS=ON 及 NOVACLR_AOT_METRICS=ON，
    编译 bm401 后运行 CTest bm401_routes。CMake 默认 CRT 与本次 /MT 不同，
    不应混链对应的库或比较两者的绝对体积。

本次证据

    2026-12-18（UTC+8），工作区 3b234c8 加未提交的运行时与测试源文件。
    复用同期 AOT 桥接测试的 Release Scalar.dll，独立重编上述八个运行库单元
    和生成器。MSVC x64 19.44.35229。输入、工具及结果 SHA-256 见 build.txt。
    同机存在并行构建，功耗策略和温度未记录。无 GC 引用、Wasm 或产品负载
    结果，不能据此推断全量 TASK-008 通过或宣布后端性能优劣。

    一次完整包生成 1630.262 ms、编译 426.027 ms、链接 128.045 ms。
    相对仅 Mix，生成源码增加 3142 字节，OBJ 增加 8069 字节，最终 PE
    增加 3072 字节，.text 的 VirtualSize 增加 2816 字节。增量包含包记录
    与链接器处理的影响。编译时长只作单次观察，不从先后两次构建相减估算
    三个方法的编译开销。

    两次独立采集结果，单位为 ns/Top。配对比值以同组 III 为分母。

    路径       samples.txt   repeat.txt   首次配对比值   复测配对比值
    III             41.548       41.747         1.0000         1.0000
    AAA             50.142       50.252         1.2339         1.1873
    AIA             47.916       48.180         1.1398         1.1423
    IAI             44.392       44.945         1.0681         1.0766
    missing         47.342       48.570         1.1584         1.1621

    此输入下两轮 AAA 都慢于 III。正式批次最短 2.511 ms，最大相对 MAD
    2.36%。首轮 missing 有一组配对比值 1.6614，未剔除。解释和 AOT 均
    经同一计划与帧协议，不能由本实验单独确定开销来自何处。
