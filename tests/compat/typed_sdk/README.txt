TASK-052 · 通过安装头与静态库严格复验 C# 14

独立用户程序集 Orders.dll

在 x64 Developer PowerShell 中使用 .NET 10 SDK，确保 10.0.14 运行库已安装。
prepare 只调用微软参照。replay 不调用 dotnet，使用同一 DLL 的公开静态入口
和独立 C11、C++17 进程。每次输出目录须为新目录。下方 $work 位于仓库外，
$prefix 是普通 MSVC Release 安装前缀，$package 是与其头库逐字节相同的
自建格式 3 基础包，$pin 是构建时另存的清单 SHA-256。

    $test = 'tests/compat/typed_sdk/orders.py'
    python -B $test prepare --output "$work/oracle"
    python -B $test replay --reference "$work/oracle" --install $prefix --output "$work/installed"
    python -B $test replay --reference "$work/oracle" --install $prefix --package $package --sha256 $pin --output "$work/all"

第一种回放通过 find_package(NovaCLR CONFIG REQUIRED) 只构建两个外部宿主。
第二种再从可信包和按固定清单生成的 ZIP 解压副本各编译两个宿主。六个进程
都只接收原 DLL，程序不读参照数值。逐行核对重载、整批首错、加法溢出、
除零及纠正输入后的七个数值。另查 ABI 版本、截断映像、错签名、错参数数、
诊断缓冲区不足、重复关闭和旧方法句柄。失败不得修改结果，覆盖输出与输入
重叠的情况。summary.json 记录程序集、参照、头库、宿主及输出的摘要。
这组结果只覆盖公开 i32 入口和上述行为。它不判断 AOT、Wasm32 或发布资格。

配置选择与迁移

仅安装 Release 时，多配置消费者可指定 -DCMAKE_CONFIGURATION_TYPES=Release。
普通单配置消费者指定 -DCMAKE_BUILD_TYPE=Release。CMake 包拒绝缺失配置和
同一文件被多个配置引用的安装。明确指定的 CMAKE_MAP_IMPORTED_CONFIG_* 映射
由调用方负责兼容性。不同配置建议分前缀安装。若要求同前缀，在新生产构建树
设置 -DCMAKE_DEBUG_POSTFIX=d 后再安装 Debug 和 Release，避免覆盖同名库。
不要对已经混装的目录直接重试。使用全新目录和对应配置的真实静态库。

    python -B tests/host/verify_configs.py --install $prefix
    python -B tests/host/verify_install.py --toolchain msvc --install $both --config Debug --postfix d --probe $probe

第一条要求普通基础 Release 单配置安装，复制到临时目录后检查迁移、显式映射、
缺失配置和重复归档路径，仅验证元数据。第二条要求 $both 中已经有名称后缀 d
的 Debug 库，$probe 为该次构建的原始 Probe.dll。该条实际编译和运行外部宿主。

范围与设计

使用 TASK-014 的真实 CSharp14.dll 和 Language14 无参数 i32 入口。复用
../language_host/host.c、../language_host/verify.py 的输入验证和严格判定，
不维护第二份方法清单。使用 ../csharp14/verify.py 生成微软 .NET 参照，
也可显式指定同一来源的已有参照目录。只有受信本地输入才能执行。

在仓库外的临时目录中只用安装的 novaclr.h、novaclr.lib 和复制的 host.c
编译 C11 程序。运行目录只放宿主和已核对哈希的 DLL，PATH 仅含 System32。
宿主只接收文件名和方法名，加载后释放原始输入，再调用公开 ABI。
参照值只交给外部判定脚本核对逐行结果。没有调用引擎或其他 CLR
执行 NovaCLR 的用例。受限环境并不提供文件访问审计或安全隔离。

所有入口必须返回正确结果。任何已知拒绝、新拒绝、结果不符、遗漏或重排
均失败，不覆盖 TASK-014 原始基线。严格通过只能证明这些 i32() 用例
通过同一公开入口，并不证明每个方法的内部后端选择、直接对象传参、
公开回调、完整 C# 14、AOT 或 Wasm32 已通过验收。

复验命令

在 Windows x64 的 MSVC 开发者 PowerShell 中，从仓库根运行。准备 Python
3.11、CMake、Ninja 和 .NET SDK 10.0.300 或以上的 10.0 版本。TEMP 应在
仓库外。每步检查退出码，失败时停下并保留现场。下面先生成普通安装树，
再用本地开发包复用同一 DLL。已有安装时可以跳过相应构建。

    $work = Join-Path $env:TEMP ("NCLR52-" + [guid]::NewGuid().ToString("N").Substring(0,8))
    cmake -S . -B "$work/native" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DBUILD_TESTING=OFF
    cmake --build "$work/native" --target novaclr --parallel 3
    cmake --install "$work/native" --prefix "$work/install"
    python -B tests/compat/typed_sdk/run.py --install "$work/install" --output "$work/check"

    python -B tools/sdk/local_sdk.py build "$work/package" --version typed.1
    $pin = Read-Host "输入上述可信构建输出的 manifest SHA256"
    python -B tests/compat/typed_sdk/run.py --package "$work/package" --sha256 $pin --reference "$work/check/oracle" --output "$work/sdk-check"

--install 只接受可信普通安装前缀。--package 只使用本地自建格式 3 基础包，
先调用 local_sdk.validate 校验清单、许可、组件、工具链和符号，再比对
复制出的头库摘要。不能从待验证包自行提取可信摘要。回退时换回整个受信
开发包和对应的独立摘要。此处不会改动安装树或开发包。

两种模式均可用 --reference 指定可信的 TASK-014 参照目录，包含
CSharp14.dll、reference.json 和 cases.tsv。省略时重新生成到输出目录
下的 oracle。每次 --output 指向不存在的目录。脚本始终严格检查当前
expected.tsv 中的全部 17 个入口，仅 passed 和 new-pass 可被接受。
退出码 0 表示全部通过，1 表示验证失败，2 表示参数错误。

host.tsv 和 host.stderr 是原始输出。解析完成后，matrix.tsv 逐项对照，
summary.json 记录判定、编译参数、工具链、输入摘要及验证脚本所在仓库
的 HEAD。普通安装不携带源码修订，需另存构建记录。开发包额外记录基准
提交和输入摘要。若编译、宿主或解析提前失败，保留命令输出和已有文件。
以上为复验步骤，具体执行结论需要配套报告。

构建依赖检查

src/host/invoke.cpp 所引用的 vm/typed 实现必须随根 CMake 的 novaclr
静态库构建，包括 BUILD_TESTING=OFF。tests/host/verify_install.py
和 tools/sdk/local_sdk.py 都走根 CMake。后者为 src 下的 .h、.hpp、
.cpp 和 .inc 递归做快照，tools/sdk/full_sdk.py 复用该快照。若引入
其他后缀的必需输入，还需更新快照规则。现有 tests/aot/wasm.py 的源码
清单没有编译 host/invoke.cpp，不能从本次 Windows 结果推断 Wasm 行为。

静态状态、动态字符串和异常的独立回放设计

extra.py 的 prepare 阶段复用 ../statics、../dynamic_strings 及
../typed_handlers 的独立微软参照生成器。固定各组 DLL、参照行、消费端
源码摘要及预期输出，保存在新目录。replay 阶段只读受信的本地参照和
对应的 C11 源码，使用上面相同的安装头库校验和编译参数。每组在单独的
临时目录链接，运行时只复制宿主、DLL 及需要的参照行。静态状态和动态
字符串由原 C11 消费者逐项比较输入行，异常组逐项比较宿主标准输出。
任一组退出异常、输出不符、缺失或输入摘要变化均不能通过。三次链接还需
使用相同的头文件及静态库摘要。三组独立记录，
首次执行失败不掩盖其他组的结果。离线回放无需 dotnet、CMake 或原生构建树。

在上面的 PowerShell 环境运行。prepare 额外要求本机有 Microsoft.NETCore.App
10.0.14 和 10.0.10，分别由静态状态和异常的参照脚本指定。动态字符串
组也固定使用 10.0.14，准备阶段复制并校验 win-x64 的 System.Runtime.dll
与 System.Private.CoreLib.dll。离线客户端依次读取 fixture.dll、rows.txt
和这两个映像，通过公开 ABI 在同一上下文登记。旧的两文件记录只供历史
对照，必须匹配原有源代码快照，不能用于新客户端回放。

    python -B tests/compat/typed_sdk/extra.py prepare "$work/fixtures"
    python -B tests/compat/typed_sdk/extra.py replay --fixtures "$work/fixtures" --install "$work/install" --output "$work/extra"
    python -B tests/compat/typed_sdk/extra.py replay --fixtures "$work/fixtures" --package "$work/package" --sha256 $pin --output "$work/extra-sdk"

三个目录都应为新路径。fixtures.json 内记录标准输出预期及输入摘要，
手工保存 prepare 打印的 SHA256，用于对照报告的 fixtures_sha256。
这只能检查前后一致性。必须使用受信的本地准备结果。C11 源码发生变化时
需要重新准备，不能修改清单来放行。每个组的 stdout.txt 和 stderr.txt
保留实际进程输出，summary.json 的 accepted 必须为 true 且进程返回 0。
对照失败时先检查具体组的 error、stderr.txt 和 fixtures.json，再确认
安装库的摘要与构建记录。不要以旧库拒绝新功能的诊断替代正向通过记录。

静态组跨四次回放检查整型静态字段、类型初始化、状态隔离及失败批次的
副作用。动态字符串组检查内容和身份、拼接、索引、查找与子串。异常组
检查捕获顺序、过滤器、跨帧清理、重抛、批量错误诊断和输出保持。
异常组同时携带 fixture.dll 和 fault.dll，两份文件都由同一生成器准备。未包含损坏元数据
的专项测试。此处回放与上面的 17 项语言矩阵独立，须分别记录结果。

2026-12-18 回放工具作者自检

使用 3b234c8 加工作区改动，Windows x64、MSVC 14.44.35207、Windows SDK
10.0.22621.0、.NET SDK 10.0.403。新增参照 fixtures.json 的 SHA256 为
447e2170ca8de6cfba29c61d3027790d0e51514bcf30cbe31520597ab50e51c7。
复用 strict.json 同一旧版安装库，重新生成参照和链接宿主，原 17 项通过。
该旧库在新用例中有如下差异，三个 C11 宿主均退出 1，整组按预期未通过。

    statics          第一次回放的第 3 次调用 Ledger.Count 预期 1，实际 0
    dynamic_strings  Compare(1,1,0) 预期 1，实际状态 5，IL_0001 调用签名未支持
    typed_handlers   Cases.Cleanup 在 IL_0000 拒绝方法、节或局部变量

另用 TASK-010 的格式 3 local.2 /O2 本地旧包，按实施单的清单摘要验证。
从本进程 PATH 移除 dotnet、CMake 和 Ninja 目录并确认找不到 dotnet.exe，
三组均完成 C11 编译和链接，首次失败分别在 Ledger.Count、Dynamic.Compare、
Language14.SpanEmpty。另在参照副本中为三个 DLL 末尾分别添加字节，再用
原安装树回放，三组均在编译前报 fixture changed。原始参照保持不变。
这些是旧制品的反例。评估新安装树或开发包需重新执行 replay 并保存报告。

2026-12-18 新安装树联调

历史回放只给异常宿主传入原 DLL，扩展 fault 子句后调用参数不完整，
首先失败在 argc 检查。extra.py 已将 fault.dll 与 fixture.dll 共同纳入
准备与校验。当时的 extra-summary.json 对应 105488a7934a37d1c141cdca51d6dd69a75757061165d4960ef19d6e852176f5
这份 fixtures.json。静态状态、动态串 7225 行、异常 72 行均用同一个安装库重放。
另有 values.txt 中的四组独立 C11 重放。必须同时检查各报告中的
inputs_sha256，所有组一致也只说明被测安装头库相同，不代表平台发布批准。

2026-12-18 本地开发包 dev.20261218.1

用 local_sdk.py build 和 verify、export_zip.py 生成本地 ZIP，解压到新目录，
逐文件比对后再次 verify。ZIP 摘要用于核对压缩文件，--sha256 使用独立记录的
manifest.json 摘要。开发包库与上面的 CMake 安装库分别记录，不能交叉使用。

    ZIP      25807e0cc74a2d43b69f2dfecd80adc97d1c6dde9654c393b412b0a908d42dc5
    manifest e599b55232fefa88788dbc4a1be5815c2fe2201716eb6844a5a7f13a746dafbb
    lib      b56f59acbac1b3f87e55f66d802c8f992c017f15ff13ebe1276319f154f3bab4

按上文及 values.txt 准备参照。对解压目录运行 run.py、extra.py replay、
values.py replay，使用 --package、--sha256 及不同的 --output。结果分别见
zip-check-summary.json、zip-extra-summary.json 和 zip-values-summary.json。
另用 suites.py 独立编译 17 组 C11 消费者，头和静态库均复制自同一解压目录。
复用各专项的 verify.py 生成微软参照和执行比对。需要 .NET 10 SDK 与运行时，
与只重放预生成输入的流程分开。每个驱动的原始输出保留在新目录的同名日志，
退出状态、编译参数、测试驱动、客户端和日志的摘要见 zip-suites-summary.json。

在 Windows x64 MSVC 开发者 PowerShell 中从仓库根运行，$sdk 指向已解压
的本地包，$manifest 是该包的独立清单摘要，$out 是仓库外不存在的目录。

    python -B tests/compat/typed_sdk/suites.py --package $sdk --sha256 $manifest --output $out --jobs 4
    python -B tests/compat/coverage/test_preflight.py

验证普通 Release 安装树时使用 --install $prefix 并移除 --package 及 --sha256。
任一组编译、链接、驱动比对或头库一致性检查失败均不能通过。最后一条命令
核对仓库中归档的四份解压包报告的一致性，不会执行 SDK，也不会发布。

2026-12-18 本地开发包 dev.20261218.2

该版的 installed-summary.json、extra-summary.json、values-summary.json
对应 BUILD_TESTING=OFF 的新版 Release 安装树。四份 zip-*-summary.json
当时对应 dev.20261218.2 新解压目录。上节的摘要仅用于回溯上次实测。
将命令中的 $sdk 和 $manifest 同时切换为该版目录和清单摘要后复跑。
suites.py 在原有 17 组之上增加 generic_exec、tail_exec，共 19 组。
后者包含资源限制及未支持形状的拒绝判断，不能当成全部尾调用兼容。

    安装库   2a3ba937e262170fedd504ed9a54e581027bf653f8c94c94061d5071668e78c6
    ZIP      250d1b934cd384c8e2e15f7522689a38722d04f435472470e1f386cf2e069108
    manifest 0b2b1b22f0b4cdabfd07f86627ae03511d253c47a2efa494370fc7e980f9cbc5
    包内库   9f3430f8934e67a1855dea4bfbc2519a0ef7ac6a2f1386c4a2cb30ad58e569e5
    extra    a6996b22848568c82eef977411e585a16d59e927c3dd3ada8a799337beee3c55
    values   22fb954f62ee2b2d0817cb213336d4f6a8fe349f8e607602fb0581219999fdea

extra.py replay 与 values.py replay 均可附加 --fixtures-sha256，值取自
各自 prepare 阶段生成的 fixtures.json。先核对摘要再读取记录和建立输出目录。
本次在额外回放上使用全零摘要的负例未生成报告，使用本次 prepare 的摘要后
静态、动态串 8833 行、异常 80 行及四个值客户端均通过。
头库与样例不提供产品发布批准，未测试 Wasm32 和 AOT 的同等行为。

2026-12-18 历史报告对应 dev.20261218.3

在同一份工作树中重建 CMake Release 安装库与本地开发包，分别重放上述
三组报告，包额外解压后执行 19 个实时差分专项。两个 fixtures.json 的摘要
沿用 dev.20261218.2，实时尾调用专项重新生成 DLL，已含共享 ret 和托管
calli 的尾调用。test_preflight.py 还核对驱动与 C11 源文件摘要，以防沿用
修改客户端之前的旧报告。源码或测试选项变化后需要重建并重新回放。

    安装库   de5bb505ed9f5b8a5ac7b4413283b85cb153cf0270362be5d12629272b08f4ab
    ZIP      b5261ba4b7a5f07d0b4e53abe8656f99bde248ef56863068e4d5d440c00b6956
    manifest c3bfbe0eebc445bc67df9f0e771e4372bb015783dbec8b92fd5b92defcd5cfd2
    包内库   3072f9dde90015fa359a7c0e1130490104530cd11d228f762c3ba68e9b4a20f6

2026-12-18 独立安装和 dev.20261218.7

新建普通 CMake 安装及独立格式 3 基础包。每处各运行 17 个严格入口、
3 个扩展客户端、4 个值客户端和 23 组实时差分。新增 generic_owner_exec、
generic_static_exec、struct_array_exec、fnptr_local。suites.py 只接受
全部组通过并且输入头库在编译前后保持不变的结果。
    python -B tests/compat/typed_sdk/suites.py --install "$work/install" --output "$work/live" --jobs 3
    python -B tests/compat/typed_sdk/suites.py --package $sdk --sha256 $manifest --output "$work/zip-live" --jobs 3
    python -B tests/compat/coverage/test_preflight.py

installed-suites-summary.json 与 zip-suites-summary.json 分别保存实跑结果。
两套报告与对应的三个离线报告分别核验，另对照驱动、选项、编译参数、
C11 源码和头文件。独立安装与包中的库分别编译，不能互换其摘要。

    安装库    114dabdeb338e7403fde5af1e15dd411d41ca8cfa0f0b4ab29fe09bfbea3101e
    ZIP       adb31fb74f7d8f78067a6bc1f7a265ccd5acf3f610fa614bdbbe3f75b8d776f1
    manifest  cc62b331f2ed0ee2def0015c7f6c59db1bc756b277e56b2cea5efc73607b8554
    包内库    f3192f50d8996ac0f951df25f2fcea36196df7c865ff02b0602c7741f8d18b6b
    extra     129b87d6bfab19eaecc03720ad107de477b4102539fe669930edfe970e6f9d26
    values    5624ffee5a9a527c242cc69d0e4b9094d7ffd62ba32e8463f91653b51cefae3d

extra、values 为新生成的 fixtures.json 摘要。ZIP 逐项比对原包和实际
解压文件，并检查归档 CRC。上述三份离线报告中的语言入口仍使用固定参照，
各专项的实时参照由对应目录的 verify.py 另行生成。

2026-12-18 独立安装和 dev.20261218.8 复验

本节更新 installed-summary.json、extra-summary.json、values-summary.json、
installed-suites-summary.json 和四份 zip-*-summary.json。上一版数据仅供回溯。
两次构建均用 MSVC 14.44.35207、Windows SDK 10.0.22621.0 和 .NET SDK
10.0.403，在仓库外以同一输入快照独立构建，基准提交 3b234c8 加工作区变更。
普通安装采用 Release、BUILD_TESTING=OFF，开发包为格式 3 的 Release /MD /O2。
包内第三方声明含字符表使用的 Unicode 数据出处及许可。

两端分别通过 17 个严格入口、3 个扩展消费者、4 个值消费者和 23 组实时差分。
固定语言参照与上版相同。动态字符串消费者新增 OrdinalIgnoreCase 断言，
已重新运行 extra.py prepare。values.py 沿用上版的四组输入。
先用 local_sdk.py verify 校验原包，再用 export_zip.py 导出。检查 ZIP
的 CRC、文件名和内容后解压，逐文件比对并重新 verify。包侧报告来自解压目录。
两个来源分别按前述命令执行，并用 test_preflight.py 核对归档。

    inputs    4496a212682354240af03572ca038cb96ca66ed015f2bf1375798f76b9bf0e94
    安装库    a20f6f6424e1cf5d68bfe36d7b30c6872869c9f29bc579cd81946a668665ea00
    ZIP       277c00542e4f3b90d6f4871bbfafa7ee08dc2d3ac222c5d73025041bd64792d4
    manifest  9310eae23970be936b31b09c9ce722c2f4f180020ff524d0f7793365d4679e87
    包内库    59d62b1e8c77e9e20c04bce049dfcae9fe9d82feecc1f20abf7cb9370950de40
    extra     b0b9dccfff9e146f6ad2031560ad88a83b65810efafed67124d44497b7a3bd31
    values    5624ffee5a9a527c242cc69d0e4b9094d7ffd62ba32e8463f91653b51cefae3d

另以 ../priority/consumer.c 替换 run.py 中 compile_consumer 的默认源，
分别链接安装树和解压目录的头库，复用 ../priority/verify.py 生成的同批
Priority.dll 与 cases.tsv。每个独立运行目录只保留这两个文件和 host.exe，
环境由 run.py 的 host_environment 提供。执行 host.exe Priority.dll cases.tsv，
检查退出 0、标准错误为空、每个入口均有 PASS 行且顺序与输入一致。
两端均为 361 个入口、1805 次调用、未捕获异常 0，标准输出逐字节相同。
这项附加自检独立于上述 23 组，不生成调用轨迹，也不计为新增声明覆盖。

    DLL       0a1d4c2bf048498b51b7dd20b80b075c24ced19de0d514809f45c4b7c280b338
    cases     2e8a2c5a10e6f706e1cd0d07c8d79b768e199207ce28d0201a91dfd71a183709
    stdout    4611726fd7c5cb651d434f57039f9f70e70dd783f1e03218736538d733f59a52

2026-12-18 独立安装和 dev.20261218.9 复验

本节保留 .9 版的 Windows 自检记录。之前的记录保留为历史结果。
用 MSVC 14.44.35207、Windows SDK 10.0.22621.0、.NET SDK 10.0.403，
在仓库外对同一快照独立构建 Release 普通安装和格式 3 /MD /O2 本地开发包。
两者都关闭 BUILD_TESTING。先核对原包、ZIP 文件和 CRC，再检查解压目录中
每个文件的字节与原包一致，使用构建时单独保存的 manifest 摘要复验解压包。
固定语言、extra 和 values 沿用 .8 的输入并复查各文件及消费者摘要。
两处各通过 17 个严格语言入口、3 个扩展消费者、4 个值消费者、23 组
实时差分。已运行 test_preflight.py 核验两套报告的完整性。

    inputs    79acb1006ad758f8e1786001fc0e88744ac9ab5c3b9fa550d0a19af4484c086c
    安装库    727a2f086555a3e05cbc4e21a511cd6d36993eefacad9eb916a0660d42ec956c
    ZIP       0b1ee497c283f7c17651af2b05b33767b754c3ada838b388b31c3de8080570a2
    manifest  340e98d3c37741703cf6aa5d51d9ff677088f2f07d4ad6b03f6460b0b33f5af2
    包内库    a732bae15648af957ed31751baa2d87538dc1c46aa50cad60d1b710c584519ea
    extra     b0b9dccfff9e146f6ad2031560ad88a83b65810efafed67124d44497b7a3bd31
    values    5624ffee5a9a527c242cc69d0e4b9094d7ffd62ba32e8463f91653b51cefae3d

另用相同的 Priority.dll 和 cases.tsv 各运行 507 个入口、2535 次调用。
未捕获异常为 0，两份标准输出字节相同。独立程序集检查也使用这两个
普通消费者，另用根构建的 compat_priority.exe 采集轨迹。每个普通消费者
的 object_refs 通过 40 行并拒绝 40 行，delegate_refs 通过 15 行并拒绝 10 行，
native_ops 通过 90 行并拒绝 10 行。附加检查不计入 23 组，不累计新的成员覆盖。

    DLL       a5d35fbe7efa8e6783504ad40343f819aa9b32755df840f7856d5bc4938f634c
    cases     b5edaa7514fc365e317cfe843aa684ed04cd91fce8f5683634a54bac2f262bf3
    stdout    735c47445a96e73afc2e10f94fd16b980b74d8df02f0492781836902bb2c840a

附加检查复跑

在前述 x64 PowerShell 环境和仓库根目录，先按 ../priority/README.txt
生成可信的 $runs 和 $p。$work/install 指向本轮普通安装，$sdk 为已验证
解压目录，$manifest 取本轮独立记录的 manifest SHA256。TEMP 和 TMP
应位于仓库及两套安装目录外。命令打印并保留两个临时工作目录。

@'
from pathlib import Path
from types import SimpleNamespace
import shutil, subprocess, sys, tempfile
sys.path.insert(0, "tests/compat/typed_sdk")
import run
install, sdk, pin, rows, trace = sys.argv[1:]
probe = Path("tests/compat/priority").resolve()
controls = [SimpleNamespace(install=Path(install), package=None, sha256=None),
            SimpleNamespace(install=None, package=Path(sdk), sha256=pin)]
outputs = []
for args in controls:
    work = Path(tempfile.mkdtemp(prefix="nclr-check-")).resolve()
    print(work, flush=True)
    meta = run.compile_consumer(args, work, probe / "consumer.c")
    print(meta["inputs_sha256"])
    exe = work / "host.exe"
    isolated = work / "run"
    isolated.mkdir()
    for src in (exe, Path(rows)/"Priority.dll", Path(rows)/"cases.tsv"):
        shutil.copyfile(src, isolated/src.name)
        if run.matrix.digest(src) != run.matrix.digest(isolated/src.name):
            raise ValueError(src.name)
    result = subprocess.run([isolated/exe.name, "Priority.dll", "cases.tsv"],
        cwd=isolated, env=run.host_environment(), capture_output=True, timeout=240)
    (work/"stdout.txt").write_bytes(result.stdout)
    (work/"stderr.txt").write_bytes(result.stderr)
    result.check_returncode()
    ref = (isolated/"cases.tsv").read_text(encoding="utf-8").splitlines()
    names = ["::".join(line.split("\t")[:2]) for line in ref]
    want = ["PASS " + s + " 5" for s in names]
    n = len(names)
    want.append(f"NovaCLR priority methods={n} rows={n*5} exceptions=0")
    if not n or len(set(names)) != n or result.stderr or result.stdout.decode().splitlines() != want:
        raise ValueError(work)
    outputs.append(result.stdout)
    print(want[-1], run.matrix.digest(work/"stdout.txt"))
    for group in ("object_refs", "delegate_refs", "native_ops"):
        opts = (["--native", exe, "--trace-host", trace] if group == "native_ops"
                else ["--native", trace, "--plain", exe])
        subprocess.run([sys.executable, "-B", probe/group/"verify.py",
                        *opts, "--output", work/group], check=True, timeout=480)
if outputs[0] != outputs[1]:
    raise ValueError("different outputs")
'@ | python -X utf8 -B - "$work/install" $sdk $manifest $runs "$p/compat_priority.exe"
if ($LASTEXITCODE) { throw 'SDK priority replay failed' }

2026-12-18 独立安装和 dev.20261218.10 复验

本节保留 .10 版的 Windows 自检记录。之前的记录保留为历史结果。
用 MSVC 14.44.35207、Windows SDK 10.0.22621.0、.NET SDK 10.0.403，
在仓库外对同一快照独立构建 Release 普通安装和格式 3 /MD /O2 本地开发包。
两者都关闭 BUILD_TESTING。先核对原包、ZIP 文件和 CRC，再检查解压目录中
每个文件的字节与原包一致，使用构建时单独保存的 manifest 摘要复验解压包。
固定语言、extra 和 values 沿用 .9 的输入并复查各文件及消费者摘要。
两处各通过 17 个严格语言入口、3 个扩展消费者、4 个值消费者、23 组
实时差分。已运行 test_preflight.py 核验两套报告的完整性。

    inputs    949ffd2d60d665456efc9d527aedd83dff4e64d4060b90d26fc1497357cc54b7
    安装库    561028d1df43ccbac26fce731ff047ccb4ee5adca65df0e00da7d5d571afc959
    ZIP       feffd84c4450b911a785c222c70b855b08f35c0b16a54a0debf9e4af7fbd977f
    manifest  19d56b4076586e8d6723e0d4f0734db941394a2589c2eb4c4dffa057615fbcf6
    包内库    439c9ea20fbbb6df93fa9c1f47b37d7c2e7f474aefb92d829d2e79bd3d690dbc
    extra     b0b9dccfff9e146f6ad2031560ad88a83b65810efafed67124d44497b7a3bd31
    values    5624ffee5a9a527c242cc69d0e4b9094d7ffd62ba32e8463f91653b51cefae3d

另用相同的 Priority.dll 和 cases.tsv 各运行 507 个入口、2535 次调用。
未捕获异常为 0，两份标准输出字节相同。独立程序集检查也使用这两个
普通消费者，另用根构建的 compat_priority.exe 采集轨迹。每个普通消费者
的 object_refs 通过 40 行并拒绝 40 行，delegate_refs 通过 15 行并拒绝 10 行，
native_ops 通过 90 行并拒绝 10 行。附加检查不计入 23 组，不累计新的成员覆盖。

    DLL       a5d35fbe7efa8e6783504ad40343f819aa9b32755df840f7856d5bc4938f634c
    cases     b5edaa7514fc365e317cfe843aa684ed04cd91fce8f5683634a54bac2f262bf3
    stdout    735c47445a96e73afc2e10f94fd16b980b74d8df02f0492781836902bb2c840a

C# 14 扩展方法返回 ValueTuple 的回归

在 MSVC x64 PowerShell 中沿用 .9 的附加检查复跑命令，以本轮的安装树、
解压目录、独立保存的 manifest 摘要和同源插桩宿主执行。取打印出的两个
临时目录，按顺序分别赋给 $installClient 和 $zipClient。$work/mixed 必须
尚不存在。从仓库根运行以下命令。

    python -B tests/compat/priority/combinations/verify_mixed.py --native "$installClient/host.exe" --plain "$zipClient/host.exe" --output "$work/mixed"
    if ($LASTEXITCODE) { throw 'Mixed replay failed' }

该命令对同一份 Combinations.dll 分别调用两个普通 C11 宿主，比较
Microsoft .NET 10.0.14 参照。Release、Debug 的 mixed.tsv 逐字节相同。
本版两个宿主在两种配置下各通过 10 个方法、50 行，包含 ReturnedCopy、
ReturnedRest、TupleAndRange。另用上版保留的两个宿主对照同一输入，
这三个方法各有 5 次状态 5，其他 7 个方法通过。

最初暴露问题的 8 方法 Release 映像也单独复跑。上版两个宿主在
TupleAndRange 的 0x0600000D IL_0024 拒绝全部 5 次调用，本版两个宿主
各通过 40 行。历史映像是定位回归的独立输入，不累加为新方法覆盖。

    初始 DLL    334640db63b04cd37a54ea6ddfe6bdd6b054b74b541f657d05a5b82b2c484018
    Release     8da43036600dbfaf2d84a1a728c3494aed936271d00802954fd9a8566823caa9
    Debug       4190d3564744167b645de975de8e14acc3e61762c0479e30ef5ef51d05653433
    mixed.tsv   fccc280dfa0586e8cbfe839adccdf6c26111d08a5d4509be1ac9eea2e578029d


2026-12-18 独立安装和 dev.20261218.12 复验

本节保留 .12 版的 Windows 自检记录。
.11 候选中 generic_static_exec 的 RecText 状态为 3，组合测试的三个
ValueTuple 返回用例状态为 5。保留该批原始日志，不作为通过归档。
本节从新快照重新构建、安装、打包和运行全部验证。另取 .11 的同一份
StaticExec.dll 与 statics.txt，在新旧安装及解压包上分别链接原消费者重放。
.12 两端均与参照相同，共 19 个方法、41 行，内含 3 个预期失败。用 .11 的
Release 组合映像及其 mixed.tsv 复跑，.11 两端各拒绝 15 行，.12 两端各通过
全部 50 行。历史输入仅用于定位回归，不追加到本轮用例数量。
使用 MSVC 14.44.35207、Windows SDK 10.0.22621.0 和 .NET SDK 10.0.403。
普通安装取 Release、BUILD_TESTING=OFF，本地包另以格式 3 /MD /O2 构建。
两次输入摘要一致。原包与解压后开发包分别通过 local_sdk.py verify，
核对 ZIP 中 10 个文件的 CRC、名称、实际解压字节和清单。
每端分别通过 17 个严格入口、3 个扩展消费者、4 个值消费者和 23 组
实时差分。复用 .10 的固定参照和两组离线夹具，已核消费者及各文件摘要。

    inputs    908f1351f534e1b5279d8a365c85a4291b1348261a9427e7ca3e258100775844
    安装库    a2bb6006ce26d49c4b9cf6cadd17df016f6ccf3b3606d01562279a920dc23de2
    ZIP       80c7c9896ed1eec3e45f81d4a46cf1e203c9193b3afab17c3cc02039d5bd6acd
    manifest  aee75835c14faf6420d73c6208e85d86fef0edefb8d0ead4ef7d71d48b673ae6
    包内库    6fb11c58c97ce595c5f081c372eca6ed27e32b64f168443714b1b197ae25ca57
    extra     b0b9dccfff9e146f6ad2031560ad88a83b65810efafed67124d44497b7a3bd31
    values    5624ffee5a9a527c242cc69d0e4b9094d7ffd62ba32e8463f91653b51cefae3d

按 .9 和 .10 两节的附加检查分别复跑。每端 Priority.dll 通过 875
个入口、4375 次调用，两份标准输出字节一致。独立 object_refs、
delegate_refs、native_ops 共 145 行通过、60 行按预期拒绝。
C# 14 组合测试的 Debug 与 Release 各通过 10 个入口、50 行。

    DLL       c4d566be8265b40063ef5cbe8414d6b94f9e2b38ae41602cc37207da0ee38f00
    cases     933642dbc52b8d8c4a74235a2223d3cd553ecdb32f4a575c34e79ad5dc51a96e
    stdout    65dd44bb593c4f673a9d1873650a09c4d6f84d9366648ae2d23b0b78bedc3074

下列附加驱动使用同一次构建的插桩宿主，按 .10 步骤取得 $installClient
和 $zipClient，安装侧和解压侧分别执行。需从仓库根运行，每次使用新目录。
检查失败立即停止并保留各驱动输出。窄整数写回用两份普通宿主直接比较。

    $d = "tests/compat/priority"
    $trace = "$p/compat_priority.exe"
    python -B "$d/narrow/verify_slots.py" --native "$installClient/host.exe" --plain "$zipClient/host.exe" --output "$work/narrow"
    if ($LASTEXITCODE) { throw "Narrow slot replay failed" }
    $drivers = @{
        "delegate-open" = "$d/delegate_refs/verify_open.py"
        "async" = "$d/async_cases/verify_async.py"
        "span" = "tools/compat/coverage/span_refs.py"
    }
    foreach ($client in @($installClient, $zipClient)) {
        $hostExe = "$client/host.exe"
        python -B "$d/native_null/verify.py" --native $hostExe --trace-host $trace --output "$client/native-null"
        if ($LASTEXITCODE) { throw "Null conversion replay failed" }
        python -B "$d/assembly_bytes/verify.py" --native $hostExe --output "$client/bytehost"
        if ($LASTEXITCODE) { throw "Assembly byte replay failed" }
        foreach ($name in $drivers.Keys) {
            python -B $drivers[$name] --native $trace --plain $hostExe --output "$client/$name"
            if ($LASTEXITCODE) { throw "Failed $name" }
        }
    }

两端各验证窄整数写回 25 行、可写 Span 调用 270 行、指针空值转换
20 行、开放委托 10 行和 5 项错误签名拒绝。指针检查另拒绝 40 行非空值
及 10 行间接加载。程序集字节输入驱动的 5 行通过。
异步驱动只确认 30 个回调
结果、5 次预期异常与 45 次 Task 调用拒绝。拒绝不会计入托管实现覆盖。

早期语言的普通安装和解压包各复跑 18 个程序集、450 行。以 early10a 为参照，
输入摘要与下节一致。当前两端合并报告 early-sdk-summary.json 的 SHA256 为

    65336b9124fa07c5c4528b1507a7ffc6700d7b652696d5bd37a85581ded2b9b5

2026-12-18 独立安装和 dev.20261218.13 复验

本节保留 .13 版的 Windows 自检记录。
按 .12 的相同工具链、安装配置和开发包配置另建目录、构建及验包。
两个前缀各通过 17 个严格入口、3 个扩展消费者、4 个值消费者及 23 组
实时差分。原包与解压后开发包各通过一次 local_sdk.py verify，
ZIP 中 10 个文件逐一核对名称、CRC 与解压前后内容。

    inputs    b3126fc07a5973a6c5b4dd267b21ad78a0dbe6ccd6154a1503a82e394ff817ab
    安装库    47905d74e1e72660d5fd85019a346997b8de981529c573dbf1251a2c5fd2681d
    ZIP       4663c1f2b7a184d87076e415456933ad86e424fde3dc531e1641b4bd572f6d9e
    manifest  a938228a04ecd7671ea7b7de9acf9fb1db99c070eedea77b5afa4ccb225ba553
    包内库    9339f9ad2f36762a9632e626496095d74d880c6df295538cf99914c1ec82b4af
    extra     b0b9dccfff9e146f6ad2031560ad88a83b65810efafed67124d44497b7a3bd31
    values    5624ffee5a9a527c242cc69d0e4b9094d7ffd62ba32e8463f91653b51cefae3d

Priority.dll 在普通安装与解压包中各通过 959 个入口、4795 次调用，
标准输出逐字节一致。沿用 .12 的附加检查，各端 object_refs、delegate_refs
及 native_ops 共 145 行通过、60 行按预期拒绝。组合样本 Debug 和 Release
均为 10 个入口、50 行。窄整数写回 25 行，可写 Span 270 行，
指针空值转换 20 行及 50 行拒绝，开放委托 10 行及 5 行拒绝，程序集
字节输入 5 行。异步样本核对 30 个回调结果和 5 次预期异常。
45 次未支持的 Task 调用仍被拒绝，不能作为异步支持。

    DLL       3ed92014efdd985bea31901431bb710b34142cb4474e9837fcc87a32d8e19136
    cases     29089f80f2f902d08ea647c1564092275968cb161de12d410b0d98acbe1a197d
    stdout    d2c39b0a24987c45bcde4428b3b9e4761525ffffe7e5430dbc6c917ef12cc095

另在 .12 的附加驱动命令中，将以下三项加入 $drivers，使用相同两套
普通 C11 消费者。三个独立程序集不计入 Priority.dll 入口数。
每端 TupleRefs 通过 51 个入口、255 次调用，ValueRefs 通过 13 个入口、
65 次调用，TextRefs 通过 5 个入口、25 次调用。两套复验使用的程序集、
输入表及追踪宿主记录的调用点逐字节一致。

    "tuple" = "$d/tuple_refs/verify.py"
    "value-refs" = "$d/value_refs/verify.py"
    "text-refs" = "$d/text_refs/verify.py"

按下节命令核验早期语言。两端均通过 18 个程序集、450 行。当前
early-sdk-summary.json 的 SHA256 为

    232b21e1f3eab6c74feee099cc2a28dadf81302a30f62cb4806994525792192c

2026-12-18 独立安装和 dev.20261218.14 复验

本节保留 .14 版的 Windows 自检记录。
按 .12 的工具链和配置另建目录复跑，安装构建与差分的并行数均为 2。
两个前缀各通过 17 个严格入口、3 个扩展消费者、4 个值消费者及 23 组
实时差分。原包与解压后开发包各通过一次 local_sdk.py verify，
ZIP 中 10 个文件逐一核对名称、CRC 与解压前后内容。

    inputs    92e5dfa2c351251ebbbe21b40d5028aa14b946e8d69e8ee0fa866bb35412d98b
    安装库    a2f9ee9d8caf50893f4faa3af6f0f963ccdedcc668c9b90891bead0b7a3c6d79
    ZIP       746eca51b1ae5ea4094b432531a1436b039499f9ada48fd2f10c0949d004af11
    manifest  4b0b83475603910c15e89e9d5801dc93989aa251a5aabc0acea21a8fd815d180
    包内库    45f6764565fb7f819774426954080166d593f5434de94180c7eb3e31eb4c77f8
    extra     b0b9dccfff9e146f6ad2031560ad88a83b65810efafed67124d44497b7a3bd31
    values    5624ffee5a9a527c242cc69d0e4b9094d7ffd62ba32e8463f91653b51cefae3d

Priority.dll 在普通安装与解压包中各通过 1094 个入口、5470 次调用，
标准输出逐字节一致。沿用 .12 的附加检查，各端 object_refs、delegate_refs
及 native_ops 共 145 行通过、60 行按预期拒绝。组合样本 Debug 和 Release
均为 10 个入口、50 行。窄整数写回 25 行，可写 Span 270 行，
指针空值转换 20 行及 50 行拒绝，开放委托 10 行及 5 行拒绝，程序集
字节输入 5 行。异步样本核对 30 个回调结果和 5 次预期异常。
45 次未支持的 Task 调用仍被拒绝，不能作为异步支持。

    DLL       95a45fe72843963828c39f7ae61e0c10628d465c700e6e8903fda693e164f3a3
    cases     bc7324eda7da534a8bad4754d0559caec93c1d81d9cc6a8f7b8daa47afc2929f
    stdout    f0e6c8b5ee0f905d8318405f1743ef1e02e7f2d8fc39fded4a2d390549ae980a

在 .13 的 $drivers 中再加入以下一项。四个独立程序集不计入
Priority.dll 入口数。每端 TupleRefs 通过 51 个入口、255 次调用，
ValueRefs 通过 16 个入口、80 次调用，TextRefs 通过 9 个入口、45 次调用，
MemoryRefs 通过 12 个入口、60 次调用。两套复验使用的程序集、
输入表及追踪宿主记录的调用点逐字节一致。

    "memory-refs" = "$d/memory_refs/verify.py"

按 ../priority/literals/README.txt 准备 $surface，在 .12 的两个普通宿主
循环中执行下列命令。两套各通过 5577 个内联常量、27885 次调用，
Inline.dll、fields.tsv 和 cases.tsv 内容一致。只验证编译器内联值，
不计入运行时直接字段访问覆盖。

    python -B "$d/literals/verify.py" --surface $surface --native $trace --plain $hostExe --output "$client/literals"
    if ($LASTEXITCODE) { throw "Literal replay failed" }

按下节命令核验早期语言。两端均通过 18 个程序集、450 行。当前
early-sdk-summary.json 的 SHA256 为

    9c4f0ec44282f9539a840d76a1f55081ad9142c80670dbbadd29acd975190c18

2026-12-18 独立安装和 dev.20261218.15 复验

本节保留 .15 版的 Windows 自检记录。
按 .12 的工具链和配置另建目录复跑，安装构建与差分的并行数均为 2。
两个前缀各通过 17 个严格入口、3 个扩展消费者、4 个值消费者及 23 组
实时差分。原包与解压后开发包各通过一次 local_sdk.py verify，
ZIP 中 10 个文件逐一核对名称、CRC 与解压前后内容。

    inputs    eee3b03818f8b713f11a8fc8e464d249275c54c3903899a581ee1d141a1ad23a
    安装库    c07082529e9901f39aed8cb9b276572829a4446975326289acb03ec97b66611e
    ZIP       0ce74aded280f8881ec599f23a68acf3d65d5e2e656f45cc0d0a199ce6af3a69
    manifest  8d457cc3998e720126b8e1dc335128658346fb5f1e3f579dd7b8e57ffa74da7a
    包内库    3e9fd0cf953baab133d1fa7d3531e68ee030899603b39fc70eee0f42a2d34b0a
    extra     b0b9dccfff9e146f6ad2031560ad88a83b65810efafed67124d44497b7a3bd31
    values    5624ffee5a9a527c242cc69d0e4b9094d7ffd62ba32e8463f91653b51cefae3d

Priority.dll 在普通安装与解压包中各通过 1164 个入口、5820 次调用，
标准输出逐字节一致。沿用 .12 的附加检查，各端 object_refs、delegate_refs
及 native_ops 共 145 行通过、60 行按预期拒绝。组合样本 Debug 和 Release
均为 10 个入口、50 行。窄整数写回 25 行，可写 Span 270 行，
指针空值转换 20 行及 50 行拒绝，开放委托 10 行及 5 行拒绝，程序集
字节输入 5 行。异步样本核对 30 个回调结果和 5 次预期异常。
45 次未支持的 Task 调用仍被拒绝，不能作为异步支持。

    DLL       c622eabca34a7353151ee806638ee1709ab8918ced01755222ebffbff093420d
    cases     591b2c83260138ccdd3e6bc190b33e3be8862734ef70bb403cc437a539461330
    stdout    cf79c400bd9b49e5d8efaec3856698dfa5ae32ff94a672f0bf96418dd05d7f33

在 .14 的 $drivers 中再加入以下五项。每端 DynamicRefs 通过 26 个入口、
130 次调用，ExceptionRefs 通过 4 个入口、20 次调用，AttributeRefs 通过
2 个入口、10 次调用，BinderRefs 通过 1 个入口、5 次调用。连同 .14 的
TupleRefs、ValueRefs、TextRefs 和 MemoryRefs，八个程序集共通过
121 个入口、605 次调用。两套复验使用的程序集、
输入表及追踪宿主记录的调用点逐字节一致。这些数不计入 Priority.dll。

    "dynamic-refs" = "$d/dynamic_refs/verify.py"
    "exception-refs" = "$d/exception_refs/verify.py"
    "attribute-refs" = "$d/attribute_refs/verify.py"
    "binder-refs" = "$d/binder_refs/verify.py"
    "vararg" = "$d/vararg_frames/verify.py"

变参帧另按 ../priority/vararg_frames/README.txt 复验。使用 .14 对应的
追踪宿主及两套 .14 普通宿主，加 --expect-unsupported 核对每套 5 次变参
调用拒绝和 5 次后续控制调用成功。切换到 .15 的追踪宿主与两套普通宿主，
省略该选项，变参及控制调用各 5 次均成功，四轮输入逐字节一致。

    Varargs.dll   5898732238255443309e92c1158df50cbf19626a165f43bd00fc455df64c25cf

按 ../priority/literals/README.txt 准备 $surface，在 .12 的两个普通宿主
循环中执行下列命令。两套各通过 5577 个内联常量、27885 次调用，
Inline.dll、fields.tsv 和 cases.tsv 内容一致。只验证编译器内联值，
不计入运行时直接字段访问覆盖。

    python -B "$d/literals/verify.py" --surface $surface --native $trace --plain $hostExe --output "$client/literals"
    if ($LASTEXITCODE) { throw "Literal replay failed" }

按下节命令核验早期语言。两端均通过 18 个程序集、450 行。当前
early-sdk-summary.json 的 SHA256 为

    4c96161fa677ca03c8953c4d3502a0f40f3f70fdb23280863144e99e8f708379

2026-12-18 独立安装和 dev.20261218.16 复验

本节保留 .16 版的 Windows 自检记录。重放本节的异步及 Interop16 历史拒绝时，给两个驱动分别加 --baseline。受保护委托需使用 .16 对应驱动。
按 .12 的工具链和配置另建目录复跑，安装构建与差分的并行数均为 2。
两个前缀各通过 17 个严格入口、3 个扩展消费者、4 个值消费者及 23 组
实时差分。原包与解压后开发包各通过一次 local_sdk.py verify，
ZIP 中 10 个文件逐一核对名称、CRC 与解压前后内容。

    inputs    909ac1edbbfb82f34e6692d463067e8fe2fe0733b9b57b24131f7fa18c7caec4
    catalog   d1d4a7ed98202100a08cada5bd8f0448ba5e0f4335f05af3f90c0d9dd3420434
    安装库    d6c021a799534294ae9c157a3e82badaa0df8cfa1802b972a31c719f969a8bc3
    ZIP       43bc9ac9f9fa2efa0a8d72d4e5b085ee67876625f7863811373486766a7f8334
    manifest  b6a2317b74d8c1e9c4a501e9966943ef3e8fe52975e883dfb85a99a945a3e80e
    包内库    2fc9849c53485a5f8b5c6a60d0cb2f04d14975c8b1e96ba17d1115aa4d7a62fe
    extra     b0b9dccfff9e146f6ad2031560ad88a83b65810efafed67124d44497b7a3bd31
    values    5624ffee5a9a527c242cc69d0e4b9094d7ffd62ba32e8463f91653b51cefae3d

Priority.dll 在普通安装与解压包中各通过 1235 个入口、6175 次调用，
标准输出逐字节一致。沿用 .12 的附加检查，各端 object_refs、delegate_refs
及 native_ops 共 145 行通过、60 行按预期拒绝。组合样本 Debug 和 Release
均为 10 个入口、50 行。窄整数写回 25 行，可写 Span 270 行，
指针空值转换 20 行及 50 行拒绝，开放委托 10 行及 5 行拒绝，程序集
字节输入 5 行。异步样本核对 30 个回调结果和 5 次预期异常。
45 次未支持的 Task 调用仍被拒绝，不能作为异步支持。

    DLL       2b41db9dd4aeca8e4fcce3b78cff3fa629cc63512fc5cc363bd6577ec146f159
    cases     30243dd5727f52aaa74a0ec657f43c75b972c4d0ea788d734c0bb31cb1446dcd
    stdout    b6c5bcba8eda6c0077e766bf0cc662848091fccd04ce85d1ca04abcb3bc1ee26

上面的 catalog 为 src/vm/typed/literal_catalog.inc 的摘要。源码快照
包含该表和 char_data.inc。按 .15 的 $drivers 重放八个程序集，每端
通过 121 个入口、605 次调用。活动变参及其控制组分别通过 5 次调用。
再将以下六项加入 $drivers，均使用对应安装或解压包编译出的普通宿主，
另配同一份追踪宿主。下列结果按每套统计，均未加进 Priority.dll 入口。

    "literal_access" = "$d/literal_access/verify.py"
    "domain_refs" = "$d/domain_refs/verify.py"
    "search_refs" = "$d/search_refs/verify.py"
    "base_refs" = "$d/base_refs/verify.py"
    "delegate_protected" = "$d/delegate_protected/verify.py"
    "interop16" = "$d/interop16/verify.py"

- LiteralAccess 的 46 个外部常量共 230 次反射返回正确值。本地常量及
  String.Empty 控制各通过 5 行。LiteralLoads 中 230 次加载无静态存储
  的常量，均由调用方法捕获 MissingFieldException。按 .15 的内联常量
  命令另测 5577 个内联值、27885 行。三组结果分开计算。
- DomainRefs 的覆盖方法与槽位控制各通过 10 行。SearchRefs 通过 10 行。
  BaseRefs 的合法调用通过 10 行，无关调用者被拒绝 10 行。受保护委托
  序列化通过 10 行，按预期拒绝 20 行分派和签名变体及 55 行访问变体。
- Interop16 的 Release 和 Debug 各通过 11 个入口、55 行。每种配置
  另有 15 行预期拒绝与 5 行恢复验证。

按下节命令核验早期语言。两端均通过 18 个程序集、450 行。当前
early-sdk-summary.json 的 SHA256 为

    21b5e5a6ed42ef14ef7c0cee061f7973ebdfd2fd38fc10d93507dd42c7cc77e0

2026-12-18 独立安装和 dev.20261218.17 复验

本节保留 .17 版的 Windows 自检记录。重放本节的异步历史结果时传入 --b17。
按 .12 的工具链和配置另建目录复跑，安装构建与差分的并行数均为 2。
两个前缀各通过 17 个严格入口、3 个扩展消费者、4 个值消费者及 23 组
实时差分。原包与解压后开发包各通过一次 local_sdk.py verify，
ZIP 中 10 个文件逐一核对名称、CRC 与解压前后内容。

    inputs    fd2daa0d22e2d43e2890d0017ff4bfd0d0115a136e08a64d03da7b55ba8fdc2c
    catalog   d1d4a7ed98202100a08cada5bd8f0448ba5e0f4335f05af3f90c0d9dd3420434
    text      0115bc2401e951599c85de26be089c6790a0d0931b829e90e43f80c302826ca6
    安装库    75823b517735e70da1cf15f7d481b216ee31499880ce5dc1ef01ef3806aa9e6e
    ZIP       dc63d272de9fe2b72759941d4287d9cae4b39a8eb01b9c0a2e8143e3866b4286
    manifest  81210a7e802756b530e6a5e8a5e375bc74a4c452dd530f0098d1edebe4c5ccdb
    包内库    d3644a5a9b625ef4a706a48d109860036e47d475f7d3f85eb031819f219ee592
    extra     b0b9dccfff9e146f6ad2031560ad88a83b65810efafed67124d44497b7a3bd31
    values    5624ffee5a9a527c242cc69d0e4b9094d7ffd62ba32e8463f91653b51cefae3d

Priority.dll 在普通安装与解压包中各通过 1374 个入口、6870 次调用，
标准输出逐字节一致。沿用 .12 的附加检查，各端 object_refs、delegate_refs
及 native_ops 共 145 行通过、60 行按预期拒绝。组合样本 Debug 和 Release
均为 10 个入口、50 行。窄整数写回 25 行，可写 Span 270 行，
指针空值转换 20 行及 50 行拒绝，开放委托 10 行及 5 行拒绝，程序集
字节输入 5 行。异步样本核对 30 个回调结果、30 个已完成任务的结果
和 5 次预期异常。其余 15 次 Task 调用仍被拒绝，不计入通过行数。

    DLL       1969ab71130388c682b7466b670634daf42beab2182236a6d5d5bdc82796a4b2
    cases     a2c89499ade23cbb846f5da1c49faa58890c76c9f13a575c22f46b2e569f5ed2
    stdout    3604c860c2054480b7a29677052bb2b2e8e9c22626d7bddf25af8347de7b951f

上面的 catalog 和 text 分别为 src/vm/typed/ 下 literal_catalog.inc 和
literal_catalog_text.inc 的摘要。快照包含这两个文件和 char_data.inc。
按 .15 的 $drivers 重放八个程序集，每端
通过 121 个入口、605 次调用。活动变参及其控制组分别通过 5 次调用。
再将以下七项加入 $drivers，均使用对应安装或解压包编译出的普通宿主，
另配同一份追踪宿主。下列结果按每套统计，均未加进 Priority.dll 入口。

    "date_refs" = "$d/date_refs/verify.py"
    "literal_access" = "$d/literal_access/verify.py"
    "domain_refs" = "$d/domain_refs/verify.py"
    "search_refs" = "$d/search_refs/verify.py"
    "base_refs" = "$d/base_refs/verify.py"
    "delegate_protected" = "$d/delegate_protected/verify.py"
    "interop16" = "$d/interop16/verify.py"

- LiteralAccess 的 46 个外部常量共 230 次反射返回正确值。本地常量及
  String.Empty 控制各通过 5 行。LiteralLoads 中 230 次加载无静态存储
  的常量，均由调用方法捕获 MissingFieldException。按 .15 的内联常量
  命令另测 5577 个内联值、27885 行。三组结果分开计算。
- DateRefs 通过 5 行。DomainRefs 的覆盖方法与槽位控制各通过 10 行。
  SearchRefs 通过 10 行。
  BaseRefs 的合法调用通过 10 行，无关调用者被拒绝 10 行。受保护委托
  序列化通过 10 行，授权和访问错误各验证 55 行，混合验证通过 5 行。
  另按预期拒绝 20 行分派和签名变体。
- Interop16 的 Release 和 Debug 各通过 11 个入口、55 行。每种配置
  另通过 BooleanArgument 的 5 行和恢复控制 5 行，仍有 10 行预期拒绝。

另按 ../priority/catalog_access/README.txt 生成同一批 .NET 10.0.14 参照，
两套安装宿主逐批重放已校验摘要的 DLL 和 cases.tsv，分别与参照和
主构建两宿主逐行比对。每端 105 个批次，3997 个字段，
反射与捕获异常各 19985 行。99925 条调用记录来自主构建追踪宿主，
不重复计算。下列摘要依次对应主构建与两套安装的常量复验报告。

    catalog17     02b9e3eccbf9a890106565ad230b4f62ea1e338a13ce14893a692cabc2d03b91
    catalog-pair  d15d32ede48432ae878a106fbdb7a2b782be7e3090e8fb8b94d5387bf8fa82b2

独立复验时可将以下命令加入 .12 的两个普通宿主循环。

    python -B "$d/catalog_access/verify.py" --native $trace --plain $hostExe --output "$client/catalog_access"
    if ($LASTEXITCODE) { throw "Catalog replay failed" }

按下节命令核验早期语言。两端均通过 18 个程序集、450 行。当前
early-sdk-summary.json 的 SHA256 为

    7d9b43da5dcb987ac233970a8297d54b23358b1248e7c39c4a40323d284fa491

2026-12-18 独立安装和 dev.20261218.18 复验

本节保留 .18 版的 Windows 自检记录。重放本节的异步历史结果时传入 --b18。
首批构建时 Wasm 工具链不支持浮点 from_chars。修订 convert_value.cpp 后，
从新的 255 文件快照重新构建 Windows 两套安装。首批包不用于本节验收。
按 .12 的工具链和配置另建目录复跑，安装构建与差分的并行数均为 2。
两个前缀各通过 17 个严格入口、3 个扩展消费者、4 个值消费者及 23 组
实时差分。原包与解压后开发包各通过一次 local_sdk.py verify，
ZIP 中 10 个文件逐一核对名称、CRC 与解压前后内容。

    inputs    68bd721bcad1d7e82f01e02d7140d1eeb630169d0250bffbdbb5f4f3d2b5921c
    catalog   d1d4a7ed98202100a08cada5bd8f0448ba5e0f4335f05af3f90c0d9dd3420434
    text      0115bc2401e951599c85de26be089c6790a0d0931b829e90e43f80c302826ca6
    enum      437f891d2dd19836e5b67aff6eb1bcab8018ee9febf271e4db961b60d73afd72
    安装库    f2c621ca9a415c1e44cfd950d9b6ceedbc463c0172c44eae6d4d155d628d62d4
    ZIP       ed05c6efc6d46da7c241920aacd42529338fb26194faf1d0ee235b3cd58bf7ea
    manifest  1cb17fb9680afdeb1bc7ad8400bb5ef079385c460197211a09cbc3e9d7a766fd
    包内库    711f5ca7d225951afef31ca51a7c155bfc6a63c1322034bdbeb6d65832b5ea0c
    extra     b0b9dccfff9e146f6ad2031560ad88a83b65810efafed67124d44497b7a3bd31
    values    5624ffee5a9a527c242cc69d0e4b9094d7ffd62ba32e8463f91653b51cefae3d

Priority.dll 在普通安装与解压包中各通过 1469 个入口、7345 次调用，
标准输出逐字节一致。沿用 .12 的附加检查，各端 object_refs、delegate_refs
及 native_ops 共 145 行通过、60 行按预期拒绝。组合样本 Debug 和 Release
均为 10 个入口、50 行。窄整数写回 25 行，可写 Span 270 行，
指针空值转换 20 行及 50 行拒绝，开放委托 10 行及 5 行拒绝，程序集
字节输入 5 行。异步样本核对 30 个回调结果、40 个已完成任务的结果
和 5 次预期异常。其余 5 次 Task 调用仍被拒绝，不计入通过行数。

    DLL       fc9f6aabd1064118207894862b38f89e79bae6d4e900d7cc585793ebf0dcb9d6
    cases     37dc91298891e0b7c2e93e48b0e9152cb56bfe6557899ea7909b676386e8f602
    stdout    9a286c2c64c4e7449cc66494e92831bdb51ee201b5c492b297b56e9168852427

catalog、text、enum 分别对应 src/vm/typed/ 下的 literal_catalog.inc、
literal_catalog_text.inc、literal_catalog_enum.inc。快照还包含 char_data.inc。
按 .15 的 $drivers 重放八个程序集，每端
通过 121 个入口、605 次调用。活动变参及其控制组分别通过 5 次调用。
再将以下七项加入 $drivers，均使用对应安装或解压包编译出的普通宿主，
另配同一份追踪宿主。下列结果按每套统计，均未加进 Priority.dll 入口。

    "date_refs" = "$d/date_refs/verify.py"
    "literal_access" = "$d/literal_access/verify.py"
    "domain_refs" = "$d/domain_refs/verify.py"
    "search_refs" = "$d/search_refs/verify.py"
    "base_refs" = "$d/base_refs/verify.py"
    "delegate_protected" = "$d/delegate_protected/verify.py"
    "interop16" = "$d/interop16/verify.py"

- LiteralAccess 的 46 个外部常量共 230 次反射返回正确值。本地常量及
  String.Empty 控制各通过 5 行。LiteralLoads 中 230 次加载无静态存储
  的常量，均由调用方法捕获 MissingFieldException。按 .15 的内联常量
  命令另测 5577 个内联值、27885 行。三组结果分开计算。
- DateRefs 通过 5 行。DomainRefs 的覆盖方法与槽位控制各通过 10 行。
  SearchRefs 通过 10 行。
  BaseRefs 的合法调用通过 10 行，无关调用者被拒绝 10 行。受保护委托
  序列化通过 10 行，授权和访问错误各验证 55 行，混合验证通过 5 行。
  另按预期拒绝 20 行分派和签名变体。
- Interop16 的 Release 和 Debug 各通过 11 个入口、55 行。每种配置
  另通过 BooleanArgument 的 5 行和恢复控制 5 行，仍有 10 行预期拒绝。

另按 ../priority/catalog_access/README.txt 生成同一批 .NET 10.0.14 参照，
两套新安装宿主逐批重放此前 catalog18 已校验摘要的 DLL 和 cases.tsv，
分别与参照和原 b18 两宿主逐行比对。每端 105 个批次，3997 个字段，
反射与捕获异常各 19985 行。99925 条调用记录来自修订前 b18 的追踪宿主，
不重复计算。下列摘要依次对应主构建与两套安装的常量复验报告。

    catalog18     f9f0b5aea43be19e96aab06d408e50d1c4e06dc38910f0aa5626258bd759e7b3
    catalog-pair  3d2c92632f91c324cbe2f0456e3a64625841de6f98f1abef5968c3866e7e007e

独立复验时可将以下命令加入 .12 的两个普通宿主循环。

    python -B "$d/catalog_access/verify.py" --native $trace --plain $hostExe --output "$client/catalog_access"
    if ($LASTEXITCODE) { throw "Catalog replay failed" }

合同诊断复验仅在 NovaCLR 子进程内执行。两套普通宿主和同版追踪宿主
各复用已核验的 ContractRefs.dll、cases.tsv，监听器抛出路径通过 5 行。
追踪宿主输出与原始 raw.tsv 逐字节一致。不得直接运行该 DLL 或在
其他 CLR 内执行。验证前核对下列受信输入的 SHA256。

    ContractRefs.dll  44784215ccc265f9025b5c88866d92d0d69fc196fcbc82ef317f28419b7972ef
    cases.tsv         60d1884645d375d1a7440758b637874aae228eef27a4e260b4c86c3d68cdbd92
    raw.tsv           d0a3345cc55bbdf666a75504760c315a44ec13c7043c3c95bbf42296226e681c
    合同复验报告      d7fedf1a91b022cf35410168c117b413fc387bac78630f8323d5ab5806425dfd

用每一套编译出的 host.exe 的逐字节副本 priority_plain.exe 作为 $plain，
同版 compat_priority.exe 为 $trace。将上述 DLL 和 cases.tsv 复制到
新目录，在该目录单独运行以下两个原生进程，标准输出应依次为
PASS ContractCases::ListenerFailure 5 和 NovaCLR priority methods=1 rows=5 exceptions=0，
退出码 0，无错误输出。追踪文件名应使用新的路径。

    & $plain ContractRefs.dll cases.tsv
    & $trace ContractRefs.dll cases.tsv replay.tsv

回到仓库根目录，另用以下命令检查终止路径。脚本只用 dotnet 编译
ContractGuard 类库，由 NovaCLR 执行。各端 10 次按预期返回状态 5，
同一上下文中的 10 次恢复调用通过。

    python -B tests/compat/priority/contract_rejection/verify.py --native $trace --plain $plain --output "$client/contract_rejection"

按下节命令核验早期语言。两端均通过 18 个程序集、450 行。当前
early-sdk-summary.json 的 SHA256 为

    8d9c4c16e5befe70a0e3289599332ca818fd3cede3957c9687dfccf608699208

2026-12-18 独立安装和 dev.20261218.19 复验

本节保留 .19 版的 Windows 自检记录。复验 delegate_refs 和 delegate_protected 时，分别给 verify.py 传入 --b19。
Windows 两套安装均来自同一批 260 个源码文件。
按 .12 的工具链和配置另建目录复跑，安装构建与差分的并行数均为 2。
两个前缀各通过 17 个严格入口、3 个扩展消费者、4 个值消费者及 23 组
实时差分。原包与解压后开发包各通过一次 local_sdk.py verify，
ZIP 中 10 个文件逐一核对名称、CRC 与解压前后内容。

    inputs    3d6efcf3ed6743c19fb859378f5b856362e6781daa0f7eeefdfe69bdebb7d97b
    catalog   d1d4a7ed98202100a08cada5bd8f0448ba5e0f4335f05af3f90c0d9dd3420434
    text      0115bc2401e951599c85de26be089c6790a0d0931b829e90e43f80c302826ca6
    enum      437f891d2dd19836e5b67aff6eb1bcab8018ee9febf271e4db961b60d73afd72
    wide      d1dbfcb37338898bcb4a2258e6f406c76eebbddfc82595cb0465bd35a35123f4
    安装库    45e9998b0ee39ac781846fc46ee2dd88f2d34fae2a732688ae51fb7ed91e887f
    ZIP       2e7a8eb4c8b2b4b765a6ac535259f6d9dc85cc565edfd1ea38c09059439884cd
    manifest  1c7efc8186428ccbd436bb32c41b6145c3bfeddf84a9f383aa4aab37508868af
    包内库    1e7ef03e763b02784cc19975cd4d138cd2cdca12d70faac30acc7e76f7fd98a9
    extra     b0b9dccfff9e146f6ad2031560ad88a83b65810efafed67124d44497b7a3bd31
    values    5624ffee5a9a527c242cc69d0e4b9094d7ffd62ba32e8463f91653b51cefae3d

Priority.dll 在普通安装与解压包中各通过 1567 个入口、7835 次调用，
标准输出逐字节一致。沿用 .12 的附加检查，各端 object_refs、delegate_refs
及 native_ops 共 145 行通过、60 行按预期拒绝。组合样本 Debug 和 Release
均为 10 个入口、50 行。窄整数写回 25 行，可写 Span 270 行，
指针空值转换 20 行及 50 行拒绝，开放委托 10 行及 5 行拒绝，程序集
字节输入 5 行。异步样本核对 30 个回调结果、45 个任务结果与 5 次预期异常。
单独执行以下固定输入，两个安装宿主各自与同版追踪宿主核对数值、
异常、控制流和错误诊断。

- async_cases 的 Suspend 通过 5 行，已包含在 45 个任务结果中。
  在单独的阻塞组，Result、Await、Configured、Wait 各返回 5 次
  状态 5。先建任务源，再拒绝阻塞当前调用。
- async_depth 通过 9 个入口共 45 行，包含单链 1024 次等待和
  另一条链的 256 次回调。另有 5 次操作未完成即离开调用，均按预期拒绝。
- decimal_refs 的 Zero、One、MinusOne、MaxValue、MinValue 均通过
  5 行，追踪记录为 25 次字段加载与 25 次 GetBits。

本节复用经校验的 async19、depth19、dec19、contract19、reject19
固定输入。下列摘要对应重放报告和各组的原始程序集。拒绝行仅由
NovaCLR 执行，不计作通过。不得在微软运行时执行可能阻塞或终止的负例。

    异步和十进制    9fdc1afb2cc006c8880501ecc0baf754bf34e8b4cf405612cd55c5a2d2996351
    AsyncCases.dll  88c715f6ddb67ce5ace96aaa3587ae7974687efe58d857af192c320cfebd6793
    阻塞 Priority   eff5955662dab5421fbeb04356623f0788ccc70c5e7418163d0da3d603d5164c
    AsyncDepth.dll  534cfa807b9a3f3e95633af866a6b52ce003f9bce0512c6c473e796b04f72e7c
    DecimalRefs.dll 2b8904cbd22ed49a12225c428ecb4736f9fb225f94dc32d3235c96e570f4ff66
    ContractGuard   f155412c2b9f838912d6b778220b7c490e636d2f5c833500e9d58970b40f3ce6

复验上述固定输入时先用第一项摘要核对 async-depth-decimal.json，
用其中 source 的 SHA256 核对同批输入。每组新建空目录，复制指定的
DLL 和 TSV，保留原始文件名。阻塞组的 Priority.dll 在
async19/blocked/build/bin/Priority/release 中，不能混用下方主程序集。
将 $plain 指向当前安装包编译出的 host.exe，$trace 指向同版的
compat_priority.exe。在对应目录分别运行两个宿主，标准输出、错误输出和
退出码应一致。追踪文件单独保存，与 source 中同组的原始轨迹逐字节比对。

    & $plain $dllName $rowsName
    & $trace $dllName $rowsName replay.tsv

    DLL              行输入          退出码    同组原始轨迹
    AsyncCases.dll   callbacks.tsv       0    仅核对 75 次返回
    AsyncCases.dll   all.tsv             1    raw.tsv
    Priority.dll     blocked.tsv         1    trace.tsv
    AsyncDepth.dll   cases.tsv           0    raw.tsv
    AsyncDepth.dll   pending.tsv         1    pending-raw.tsv
    DecimalRefs.dll  cases.tsv           0    raw.tsv

callbacks.tsv 不传追踪输出路径。all.tsv 退出码 1 对应 5 次状态 6，
其余非零退出均对应状态 5，须核对具体错误和拒绝行数。

主程序集及参照的 SHA256 为

    DLL       9facb799a9f395e8a542226ba8ec3bf6410096bde35e44fdbe36b3f2bfd6288c
    cases     332ca018576df9f51b2b0f9325b099d991e50e35b41355aa315908539201f409
    stdout    d9f4ee2b4e8adaf872601f79b6cd9c98794bbad7ebda20df0c66d7100df53fad

catalog、text、enum、wide 分别对应 src/vm/typed/ 下的 literal_catalog.inc、
literal_catalog_text.inc、literal_catalog_enum.inc 和 literal_catalog_wide.inc。
快照还包含 char_data.inc。
按 .15 的 $drivers 重放八个程序集，每端
通过 121 个入口、605 次调用。活动变参及其控制组分别通过 5 次调用。
再将以下七项加入 $drivers，均使用对应安装或解压包编译出的普通宿主，
另配同一份追踪宿主。下列结果按每套统计，均未加进 Priority.dll 入口。

    "date_refs" = "$d/date_refs/verify.py"
    "literal_access" = "$d/literal_access/verify.py"
    "domain_refs" = "$d/domain_refs/verify.py"
    "search_refs" = "$d/search_refs/verify.py"
    "base_refs" = "$d/base_refs/verify.py"
    "delegate_protected" = "$d/delegate_protected/verify.py"
    "interop16" = "$d/interop16/verify.py"

- LiteralAccess 的 46 个外部常量共 230 次反射返回正确值。本地常量及
  String.Empty 控制各通过 5 行。LiteralLoads 中 230 次加载无静态存储
  的常量，均由调用方法捕获 MissingFieldException。按 .15 的内联常量
  命令另测 5577 个内联值、27885 行。三组结果分开计算。
- DateRefs 通过 5 行。DomainRefs 的覆盖方法与槽位控制各通过 10 行。
  SearchRefs 通过 10 行。
  BaseRefs 的合法调用通过 10 行，无关调用者被拒绝 10 行。受保护委托
  序列化通过 10 行，授权和访问错误各验证 55 行，混合验证通过 5 行。
  另按预期拒绝 20 行分派和签名变体。
- Interop16 的 Release 和 Debug 各通过 11 个入口、55 行。每种配置
  另通过 BooleanArgument 的 5 行和恢复控制 5 行，仍有 10 行预期拒绝。

另按 ../priority/catalog_access/README.txt 生成同一批 .NET 10.0.14 参照，
两套新安装宿主逐批重放此前 catalog19 已校验摘要的 DLL 和 cases.tsv，
分别与参照和 b19 两宿主逐行比对。每端 105 个批次，3997 个字段，
反射与捕获异常各 19985 行。99925 条调用记录来自 b19 的追踪宿主，
不重复计算。下列摘要依次对应主构建与两套安装的常量复验报告。

    catalog19     5152b0a5122126eaa45529ebffa719059461aabdb6e01daab1283b6f3d0b90d8
    catalog-pair  35b346ba6af2a7bbed3d0db3fd00293c11351db06b9210f435be9de5bb84944d

独立复验时可将以下命令加入 .12 的两个普通宿主循环。

    python -B "$d/catalog_access/verify.py" --native $trace --plain $hostExe --output "$client/catalog_access"
    if ($LASTEXITCODE) { throw "Catalog replay failed" }

合同诊断复验仅在 NovaCLR 子进程内执行。两套普通宿主和同版追踪宿主
各复用已核验的 ContractRefs.dll、cases.tsv，监听器抛出路径通过 5 行。
追踪宿主输出与原始 raw.tsv 逐字节一致。不得直接运行该 DLL 或在
其他 CLR 内执行。验证前核对下列受信输入的 SHA256。

    ContractRefs.dll  44784215ccc265f9025b5c88866d92d0d69fc196fcbc82ef317f28419b7972ef
    cases.tsv         60d1884645d375d1a7440758b637874aae228eef27a4e260b4c86c3d68cdbd92
    raw.tsv           d0a3345cc55bbdf666a75504760c315a44ec13c7043c3c95bbf42296226e681c
    合同复验报告      35ab33b01921a3f5db273fd220e7def53916ba4ff8f7bface4ae353dabf7a823

用每一套编译出的 host.exe 的逐字节副本 priority_plain.exe 作为 $plain，
同版 compat_priority.exe 为 $trace。将上述 DLL 和 cases.tsv 复制到
新目录，在该目录单独运行以下两个原生进程，标准输出应依次为
PASS ContractCases::ListenerFailure 5 和 NovaCLR priority methods=1 rows=5 exceptions=0，
退出码 0，无错误输出。追踪文件名应使用新的路径。

    & $plain ContractRefs.dll cases.tsv
    & $trace ContractRefs.dll cases.tsv replay.tsv

本轮直接重放已核验的 ContractGuard.dll 和 checks.tsv。独立复验时回到
仓库根目录，以下命令只用 dotnet 编译类库，再由 NovaCLR 执行。
各端 10 次按预期返回状态 5，
同一上下文中的 10 次恢复调用通过。

    python -B tests/compat/priority/contract_rejection/verify.py --native $trace --plain $plain --output "$client/contract_rejection"

按下节命令核验早期语言。两端均通过 18 个程序集、450 行。当前
early-sdk-summary.json 的 SHA256 为

    8f3a3711c5a51d7f24e05d67dabb96da1b39c20572eee6622b829566b13d6808

2026-12-18 独立安装和 dev.20261218.20 复验

本节保留 .20 版的 Windows 自检记录。复验 interop16/verify.py 时传入 --b20。
采用 .12 的工具和命令，在新的两个前缀安装同一批 263 个源码文件。
构建与差分各用两个并行作业。Windows x64 普通安装和解压后开发包各通过
17 个严格入口、3 个扩展消费者、4 个值消费者与 23 组实时差分。
打包后和解压后均运行 local_sdk.py verify。核对 ZIP 的 10 个条目、
CRC 和全部文件内容。下列摘要均使用 SHA256。

    inputs    bc0d990377b389e9f4a3922fa7ba47c9e74e2a6e4c2c724f7f1a5b62afae3bf1
    catalog   d1d4a7ed98202100a08cada5bd8f0448ba5e0f4335f05af3f90c0d9dd3420434
    text      0115bc2401e951599c85de26be089c6790a0d0931b829e90e43f80c302826ca6
    enum      437f891d2dd19836e5b67aff6eb1bcab8018ee9febf271e4db961b60d73afd72
    wide      d1dbfcb37338898bcb4a2258e6f406c76eebbddfc82595cb0465bd35a35123f4
    integral  3980f17ea06ff4accf81f80ec80343ece89da0b4dad875794884ca6efa7360a9
    安装库    a02655765e136b67ff4a17547ce0354cdd416346f2aea3bea87528f0d6ffbadf
    ZIP       7c389dfe7effa60506008338a436dbd0e3b6d24234462a0cc669035cd8b3fc91
    manifest  21ff54038f75a2999a1d9975e72a4a586a6516e29d15225ed085f3855d44ff75
    包内库    b2020c4e13f2b6b6f7e897b08a98a7a7480fc7e279aea2cde632aba7298c73ff
    extra     b0b9dccfff9e146f6ad2031560ad88a83b65810efafed67124d44497b7a3bd31
    values    5624ffee5a9a527c242cc69d0e4b9094d7ffd62ba32e8463f91653b51cefae3d

integral 对应 src/vm/typed/literal_catalog_integral.inc，其他四组常量表
沿用 .19 的文件名。源码快照另含 char_data.inc。

每套 SDK 重新编译 consumer.c。两个宿主均通过 Priority.dll 的 1793 个入口、
8965 行，返回值与 .NET 10.0.14 参照一致，标准输出逐字节相同。

    DLL       3beee26d65963b87ec7dcf0bd8d352e6430d986433b52778f631f47beb077ef1
    cases     48e324aba49c853b0f4ba32bebddd1fdc74136150770528cb2409af75a1a6b0f
    stdout    7efdc0cc1ca99573fba3429dd7aa99ba0ab20ce0ca68a7f876e86cf2166eea14

附加组各自复验，不计入上述入口。按 .19 的命令，使用本轮普通宿主和
b20 的追踪宿主。以下数字均按单套 SDK 统计。复用上一批校验过的
8 组 DLL、cases.tsv 及 sites.tsv，先核对对应源码和文件摘要，再用本批
追踪宿主执行一次，两套新编译宿主分别独立重放，共 121 个入口、605 行。
原始调用、筛选后的站点及返回值均与各组程序和参照一致。

    direct-pair     d2c6ca3eebc2dfc95ab773c618a4391e247d427ebff69671fcda188c13120d9e

- object_refs、delegate_refs 和 native_ops 合计通过 145 行，拒绝 60 行。
  混合示例两种编译配置各通过 50 行。窄整数回写 25 行、可写 Span
  270 行、程序集输入 5 行。空指针转换通过 20 行并拒绝 50 行。
  开放委托通过 10 行并拒绝 5 行。活动变参与控制各通过 5 行。
  delegate_refs 与 delegate_protected 的 wrong.dll 均按 .20 验证
  unbound external method 诊断，并核对状态与 IL 位置。
- date_refs 通过 5 行，domain_refs 的覆盖与槽位控制各通过 10 行，
  search_refs 通过 10 行。base_refs 通过 10 行并拒绝 10 行。
  delegate_protected 的序列化、授权、访问错误与混合组分别通过
  10、55、55、5 行，另有 20 次预期拒绝。Interop16 两种配置各通过
  55 行、5 行 BooleanArgument 与 5 行恢复，另有 10 次预期拒绝。
- literal_access 的外部字段反射通过 230 行，本地常量与控制各 5 行。
  调用方捕获 MissingFieldException 的加载测试通过 230 行。
  从 lit20 取 5577 个内联值另测 27885 行。catalog20 复用
  catalog19 的固定参照，由 b20 两个宿主重新执行，共 105 个批次共 3997 个字段，反射与捕获异常各 19985 行，
  核对 b20 的 99925 条调用记录。内联值、反射与字段访问分开计数。

    内联值 DLL       de2a3afd271b5f0464952941da6c220045047a44cb02a4fbd36b375e8c51b67d
    catalog20        1da89131cec330eb4bbb4cb793b7053a6091a6a731f755d21246f6fc5e0de887
    catalog-win     99d65ec4ee3314f85ec14e5eb5c8dcae338757c49a6d969471f1785f7bdd6d95

FieldInfo 另测 46 个常量的 6 项操作，276 组共通过 1380 行。
普通存储的 GetValue 按预期拒绝 5 次，控制通过 5 行。
常量取址与写入分别由调用方捕获 230 次 MissingFieldException。
九个十进制运算符通过 45 行，追踪 95 行。
OSPlatform、OperatingSystem 和 Version 共 8 个入口，执行通过 40 行。这些用例单独验证。
在 .12 的两个普通宿主循环补入下列命令。

    python -B "$d/literal_info/verify.py" --native $trace --plain $hostExe --output "$client/literal_info"
    if ($LASTEXITCODE) { throw "FieldInfo failed" }
    python -B "$d/literal_access/verify.py" --storage --native $trace --plain $hostExe --output "$client/literal_storage"
    if ($LASTEXITCODE) { throw "Storage failed" }
    python -B "$d/decimal_operator_refs/verify.py" --native $trace --plain $hostExe --output "$client/decimal_operator_refs"
    if ($LASTEXITCODE) { throw "Decimal operators failed" }

    python -B "$d/platform_refs/verify.py" --native $trace --plain $hostExe --output "$client/platform_refs"
    if ($LASTEXITCODE) { throw "Platform refs failed" }

    additional20     561f3561480a311e6a234969c2c925343acc52f01bec87804ada410e2d426ddf

64 位字段从 wide20root 读取同一组 69 个 Int64 和 UInt64 声明，
另用追踪宿主和两套新宿主执行。WideAccess 通过 140 个入口、700 行，
WideLoads 通过 69 个入口、345 行。追踪宿主分别记录 2090 行和 690 行。
本项不新增直接覆盖。可在 .12 的普通宿主循环分别独立生成和执行。

    python -B "$d/wide_catalog/verify.py" --native $trace --plain $hostExe --output "$client/wide_catalog"
    if ($LASTEXITCODE) { throw "Wide catalog check failed" }

    64 位参照        ff1e15d9bcd7cbdd458b98b33989202aa2860e5b31e945dcc2dc60692e951762
    wide-pair        13728fb2cf5cd993bfacfe86532ba6444d7faa18c2fc83c71de231fd275052d3

未完成的 WhenAll 或 WhenAny 在调用结束时各拒绝 5 行。使用独立固定的
PendingJoins.dll、pending.tsv，先核对输入摘要，再沿用 .19 对 pending.tsv
的原生重放命令。普通宿主和追踪宿主均返回 1，10 行均为状态 5。
运行期间不对该负例调用 dotnet。追踪记录与固定参照逐字节相同。

    PendingJoins.dll 081a0a79393d1798030f9ea73e1c548af00cbc69809f4abc73f677ae3ab2e536
    pending.tsv      2fe3abf7c00b8799d8476fbb16418f72c536564c5597ace95ae3154657c73e05
    pending-raw.tsv  962b0473995600fc4a839c908b59b7a59893ecc3cbeb0890ddfa4bbe41ce9cd0
    pending-joins    710f4d22fab8e330811e4c443b3ad007db0c5a56786d26d8aeee4cf4576caba6

沿用 .19 固定输入重放方法。阻塞、未完成操作和合同终止负例仅在 NovaCLR
原生宿主内执行。禁止直接运行相应负例或交给其他 CLR。各端核对 30 个回调、
45 个任务结果和 5 次预期异常。异步深度组通过 45 行，按预期拒绝 5 行。
4 类阻塞等待各拒绝 5 行。十进制组核对 25 次字段加载和 25 次 GetBits。
合同监听器通过 5 行，终止组拒绝 10 行并在同一上下文恢复 10 行。
拒绝行不计入成功执行。

    异步和十进制     1d31352f6942d42fcf72cfad7c07ca0b77fc8bb7939b6b217efa339f2f823dd0
    AsyncCases.dll   88c715f6ddb67ce5ace96aaa3587ae7974687efe58d857af192c320cfebd6793
    阻塞 Priority    eff5955662dab5421fbeb04356623f0788ccc70c5e7418163d0da3d603d5164c
    AsyncDepth.dll   534cfa807b9a3f3e95633af866a6b52ce003f9bce0512c6c473e796b04f72e7c
    DecimalRefs.dll  2b8904cbd22ed49a12225c428ecb4736f9fb225f94dc32d3235c96e570f4ff66
    ContractGuard    f155412c2b9f838912d6b778220b7c490e636d2f5c833500e9d58970b40f3ce6
    ContractRefs.dll 44784215ccc265f9025b5c88866d92d0d69fc196fcbc82ef317f28419b7972ef
    cases.tsv        60d1884645d375d1a7440758b637874aae228eef27a4e260b4c86c3d68cdbd92
    raw.tsv          d0a3345cc55bbdf666a75504760c315a44ec13c7043c3c95bbf42296226e681c
    合同复验报告     cfbc3716539da364be0ce3e6e9ea7b126a39193b3bd6ed11f29bf13b0e43988f

早期语言两套宿主各通过 18 个程序集、450 行。复跑命令见下节。

    early-sdk-summary.json  d02d180fb7c04e6b45eb3859e21aa3981ea14658e8700436d48f94dc57572556

2026-12-18 独立安装和 dev.20261218.21 复验

本节对应 SDK21 Windows 历史归档。前一版输出和日志保留为独立历史结果。
先从 candidate21 构建。快照目录未包含 Git 元数据，打包的基线提交取
主工作区的 HEAD。合并后逐一核对主线和候选的全部生产文件与驱动摘要。
首轮开发包在 CMake 子进程达到 240 秒时超时。复跑时仅将 CMake 子进程时限延长至 2400 秒，保留包工具、编译选项和验证断言。
采用 .12 的工具和命令，在新的两个前缀安装同一批 268 个源码文件。
构建与差分各用两个并行作业。Windows x64 普通安装和解压后开发包各通过
17 个严格入口、3 个扩展消费者、4 个值消费者与 23 组实时差分。
打包后和解压后均运行 local_sdk.py verify。核对 ZIP 的 10 个条目、
CRC 和全部文件内容。下列摘要均使用 SHA256。

    inputs    94aea52c11e2a4740282091ddd00714ffff29bf97f3f02373917f878eb421a27
    catalog   d1d4a7ed98202100a08cada5bd8f0448ba5e0f4335f05af3f90c0d9dd3420434
    text      0115bc2401e951599c85de26be089c6790a0d0931b829e90e43f80c302826ca6
    enum      437f891d2dd19836e5b67aff6eb1bcab8018ee9febf271e4db961b60d73afd72
    wide      d1dbfcb37338898bcb4a2258e6f406c76eebbddfc82595cb0465bd35a35123f4
    integral  3980f17ea06ff4accf81f80ec80343ece89da0b4dad875794884ca6efa7360a9
    primitive 790e70b6d473697b1b96ef708d6396897c53f58c1602c74fde72352411893843
    安装库    de34ed40f14d8dce97117839ed62501c3e7c260cf3eaad40ce7b385c006fdb80
    ZIP       095a8007f2f1af4146e452a85763ae5116a552d2b01fac8eb2e4e12e301cf9f3
    manifest  e9d2ad18310fd526e49e9c16f0ff40af95344b5e9edaf4b17483dcfb3f405de7
    包内库    ee24579684225e424605b731cd8d55bc1ffd646fd934facd9c99ee64151fd498
    extra     b0b9dccfff9e146f6ad2031560ad88a83b65810efafed67124d44497b7a3bd31
    values    5624ffee5a9a527c242cc69d0e4b9094d7ffd62ba32e8463f91653b51cefae3d

primitive 对应 src/vm/typed/literal_catalog_primitive.inc。
integral 对应 src/vm/typed/literal_catalog_integral.inc，其他四组常量表
沿用 .19 的文件名。源码快照另含 char_data.inc。

每套 SDK 重新编译 consumer.c。两个宿主均通过 Priority.dll 的 1975 个入口、
9875 行，返回值与 .NET 10.0.14 参照一致，标准输出逐字节相同。

    DLL       1afd16ad947e50ff7e5c8be684ae880179aff92af01660313632c035a7970d4f
    cases     76e42e9780592e3bbcfd2d0a5a00b05ef5b4b8c3908d8cd529d6174bcbb43f96
    stdout    0d6710bdec461a25591d9a7ba7d7b43d8b59c503979c4f61583dfca6eddc67e7

附加组各自复验，不计入上述入口。按 .19 的命令，使用本轮普通宿主和
b21 的追踪宿主。以下数字均按单套 SDK 统计。复用上一批校验过的
8 组 DLL、cases.tsv 及 sites.tsv，先核对对应源码和文件摘要，再用本批
追踪宿主执行一次，两套新编译宿主分别独立重放，共 121 个入口、605 行。
原始调用、筛选后的站点及返回值均与各组程序和参照一致。

    direct-pair     bce7a04b4c672eeae8b81b927ad9594ba96321ffd4e6ba61cb81a88d9ea92b37

- object_refs、delegate_refs 和 native_ops 合计通过 145 行，拒绝 60 行。
  混合示例两种编译配置各通过 50 行。窄整数回写 25 行、可写 Span
  270 行、程序集输入 5 行。空指针转换通过 20 行并拒绝 50 行。
  开放委托通过 10 行并拒绝 5 行。活动变参与控制各通过 5 行。
  delegate_refs 与 delegate_protected 的 wrong.dll 均沿用 .20 的断言验证
  unbound external method 诊断，并核对状态与 IL 位置。
- date_refs 通过 5 行，domain_refs 的覆盖与槽位控制各通过 10 行，
  search_refs 通过 10 行。base_refs 通过 10 行并拒绝 10 行。
  delegate_protected 的序列化、授权、访问错误与混合组分别通过
  10、55、55、5 行，另有 20 次预期拒绝。Interop16 两种配置各通过
  55 行、BooleanArgument 和 CollectionDuringEvent 各 5 行、恢复 5 行。
  EventField 另有 5 次预期拒绝。
- literal_access 的外部字段反射通过 230 行，本地常量与控制各 5 行。
  调用方捕获 MissingFieldException 的加载测试通过 230 行。
  从 lit21 取 5577 个内联值另测 27885 行。catalog21 复用
  catalog20 的固定参照，由 b21 两个宿主重新执行，105 个批次覆盖 3997 个字段，反射与捕获异常各 19985 行，
  核对 b21 的 99925 条调用记录。内联值、反射与字段访问分开计数。

    内联值 DLL       de2a3afd271b5f0464952941da6c220045047a44cb02a4fbd36b375e8c51b67d
    catalog21        9bfac32373e1038f1c0a788dc0064e16e4008e0862c13e088dfda894bcd5c475
    catalog-win     76a13d97c6cbb4e9b283a7d89fdf70e69538c08869c7fe5258288adbe6925616

FieldInfo 另测 46 个常量的 6 项操作，276 组共通过 1380 行。
普通存储的 GetValue 按预期拒绝 5 次，控制通过 5 行。
常量取址与写入分别由调用方捕获 230 次 MissingFieldException。
九个十进制运算符通过 45 行，追踪 95 行。
OSPlatform、OperatingSystem 和 Version 共 8 个入口，执行通过 40 行。这些用例单独验证。
在 .12 的两个普通宿主循环补入下列命令。

    python -B "$d/literal_info/verify.py" --native $trace --plain $hostExe --output "$client/literal_info"
    if ($LASTEXITCODE) { throw "FieldInfo failed" }
    python -B "$d/literal_access/verify.py" --storage --native $trace --plain $hostExe --output "$client/literal_storage"
    if ($LASTEXITCODE) { throw "Storage failed" }
    python -B "$d/decimal_operator_refs/verify.py" --native $trace --plain $hostExe --output "$client/decimal_operator_refs"
    if ($LASTEXITCODE) { throw "Decimal operators failed" }

    python -B "$d/platform_refs/verify.py" --native $trace --plain $hostExe --output "$client/platform_refs"
    if ($LASTEXITCODE) { throw "Platform refs failed" }

    additional21     626f358358f9b0a8586f61e255afe15b80ca3c195ed6783820504bc38515a017

完整字面量清单由 all_literals21 读取 .NET 10.0.14 参考包生成。
复用同批 59 个程序集和参照，重建调用序列，逐项核对 b21 的原始轨迹。
两套 SDK 各执行 5577 个字段、27885 行，核对 838720 条同批追踪记录。
这里的字段反射与上文内联值分开计算。该组不计入新增直接调用声明。
在 .12 两个普通宿主循环中可独立重新生成参照并执行。

    python -B "$d/all_literals/verify.py" --native $trace --plain $hostExe --output "$client/all_literals"
    if ($LASTEXITCODE) { throw "All literals failed" }

    all_literals21    66e231226c4fa25fb97f0404b63f611237b2ef593685735d208de09fbd506167
    all-literals-win  10532fd0ed2ddae97ef683cb39d0769ceb9edc1e1fdbec483d98607d4d232722

64 位字段从 wide21root 读取同一组 69 个 Int64 和 UInt64 声明，
另用追踪宿主和两套新宿主执行。WideAccess 通过 140 个入口、700 行，
WideLoads 通过 69 个入口、345 行。追踪宿主分别记录 2090 行和 690 行。
本项不新增直接覆盖。可在 .12 的普通宿主循环分别独立生成和执行。

    python -B "$d/wide_catalog/verify.py" --native $trace --plain $hostExe --output "$client/wide_catalog"
    if ($LASTEXITCODE) { throw "Wide catalog check failed" }

    64 位参照        7226721dfa04153d7f158b646456d05e9d390fcb266684bb943ffd0835a854ad
    wide-pair        63dba79efb345ed7e60e0e4c23319aa1a44482a451e8c32f893fa07cadb983fc

未完成的 WhenAll 或 WhenAny 在调用结束时各拒绝 5 行。使用独立固定的
PendingJoins.dll、pending.tsv，先核对输入摘要，再沿用 .19 对 pending.tsv
的原生重放命令。普通宿主和追踪宿主均返回 1，10 行均为状态 5。
运行期间不对该负例调用 dotnet。追踪记录与固定参照逐字节相同。

    PendingJoins.dll 081a0a79393d1798030f9ea73e1c548af00cbc69809f4abc73f677ae3ab2e536
    pending.tsv      2fe3abf7c00b8799d8476fbb16418f72c536564c5597ace95ae3154657c73e05
    pending-raw.tsv  962b0473995600fc4a839c908b59b7a59893ecc3cbeb0890ddfa4bbe41ce9cd0
    pending-joins    e310e650270b2bcff50ead0e96edbf2aa7dbc38aeab5eff7bf9c06c5dcdabc0e

沿用 .19 固定输入重放方法。ContractRefs.dll 与对应的输入、轨迹
取自已校验的 contract20，其余受控输入见本批次摘要。阻塞、未完成操作和合同终止负例仅在 NovaCLR
原生宿主内执行。禁止直接运行相应负例或交给其他 CLR。各端核对 30 个回调、
45 个任务结果和 5 次预期异常。异步深度组通过 45 行，按预期拒绝 5 行。
4 类阻塞等待各拒绝 5 行。十进制组核对 25 次字段加载和 25 次 GetBits。
合同监听器通过 5 行，终止组拒绝 10 行并在同一上下文恢复 10 行。
拒绝行不计入成功执行。

    异步和十进制     00f8735aa450a061f2397a0576b6468632bfbad71024be7d25d07fb7d8153db9
    AsyncCases.dll   88c715f6ddb67ce5ace96aaa3587ae7974687efe58d857af192c320cfebd6793
    阻塞 Priority    eff5955662dab5421fbeb04356623f0788ccc70c5e7418163d0da3d603d5164c
    AsyncDepth.dll   534cfa807b9a3f3e95633af866a6b52ce003f9bce0512c6c473e796b04f72e7c
    DecimalRefs.dll  2b8904cbd22ed49a12225c428ecb4736f9fb225f94dc32d3235c96e570f4ff66
    ContractGuard    f155412c2b9f838912d6b778220b7c490e636d2f5c833500e9d58970b40f3ce6
    ContractRefs.dll 44784215ccc265f9025b5c88866d92d0d69fc196fcbc82ef317f28419b7972ef
    cases.tsv        60d1884645d375d1a7440758b637874aae228eef27a4e260b4c86c3d68cdbd92
    raw.tsv          d0a3345cc55bbdf666a75504760c315a44ec13c7043c3c95bbf42296226e681c
    合同复验报告     584321348d83edc7e6cc62794ad45451fc571bb98a8e2404df2aeb3af7a289b1

早期语言两套宿主各通过 18 个程序集、450 行。复跑命令见下节。

    early-sdk-summary.json  cf0b9133cb45396d421de33cc3ec2346623138a08529b64407ee717ff8ae599a

Windows 两套 SDK 复验 C# 1 至 7.2

在 x64 Developer PowerShell 运行。按 ../language_history/README.txt 中的
verify_early.py 步骤生成可信 $early，独立保存 summary.json 的 SHA256 为
$earlyPin。$work/install 为可信安装树，$lib 为构建后保留的库摘要，$sdk
为已核对的开发包解压目录，$manifest 为该包构建时的独立清单摘要。输出
目录必须不存在且位于仓库、所有输入及安装目录之外。

    $options = @("--early", $early, "--early-sha256", $earlyPin, "--output", "$work/early-sdk")
    $options += @("--install", "$work/install", "--library-sha256", $lib)
    $options += @("--package", $sdk, "--sha256", $manifest)
    python -B tests/compat/typed_sdk/early_sdk.py @options
    if ($LASTEXITCODE) { throw "Windows early replay rejected" }

复用 early_wasm.collect 核对 18 个版本与配置组合、源文件、DLL、TSV 摘要，
独立计算每项期望。此步骤无需执行 Wasm 或 dotnet。用 run.py 的 C11 编译
流程从两个前缀各构建一个消费者。每组在新目录执行，PATH 仅保留 System32。
核对输入及宿主不变、退出码 0、标准错误为空、所有 PASS 行和计数顺序正确，
并要求两端标准输出摘要一致。原始日志和 summary.json 保存在输出目录。
每端覆盖 18 个程序集的 450 行，按累积编译开关重复执行旧入口，不能计作
450 个新方法。编译器降级诊断单独归属上游参照验证。

首次自检使用 .10 的安装树、解压包及已保留的 early10a 输入，两端均通过。
错误的参照摘要、错误的安装库摘要、输出落在安装目录、替换参照文件、
同时改写参照与其摘要、运行目录文件与预期不符均被拒绝。
输入和 Windows 复跑报告的 SHA256 依次为

    21d5846a569383041b967f985d8fcceb6ae241ad2bb12647ddb121a143aeb857
    9f7aaaafc3bdace46e5ec3a479a85a54acfede09a4329accd0c6b9d54187820c

Windows x64 与 Node Wasm32 的相同输入实跑

使用 x64 Developer PowerShell、Python 3.11+、MSVC、Node、.NET SDK
10.0.403、Microsoft.NETCore.App 10.0.10 和 10.0.14，以及 .NET 10.0.14
的 Emscripten 3.1.56 Sdk、Python、Cache 三个 win-x64 包。普通安装树须由
相同源码构建。$work 为本机可信的仓库外工作目录，wasm32 子目录须不存在。

动态字符串客户端在 Windows 和 Wasm32 分别登记 win-x64 和 win-x86 的
10.0.14 映像。两端共用调用程序集和参照行。即便复用托管参照，也会重新
核对两个目标的框架映像。按 priority-wasm.txt 准备受信的 x86 运行库，
将 $x86 指向解压后的 dotnet.exe。

    python -B tests/compat/typed_sdk/wasm.py --install "$work/install" --out "$work/wasm32" --packs "$env:ProgramFiles/dotnet/packs" --dotnet-x86 $x86 --jobs 3

另可从受信的上一次输出 $previous 复用九组已核验的输入文件。$previousPin
须为当时单独保存的 summary.json SHA-256。下列命令与上面的完整生成命令
二选一，各自要求新的输出目录。

    $argsPair = @("--install", "$work/install", "--out", "$work/wasm32", "--packs", "$env:ProgramFiles/dotnet/packs", "--dotnet-x86", $x86)
    python -B tests/compat/typed_sdk/wasm.py @argsPair --reuse-inputs $previous --reuse-sha256 $previousPin

复用模式核对旧摘要、全部 11 个组名、对应的当前客户端源码和 21 个 DLL 或
参照文件摘要。旧输出中没有独立保存 typed_handlers 和 linq_exec 的微软
进程标准输出，所以仍调用这两组原有生成器。其他九组只复制已校验的输入，
不读取旧客户端的运行结果。仍从本轮源码编译静态库、重新链接客户端、运行
全部 11 对宿主。报告的 reused_inputs 记录上次摘要和本次复用组名。
复用模式下 --jobs 也限制并行复验数。至多两个后台工作线程用于已核验输入，
首次生成参照的组始终在主线程依序执行。--jobs 1 使两阶段都按顺序执行。

泛型静态字段的同一个 C11 客户端先用两个新上下文重放 StaticExec.dll、statics.txt，
再分别传入原参照工具生成的 readonly.dll 和 mismatch.dll，按 IL_0017 和 IL_0011
核对非法写入。两份反例必须同时交给 Windows 与 Node。旧的双文件报告不可复用。
用 python -B tests/compat/typed_sdk/test_wasm_inputs.py 复核输入顺序和变更拒绝。
这项单测只检查驱动，不能代替实际的双端运行。

wasm.py 核对根 CMake 静态库源列表，使用 em++ 的 C++17、异常支持和 O1 构建
该目标的全部对象，以 llvm-ar 生成 lib/libnovaclr.a。每组只使用一份标准 DLL 和
微软参照。Windows 与 Wasm32 分别使用同一个 C11 客户端源码，虚委托组使用
同一个 C++17 客户端。Wasm32 链接时嵌入相同输入，Node 运行生成的 JS 和 Wasm。
检查两个进程均成功、标准输出逐行一致并验证输入未改变。测试中要求异常的
输入由各自消费者核对，不将异常本身视为测试失败。比较的主体是静态解释器。
运行时不依赖微软 VM 代为执行。本组未测试浏览器、WASI、共享内存、正式 AOT 或
与微软 Wasm VM 的对象内存布局一致性。浏览器单独使用 priority-wasm.txt 的
优先组复验，核对进程 CPU 时间不可用的五次拒绝。

在首次受信运行后独立保留 summary.json 摘要，后续检查用该值作为 $saved。
    python -B tests/compat/typed_sdk/check_pair.py --install "$work/install" --out "$work/wasm32" --sha256 $saved

该检查只读文件。它重算源文件集合、安装头库、每个编译客户端、Wasm、输入和
标准输出摘要，不会重新运行客户端。核对源码集合时使用工作树原始字节，转换
换行或修改内核后需要重新构建。不能把旧摘要和新目录拼接。

2026-12-18 SDK21 双目标自检

Node v26.13.0 与 Windows x64 共 11 组通过，输入逐组对齐。普通安装库见
dev.20261218.21 一节。Wasm32 构建独立于 Windows ZIP，以下摘要仅适用于本次
本地构建，不能代替后续重建的独立摘要。给检查器传入 .20 库或全零报告摘要均被拒绝。
本轮复用 .20 的九组受信输入，重新生成两组。SDK11 在 RecText 入口遇到
invalid projected field，未产生双端报告。SDK12 至 SDK21 两个宿主均已通过该入口。

    libnovaclr.a  ceb202006eb70460fdee35f5d57434b106ae177d9cbf5ed907ae57d30ef5eae2
    summary.json 1f0d905baf86326386463b454c3b84ea2ad30ea30ca496fc06c58b814c50d1bf

对应报告为 wasm-summary.json。保留旧输入用于定位历史失败，新的验证必须
重新创建独立目录。

另见 priority-wasm.txt。优先组和原生整数运算符组另用微软 .NET 10.0.14
Windows x86 运行库生成 32 位参照，不计入 11 组。两端运行同一份 Priority.dll
的 1975 个入口。Windows x64 通过 9875/9875。Wasm32 对原始 Windows x64
参照通过 9726/9875，其中 53 行受位宽影响，96 行受 CRLF 与 LF 的差异影响。
对 Windows x86 参照通过 9779/9875。x86 参照显式使用 LF 后通过 9875/9875。
原生整数运算符组另用同一份 NativeOps.dll 验证 18 个入口。Wasm32 对 x64 参照
有 12 行位宽差异，对 x86 参照通过 90/90。所有原始差异保留并逐行核对。
混合用例另在 Debug 和 Release 的 Combinations.dll 中各执行 10 个入口、50 行。
两份 DLL 的 SHA-256 不同，微软参照表相同，两个宿主逐行一致。
窄局部读写 25 行、回调 30 行和已完成任务 40 行另列。Suspend 的 5 行挂起与恢复
均成功，另 5 个未捕获异常符合预期。异步链组通过 45 行、Decimal 静态字段
通过 25 行，另 5 次未完成任务返回及 20 次阻塞读取均按预期拒绝。
成员引用附加组用七份映像，两端各通过 600 行。
字段、Decimal 运算和平台组在两端各匹配 2975 行，另五行拒绝和诊断均符合预期。
公开字面量反射组另用 59 份程序集验证 5577 个字段，两端各 27885 行。
Chrome 和 Edge 对显式 LF 的 x86 参照各通过 9870/9875 行。浏览器缺少
进程 CPU 时间提供者，五行返回状态 5。browser21.json 记录本次浏览器摘要。
另外六份映像 ValueRefs、TextRefs、MemoryRefs、DynamicRefs、ExceptionRefs、
AttributeRefs 共 345 行。Wasm32 对原始 Windows 参照匹配 340 行，按独立微软
参照显式使用 LF 后匹配 345 行。BinderRefs 的五行客户端结果单独核对通过。
另用 Inline.dll 核对 5577 个内联常量，两端各通过 27885 行，未计入字段访问覆盖。
本次另测 Interop16 的 110 行组合用例、10 行 bool 调用、20 行预期拒绝和
10 行拒绝后恢复。常量反射、缺失字段异常及其对照共 470 行。SearchRefs
通过 10 行。域、基类、日期与委托组通过 160 行，其中 55 行在托管代码内捕获
预期访问异常，另 30 行按预期拒绝。契约监听器 5 行成功，另测 10 行拒绝及
10 行恢复。浮点舍入边界单独核对 30 行。详见 priority-wasm.txt。

TASK-050 语言矩阵与历史开关

从仓库根使用上一节的 Windows 安装目录和 Wasm32 输出，$saved 为上一节
独立留存的 summary.json 摘要。输出必须是新目录。

    python -B tests/compat/typed_sdk/language_wasm.py --install "$work/install" --wasm "$work/wasm32" --sha256 $saved --packs "$env:ProgramFiles/dotnet/packs" --out "$work/languages"

先核对上一节所有文件，再从 language_host/host.c 生成 Windows 消费者。
language_variants 和 language_history 先独立生成微软参照并严格核对 Windows。
同一份 C11 源码使用 emcc 和已验证的 Wasm32 静态库编译，链接时加入全部
24 份 DLL。每个 DLL 单独启动 Node，必须按序返回与 Windows 相同的调用行。
每一行核对方法名、阶段、状态、值与诊断。每个方法只在所测配置下计数。
结束时再核对两份库。依赖源文件或版本不一致时应从新的 wasm.py 输出复验。

2026-12-18 SDK21 以 .12 的 .NET 10.0.14、SDK 10.0.403 输入实跑。
为缩短重复验证，仓库外 languages13.py 为上述两组 verify.py 提供预生成的
微软输入。先校验 .12 语言报告摘要，再按每行 image_sha256 和 reference_sha256
核对并复制 24 份 DLL 和 24 份 reference.json，复查 MVID、入口 token、手算值
与方法组降级形态。继续执行原有 Windows 与 Node 严格比较和重新链接的两份
客户端。未读取 .12 的宿主输出，未重新编译托管输入或重复降级编译诊断。
本次报告的 reused_inputs 包含外部脚本和输入摘要。完整复现直接运行上面的
language_wasm.py 命令即可，默认会重新生成微软参照并执行降级编译。

    .12 语言报告 53e155aeca650eb83895cb03ddc7eec7991204fe7604185411d2e66dd48bf6e0
    外部复验脚本 aafe8f0e4633cd32124e2c1e0b654d8ef1676f75828a9718d4bff0923a7e8afb

Release 和 Debug 各四个变体，136 项通过、68 个旧名拒绝。
C# 7.3、8.0、9.0、10.0、11.0、12.0、13.0、14.0 的两个配置共 220 项，
另 16 个缺失名称拒绝。每个样本只运行当前 SDK 编译的程序集。
报告 language-wasm-summary.json 的 SHA-256
ba5730dbd42f9aad2a7cebb34a913134325e7b47554aa89175a2f919d50cb571

TASK-050 早期语言版本的独立 Node 复验

这里另用 language_history/early/verify_early.py 的 --output 目录 $early。
先在受信构建中独立记录其 summary.json 的 SHA-256 到 $earlyPin。下列命令
使用本次 wasm32/summary.json 已核对的静态库摘要及源码摘要，输出目录须不存在。

    $wasm = Join-Path $work "wasm32"
    if ((Get-FileHash "$wasm/summary.json").Hash -ne $saved) { throw "summary changed" }
    $record = Get-Content "$wasm/summary.json" -Raw | ConvertFrom-Json
    $options = @("--wasm", $wasm, "--library-sha256", $record.library, "--source-sha256", $record.source_sha256)
    $options += @("--early", $early, "--early-sha256", $earlyPin, "--packs", "$env:ProgramFiles/dotnet/packs")
    python -B tests/compat/typed_sdk/early_wasm.py @options --out "$work/early-pair"
    if ($LASTEXITCODE) { throw "early Node replay rejected" }

脚本直接核对已有 18 份 Earlier.dll 和 early.tsv，独立计算每个输入的期望值，
不重编托管输入。用 priority/consumer.c 生成一个 Node 消费者，嵌入全部输入，
按版本与配置分别启动。只检查已经过两个 Windows 宿主验证的程序集与参照，
上游降级编译诊断由 C# 编译器产生，不计入 Node 数量。

本次 SDK21 复验 C# 1、2、3、4、5、6、7、7.1、7.2，分别运行 Debug 与
Release，共 18 份 DLL，450 行通过。隔离负例分别验证错误报告摘要、替换
参照、同时改写参照与摘要、缺少矩阵行，全部拒绝。报告与 24 份语言程序集
分开记录。early10a 输入摘要与 early-wasm-summary.json 输出摘要依次为

    21d5846a569383041b967f985d8fcceb6ae241ad2bb12647ddb121a143aeb857
    3ccd82368a72714b5915c359988ff08f74c097c3e4103ba69e6ce314ce5d3bf1

2026-12-19 优先组浏览器复验

Chrome 159 和 Edge 159 分别执行独立的 Web 模块。按显式 LF 的 x86 参照，
.23 的 Wasm32 修正副本各匹配 10960/10965 行，.24r 各匹配 12260/12265 行。
两批剩余各五行都缺进程 CPU 时间，返回状态 5，未写结果。参见 browser23.json、
browser24r.json 与 priority-wasm.txt。后者保留各批次的位宽、换行差异、
输入摘要及计时负例。优先组复验不构成全部 BCL 或 C# 14 兼容结论。

Windows x64 开发包 dev.20261218.23 与独立安装复验

本节对应 SDK23 Windows 历史归档。沿用上文 Windows 复验命令，使用两套新的
安装前缀与同一份候选生产快照。MSVC x64 Release。快照包含
278 个文件。候选目录不含 Git 元数据，打包基线取自原工作区的
3b234c8a32865b00aeed15e7933c849a217d358e。基线只标识起始提交。
基于候选本地修改生成的源码另用摘要固定。普通安装使用 CMake 和 Ninja，
开发包通过 local_sdk.py build 构建，用外部启动器将 CMake 子进程的
等待上限从 240 秒延长至 2400 秒。其他工具、编译参数与验收判定不变。
使用构建时记录的清单摘要分别核验原包和解压副本，逐文件检查 10 个 ZIP
条目、CRC 与内容。复验使用普通安装和 ZIP 解压目录的头文件与静态库。

两端各匹配 17 个 C# 14 严格入口、3 组扩展消费者、4 组值消费者及 23 组
实时差分。两端另行各编译一次 priority/consumer.c，按上文的主组步骤
运行同一份 Priority.dll 和 cases.tsv。每端 2193 个方法、
10965 行输入逐项通过，两端输出相同。结果仅用于这两套 Windows 开发
安装，不推断 Wasm、AOT、全部 C# 14 或发布就绪。以下均为 SHA256。

    普通安装  952160267cc09956cc536dd968df102376174684fac2a37cf6867686da50ee6e
    解压安装  c9c53c859e8e4bb9ce8fca6860c265338714457eec09e3dfffc5651592612e85
    ZIP  06882e34ffdc104b5f63eeb2da937e2dd525373c8f61c7e370a9a0a792911726
    manifest  1b6882d3c5db0ab8f373ba7ab9918ed9dc335b4b53daeddc239808d4f01563f0
    生产快照  fcc18bba59df2915773e8d0c2428de1def1bbf0f73023640b90f9d5fd1c0cbdc
    主组 DLL  8e62a392acdbf647aef73a2cde64f51b42c207c1460b28808efa12f118d58046
    主组 TSV  32b4ae2d9eb760139f25efc8afa811a3c52fcfd466d17a54d49e32c83772db43
    主组标准输出  3102401ce9bbb43d3b4d0cc45c1b657f01795f0fd99a6d58e1b6484443e7c148

SDK23 Windows 复验报告

    extra-summary.json  99297e8434ba2f04ca82c8c2b1787e4c96b6c0d7246967961b3c52a9e75db8f3
    installed-suites-summary.json  a44afd1d52cab528d1f79c0895933f56b2c16ef43771392056ff9368df3cddd4
    installed-summary.json  9d2535dfa6260815edb76a9953907835a46168eeb2e5bf5c090592a5a6642343
    values-summary.json  ea7a0275aee41a739638bb305eb0a75e723fced227f9b92614337dc654b8056f
    zip-check-summary.json  067d401b39f628bca6e884fd96571173115df563b984de987476614cbc2482c9
    zip-extra-summary.json  c93ecfe9a92b91417e982b58d18486a3e7f9a3dc6450f94fe6b2fd2ba43b5bf4
    zip-suites-summary.json  d8f966dad470b80abf7813310daaaa6fbc702a22a2dbfe2e13dd3bebc1c50e68
    zip-values-summary.json  244b1c1ea3fa446e16c315dfffa596d755c4d22dcda16a8adbfff95151291c6a

SDK22 历史双端补验

以 dev.20261218.22 的联合安装与开发 ZIP 各自重编 23 个消费者。
两端均通过 23 组实时差分，使用该版既有的语言、扩展与值报告分别
交叉核对库摘要和输入。未混入 SDK23 的安装归档。报告 SHA256 如下。

    普通安装  a43d3a3930a168481493d4a5ba9a16a3fe3c6be1b8dbe42777c013cc2cbf5757
    解压安装  c20b00b943e6395f5fb30ecabfe7d182fa901c79794b66e2da974dbdcb7e2e76

Windows x64 开发包 dev.20261218.24 与独立安装复验

本节对应 SDK24 Windows 历史归档。沿用上文 Windows 复验命令，使用两套新的
安装前缀与同一份候选生产快照。MSVC x64 Release。快照包含
280 个文件。候选目录不含 Git 元数据，打包基线取自原工作区的
3b234c8a32865b00aeed15e7933c849a217d358e。基线只标识起始提交。
基于候选本地修改生成的源码另用摘要固定。普通安装使用 CMake 和 Ninja，
开发包通过 local_sdk.py build 构建，用外部启动器将 CMake 子进程的
等待上限从 240 秒延长至 2400 秒。其他工具、编译参数与验收判定不变。
使用构建时记录的清单摘要分别核验原包和解压副本，逐文件检查 10 个 ZIP
条目、CRC 与内容。复验使用普通安装和 ZIP 解压目录的头文件与静态库。

两端各匹配 17 个 C# 14 严格入口、3 组扩展消费者、4 组值消费者及 23 组
实时差分。普通安装的 sizeof_exec、struct_array_exec，解压安装的 tail_exec 首轮通过后，清理临时 host.exe 时发生
WinError 5。保留首次报告与日志，重编并独立复跑这些项目，按相同标准复核
最终报告、库和消费者摘要。两端另行各编译一次 priority/consumer.c，按上文的主组步骤
运行同一份 Priority.dll 和 cases.tsv。每端 2453 个方法、
12265 行输入逐项通过。另用同版普通构建的 priority_plain.exe 复跑相同输入，
三份输出逐字节一致。结果仅用于这两套 Windows 开发
安装，不推断 Wasm、AOT、全部 C# 14 或发布就绪。以下均为 SHA256。

    普通安装  2b89a9dea135eb5c4815dfc9a26c7bd6e3472bff6be9443ae429ebab7ad6cd64
    解压安装  141cd323e279ad7eecd5d162ca259a6c0b5958806acf694c20f0df13f42d1fd7
    ZIP  9b463cf897e2d83a40a3dd0754abd7d1c96e3b524e7dab9d4285c31efae0ab02
    manifest  9d3de13bd7c08582c4d6b114d6721143501a16e75ee0aab51c7e006568cd1994
    生产快照  3af241a9b2ec8ca90f86fd57551baf55a88155483f198ee4603c439fc3d0cbd5
    主组 DLL  a5d66c8cca5b37184cd57615b7537c7359716b22f89d483dfb80f4b7dc919dd0
    主组 TSV  d0ff969818e46ef940ad6169dca7cb64bf04b9c978bde3e450c31b0ba35afb37
    主组标准输出  2988a4019b2ba201d0f8c4b11af9c0c73dacd96c5ce54b04fc8dc4bd6630b373
    普通构建主组宿主  adb9b782052bbd028541272e55be680d255ea6d10aefd8316205763750092193

SDK24 Windows 复验报告

    extra-summary.json  d2270baf6c722a6256e310a07a3386cd35d82a1c4566c52184f178b67bac09f8
    installed-suites-summary.json  3c0fa9d255aaa721c63fc67cb1db2798a2f497bee303299c45dbdc73fb166aa4
    installed-summary.json  de1d3e0a056c2b9930bbda62db9f35b1f1811b2a33efc24c9d1e954afcc88f96
    values-summary.json  181802cd1602abf17f0df648fee722d538665167574f89daaf362d65b6519266
    zip-check-summary.json  7d585ddd79e58566f315910e53d8770502dc3f80b07cbefcaec64729fb261a33
    zip-extra-summary.json  2eb6fb10374696a5c18d91a9b77b5ca1865f5ada844a28fe78e10f9b6b20fe65
    zip-suites-summary.json  164d4e003b3f92ab3b586f9460c9b30b3d0317bec9a35a7bfb9b215c01dea9bd
    zip-values-summary.json  e549b9a991bb96e39b871673c735ca4259b9edea9aa4c72b817a467a39d52de6

Windows x64 开发包 dev.20261218.25 与独立安装复验

本节对应 SDK25 Windows 历史归档。沿用上文 Windows 复验命令，使用两套新的
安装前缀与同一份候选生产快照。MSVC x64 Release。快照包含
285 个文件。候选目录不含 Git 元数据，打包基线取自原工作区的
3b234c8a32865b00aeed15e7933c849a217d358e。基线只标识起始提交。
基于候选本地修改生成的源码另用摘要固定。普通安装使用 CMake 和 Ninja。修复 attribute_bind.cpp 的不可达语句后，
重新核对所有源文件摘要，沿用相同的编译配置增量重编。

开发包通过 local_sdk.py build 构建，用外部启动器将 CMake 子进程的
等待上限从 240 秒延长至 2400 秒。其他工具、编译参数与验收判定不变。
使用构建时记录的清单摘要分别核验原包和解压副本，逐文件检查 10 个 ZIP
条目、CRC 与内容。复验使用普通安装和 ZIP 解压目录的头文件与静态库。

两端各匹配 17 个 C# 14 严格入口、3 组扩展消费者、4 组值消费者及 23 组
实时差分。普通安装的 calendar_exec、generic_owner_exec 首轮返回码为 0，清理临时 host.exe 时发生
WinError 5。保留首次报告与日志，独立重编复验，并核对合并后的报告与输入摘要。
两端另行各编译一次 priority/consumer.c，按上文的主组步骤
运行同一份 Priority.dll 和 cases.tsv。每端 2709 个方法、
13545 行输入逐项通过。另用同版普通构建的 priority_plain.exe 复跑相同输入，
三份输出逐字节一致。结果仅用于这两套 Windows 开发
安装，不推断 Wasm、AOT、全部 C# 14 或发布就绪。以下均为 SHA256。

    普通安装  b72e402513f0658fdeb3ef453c464fab5cf5da767a80ee6f1ddb7c0db01a4677
    解压安装  58753a162f82a05346c592c60004a99d5c5d269bf90a9d5e785fe67065c26519
    ZIP  b89ff567621144579c09aca47878a49d1a91e915e3190445be9d30a789d06adf
    manifest  31a030e18d6c82397d7f12bac8a379a4462d92a5ee1013f1bf5d3f3a3173d1ff
    生产快照  b47ce66bf79f599207a173991c34d0532438e11b961ffcac576afb7fa34020e3
    主组 DLL  59e50518c49ac7642b82c12afe6dc9b260ae686b45757c8203726d3d91b2ecc4
    主组 TSV  57db9102d4b7497d653934d99651317db4f06a3248b310fa5d24b5aff056c89a
    主组标准输出  0f3f96cef140e159b97890c6cec0d993651af79b91ac2f9c1c5bbe6f543eaa59
    普通构建主组宿主  3163e088ec2e30382bbefcf132b40ee82b9435e0ba6a0c69cb0f4cf0c5626b1e

SDK25 Windows 复验报告

    extra-summary.json  7dc11380b1878486166fd1b441f2a54f61ae4394e3edb5199e49d54ec6563397
    installed-suites-summary.json  2a07b92eb104d75d9cf90290b1f53229ffe3930b01058cb6bbb4cfe11a8b8823
    installed-summary.json  b4eaafa54416065762e4b5d334f80f45ea2c9246da5d3713f284ba2f230a7b6f
    values-summary.json  48193a92ed36b2a62651d8f615b4f64cf9e94af3e7b820edc7b750bef5fb52dc
    zip-check-summary.json  5f76a6ecb3789d93341245f394c8493a805eaa7c291a2bfd48e96eefdbfaf5e2
    zip-extra-summary.json  7c79e830061d6fea27162152a88e90365a9610d98567bbf73e309efb96b50354
    zip-suites-summary.json  073a896a143fea769d52472b14d80aa3be5ccc975699b88ac650d502e6043771
    zip-values-summary.json  fd3edc0c8b9b58ad14e1f36ea977a9ff89046e66124f8d565d4cd54956e2a0d7

2026-12-19 版本 .25 优先组浏览器复验

Chrome 159 和 Edge 159 各测 2709 个入口。对 x64、x86 与显式 LF 的 x86
参照，每端分别匹配 13370、13425、13535 行，每表 13545 行。每表各有五行
缺少进程 CPU 时间，另五行未绑定 Windows 专属的进程启动选项，均返回状态 5，
输出哨兵未改。失败仍计入未匹配行。browser25.json 和 priority-wasm.txt
记录两类诊断、三份参照的差异与每端 133 份变异检查。

Windows x64 开发包 dev.20261218.26 与独立安装复验

本节对应 SDK26 Windows 历史归档。沿用上文 Windows 复验命令，使用两套新的
安装前缀与同一份候选生产快照。MSVC x64 Release。快照包含
297 个文件。候选目录不含 Git 元数据，打包基线取自原工作区的
3b234c8a32865b00aeed15e7933c849a217d358e。基线只标识起始提交。
基于候选本地修改生成的源码另用摘要固定。普通安装使用 CMake 和 Ninja，单独构建基础库。

开发包通过 local_sdk.py build 构建，用外部启动器将 CMake 子进程的
等待上限从 240 秒延长至 2400 秒。其他工具、编译参数与验收判定不变。
使用构建时记录的清单摘要分别核验原包和解压副本，逐文件检查 10 个 ZIP
条目、CRC 与内容。复验使用普通安装和 ZIP 解压目录的头文件与静态库。

两端各匹配 17 个 C# 14 严格入口、3 组扩展消费者、4 组值消费者及 23 组
实时差分。两端另行各编译一次 priority/consumer.c，按上文的主组步骤
运行同一份 Priority.dll 和 cases.tsv。每端 2980 个方法、
14900 行输入逐项通过。另用同版普通构建的 priority_plain.exe 复跑相同输入，
三份输出逐字节一致。结果仅用于这两套 Windows 开发
安装，不推断 Wasm、AOT、全部 C# 14 或发布就绪。以下均为 SHA256。

    普通安装  9b424f4940f089052ae5676ca658e4f1c793030626b9799ce7b7cb638e2f7509
    解压安装  ceb80a4d290da344c71d7972f1158bf3f8f44395469dd3b3c03796b1c7a6afa6
    ZIP  aae2b3b65c88326ee725b9d1bd12ccdc38e4a32648cc0eb304d798ed45c44ab0
    manifest  b51a19eecba0dbecc159bd6b771150d1bfa1e61423dcd72dec310c3ad50febc6
    生产快照  4a1856cc67e7eab9774cdf3582628a76f6234b2ff4adc3ba1c58f1fb6c8f93e9
    主组 DLL  c5cf266457af82d4cfde9ad7942af3b702c6f9dc6fbedadf9719ee377c703eba
    主组 TSV  849aa06790c4de7f6f1ca5cc3b9ba956dd483394e898db606d1f85615eaa9e5a
    主组标准输出  4e6bbb548b67312c9bf3d6f2a3c7c3193a9112a35c459b842529779fa9bfd476
    普通构建主组宿主  4648313b86125dc62eb3ea8ac1d0b93fcd623eabc3c8ff6a3c3579e5dfbf8764

SDK26 Windows 复验报告

    extra-summary.json  f82cdce2ae3eea965d62ade70170006600a7e87fcce1f95babed1ed1d4161cbc
    installed-suites-summary.json  c1675623ca4c008bffe76e4299295942a8612534fa7e6bb546f79cd2fb2c2441
    installed-summary.json  b9b96c9f7a2e1764c2ddbc26b816aa24256dee18799e73822d4ed06b842be76c
    values-summary.json  fa312dcc4245081ec91e77d2f82c95d0b05d61fcc3ef047c731da23bb93fe194
    zip-check-summary.json  1b4ce6a023b86e4eaa94edafc65e0ed803fab158e2f3ec8ecb97ba1edcaeabef
    zip-extra-summary.json  d4686a16cfdd9e071b72839f7f350408e508d5f86be7176e1752b9881b2cdf94
    zip-suites-summary.json  8f9d6380496448ab6fff19b3779b8845fd8ed8c63d046672ac8853ebb78a9a70
    zip-values-summary.json  0700e2465c881102e3fe5bf028950d731786be01dd676c7570b58785c1fac62f

Windows x64 开发包 dev.20261218.27 与独立安装复验

本节对应 SDK27 Windows 历史归档。沿用上文 Windows 复验命令，使用两套新的
安装前缀与同一份候选生产快照。MSVC x64 Release。快照包含
309 个文件。候选目录不含 Git 元数据，打包基线取自原工作区的
3b234c8a32865b00aeed15e7933c849a217d358e。基线只标识起始提交。
基于候选本地修改生成的源码另用摘要固定。普通安装使用 CMake 和 Ninja，单独构建基础库。

开发包通过 local_sdk.py build 构建，用外部启动器将 CMake 子进程的
等待上限从 240 秒延长至 2400 秒。其他工具、编译参数与验收判定不变。
使用构建时记录的清单摘要分别核验原包和解压副本，逐文件检查 10 个 ZIP
条目、CRC 与内容。复验使用普通安装和 ZIP 解压目录的头文件与静态库。

两端各匹配 17 个 C# 14 严格入口、3 组扩展消费者、4 组值消费者及 23 组
实时差分。首次运行期间应用更新中断，解压版 23 组差分和两端主组没有形成完整报告。
保留中断时的日志后，核对同一生产快照与安装摘要，重新执行这两部分。
两端另行各编译一次 priority/consumer.c，按上文的主组步骤
运行同一份 Priority.dll 和 cases.tsv。每端 3149 个方法、
15745 行输入逐项通过。另用同版普通构建的 priority_plain.exe 复跑相同输入，
三份输出逐字节一致。结果仅用于这两套 Windows 开发
安装，不推断 Wasm、AOT、全部 C# 14 或发布就绪。以下均为 SHA256。

    普通安装  30756d93aa98823031e40f3b063c4a674a85695f65a9a1ea3193dc653955502b
    解压安装  0bfbde124eef0cfbfde3fa51418c30f04ea31e7fd593333ee17e6bcdc4baa2d7
    ZIP  365ac426946bd0f56c02fd0cb006cd30681a8e9e3f7345577c99cf631581eb57
    manifest  f1f22e7fb722fea59f1f5c2f6e828a4876c6e266f595ea78a0e40f9fefbdd3ab
    生产快照  a320edb859005fff8cd58e452744300d085adc22182fb94166ab2213a67e08e9
    主组 DLL  5743043efa44957648e1eaeb8a23bd563ce9d6dee9ea48cb378b3454479233a1
    主组 TSV  0d5ad2cdcd544b393811bc5148f156c7f696082b4f24fd1fff0a7a8ffd6afdef
    主组标准输出  0f626666a9331b511438a5f80b2e18d50c9ce17d7f2bd0ea3c76e7b14e0d9035
    普通构建主组宿主  b5b61ad2250f6babe3dcce5e6ea710f97422053cbbaa6290a678bc02f5c7465f

SDK27 Windows 复验报告

    extra-summary.json  b7a84621ee3821b59324a381a9586e52de351ca741bee06eada365dabe9d6a3d
    installed-suites-summary.json  f64a6984ff9e59080aad2641db0e5364596a540cfc4b9590b120a5db706710f6
    installed-summary.json  18ee6914f7372c3944af776ab918c5687bd11ffab82ecb0b8c7dcc0d92cfb5f7
    values-summary.json  db797e56a8a15d9687087b59dcf80bbbfe737724e46d35808c8ae4ad2aa22776
    zip-check-summary.json  b0c9dee16ee4bc67f42c1a3a94fff1fa41fb4f58c00a94778373b798b18a92fc
    zip-extra-summary.json  5097d2900da32fb77481cedde8937a51e35b343862cebe6c5cf5f91df341e8a8
    zip-suites-summary.json  e8e0f0ded0a5aa6f04d08ee47ddfd5782b966a103242c3bea079725b8d202716
    zip-values-summary.json  ecca6fc36b842bb60192c660e80684489a6a3219f5f9e9995d5e776f1d5d13f7

Windows x64 开发包 dev.20261218.28 与独立安装复验

本节对应 SDK28 Windows 历史归档。沿用上文 Windows 复验命令，使用两套新的
安装前缀与同一份候选生产快照。MSVC x64 Release。快照包含
315 个文件。候选目录不含 Git 元数据，打包基线取自原工作区的
3b234c8a32865b00aeed15e7933c849a217d358e。基线只标识起始提交。
基于候选本地修改生成的源码另用摘要固定。普通安装使用 CMake 和 Ninja，单独构建基础库。

在 2026-12-20 的首轮构建中，工具更新打断了两个 CMake 任务，均未产生验收报告。
恢复时核对冻结生产快照和 131 项测试驱动，普通安装沿用这份快照的 Ninja
增量目录，解压安装采用重新构建的独立开发包。两套验证均在恢复后完整运行。

开发包通过 local_sdk.py build 构建，用外部启动器将 CMake 子进程的
等待上限从 240 秒延长至 2400 秒。其他工具、编译参数与验收判定不变。
使用构建时记录的清单摘要分别核验原包和解压副本，逐文件检查 10 个 ZIP
条目、CRC 与内容。复验使用普通安装和 ZIP 解压目录的头文件与静态库。

两端各匹配 17 个 C# 14 严格入口、3 组扩展消费者、4 组值消费者及 23 组
实时差分。两端另行各编译一次 priority/consumer.c，按上文的主组步骤
运行同一份 Priority.dll 和 cases.tsv。每端 3544 个方法、
17720 行输入逐项通过。另用同版普通构建的 priority_plain.exe 复跑相同输入，
三份输出逐字节一致。结果仅用于这两套 Windows 开发
安装，不推断 Wasm、AOT、全部 C# 14 或发布就绪。以下均为 SHA256。

    普通安装  3d93d42cc1845b2e88569e16b33df8b90768099ab8d16717b0a5fcc2244003cd
    解压安装  4139a41b1bae345cd4ebe35c5a99dd7f628f03c68053374267b99f4b3c58d366
    ZIP  79b03a4cee5ef46c301f11ef8a8f5cf5967b4d51fe3241fa8daf84cfb3e1de3d
    manifest  bdf76b95016b55c0fd0e46a02d15c38e897abe684268b8414c997c571752ef48
    生产快照  73cba41ecb9fc4363aad0f2480de7e8a3a827477eab28df1547be98f4b1e3be9
    主组 DLL  44cb6aecf63c508af2966c4de1cb0bd28ceff537dfa2399d77fa36eb6c72faee
    主组 TSV  0be926078297fddc0a645b9e3931dbb9fdf4f56215df6f6a9e329050adf5c749
    主组标准输出  ced07a2f6f385994f537e9800fea160da742336d17cf3659a18c8446fafc28c6
    普通构建主组宿主  160a37ea5fd14aee4c4671df9d43edbc50a0cf5c5d39618e99f353784469d5ee

SDK28 Windows 复验报告

    extra-summary.json  640a44bf6bd4289d1942952de9bb5968ec0ee59c1e5604bee585225221cdb2e8
    installed-suites-summary.json  0e81eb6e655c0651ce3fa4aabe7bf9378702c47cd4f43e87787f3bebf243b64d
    installed-summary.json  458f9e4826b539bb2807b2977bf1e8b045d42aa7b831b34584b45796b7958691
    values-summary.json  68eabe10f688e8986687c9d57750a9bad69383171366b222432dd6339374bf6b
    zip-check-summary.json  eea96a3a7a68c0160832536d0270d0fbb4c10f0afc66e7ecb0f340d6e33c29be
    zip-extra-summary.json  44d41b53a8e54cc4b4e4f94c570d166f3faa9fcfb141ad8582a0d13f8ff0dffc
    zip-suites-summary.json  b157bafb3631613b529ec6c5fbb8f32f6731f3bbf80db727879d7c84a3bd6114
    zip-values-summary.json  5531f83018d6b2d58deba18d3ea0e4d9e80797682f38cf55df44779c5c53b353

Windows x64 开发包 dev.20261218.29 与独立安装复验

本节对应当前 Windows 归档。沿用上文 Windows 复验命令，使用两套新的
安装前缀与同一份候选生产快照。MSVC x64 Release。快照包含
322 个文件。候选目录不含 Git 元数据，打包基线取自原工作区的
3b234c8a32865b00aeed15e7933c849a217d358e。基线只标识起始提交。
基于候选本地修改生成的源码另用摘要固定。普通安装使用 CMake 和 Ninja，单独构建基础库。

首轮 local_sdk.py 在编译独立包前拒绝了 THIRD_PARTY_NOTICES.txt。相对于
上一版，声明新增 Unicode 16.0.0 正规化数据的来源与生成方法。核对生成器
及许可声明后，更新工具内该文件的受信摘要，并保留 LICENSE 检查和换行规则。
普通安装的 CMake 输入没有变化。更新后的工具重新生成生产快照，独立构建
开发包，再对照两套安装。额外检查确认两种换行均有效，改变数据版本号会被拒绝。

开发包通过 local_sdk.py build 构建，用外部启动器将 CMake 子进程的
等待上限从 240 秒延长至 2400 秒。其他工具、编译参数与验收判定不变。
使用构建时记录的清单摘要分别核验原包和解压副本，逐文件检查 10 个 ZIP
条目、CRC 与内容。复验使用普通安装和 ZIP 解压目录的头文件与静态库。

两端各匹配 17 个 C# 14 严格入口、3 组扩展消费者、4 组值消费者及 23 组
实时差分。两端另行各编译一次 priority/consumer.c，按上文的主组步骤
运行同一份 Priority.dll 和 cases.tsv。每端 3805 个方法、
19025 行输入逐项通过。另用同版普通构建的 priority_plain.exe 复跑相同输入，
三份输出逐字节一致。结果仅用于这两套 Windows 开发
安装，不推断 Wasm、AOT、全部 C# 14 或发布就绪。以下均为 SHA256。

    普通安装  6d5fdcd47b116b48dba21a879af61387541bdc5698c961a05ecd1532038ed655
    解压安装  7348d485dd8ac5e354011a110d4cca281a2f369ef2fe67b2940cb4c8e00b7780
    ZIP  fafc7add990df889eeda413173610fde0c70380df99e0c025b2723ef78f09efd
    manifest  bfa8696fb2e9839e37c66060d91c73b3bbfe533ad1bdfffd3c85c54c2c6d63da
    生产快照  e6f9d9c08d378bd3ec045c82757d1a45812a914244caf61d5c3c09671bdcc995
    主组 DLL  ca5cca810fe155059472efe5ab82c69327830165bb195c965a63a615565ecfdc
    主组 TSV  7f21b137f5037663d56c76622c3d66956adf7a308e081168c68c79443924f904
    主组标准输出  aa7647c932e7c326b312fa644dde3d66173a7013348a96d7e1b96dc5642da0db
    普通构建主组宿主  4efd3b4b248bb1aae7d85be13ea69b88e852f0ffce1876378105c85485eb380a

本节 Windows 历史复验报告

    extra-summary.json  bf4ecb483a4efadef284a3e6971cbe26f771c71c594c37c6847307c7026a78b4
    installed-suites-summary.json  150d394a4a6308208328d0eba98b58fcad6420bbd68ede34b54fbd0877312e70
    installed-summary.json  63d61968accb951181627a7c4b1a28f76529eada959a09e302d687c57b9f7ced
    values-summary.json  a410e4dda2d3e77df8e0c51017da539f9020ab597a70ff3b6e3ee5797efa9087
    zip-check-summary.json  c1d4ea69d6e026b8706b0157db728138a2ff2d2103831084730a68ed076eecf4
    zip-extra-summary.json  ae364fedcfff757d9c9ae23a46a469fed0c5242ecaf71000c41492df7e9da49b
    zip-suites-summary.json  7afcbba816b9ea08266f0a1b9dbff2be29e3e8c235ed13d5bac85f3e50e2631e
    zip-values-summary.json  4f65a0d0e7f8fcd54bbe2f83a150ba7a6ae04196ae0e2bd1c15d6d54435d3166

2026-12-26 · 原版 BCL 第二阶段和 dev.20261226.bcl2

在 Windows x64 使用 MSVC 14.44.35207、Windows SDK 10.0.22621.0、.NET SDK
10.0.403，在仓库外对同一生产快照独立构建 Release 普通安装和格式 3 的 /MD /O2
开发包，BUILD_TESTING=OFF。保留构建时打印的清单摘要，复验原包、ZIP 中 10 个文件
的 CRC 和逐文件内容，再独立校验解压副本。本次从头 prepare 了 extra、values。
按上文 run.py、extra.py、values.py、suites.py 命令分别复验两个来源，均通过 17 个
C# 14 入口、3 组扩展、4 组值消费者、23 组实时差分。test_preflight.py 6 项通过。

两个来源各用 run.compile_consumer 编译 ../priority/consumer.c。测试目录中只使用
安装头库，运行时路径只含 System32。$fx 是 10.0.14 的实现目录，$inputDir 指向
同一份审计采集的 priority 目录，$client 是每套独立 C11 宿主。按以下顺序显式提供
依赖，两个来源各通过 7114 个入口、35570 行。标准输出与审计宿主完全一致。
详细边界、方法选择及版本要求见 docs/evidence/bcl-phase2.md。

    & $client --load "$fx/Microsoft.VisualBasic.Core.dll" --load "$fx/System.Runtime.dll" --load "$fx/System.Private.CoreLib.dll" "$inputDir/Priority.dll" "$inputDir/cases.tsv"

以下均为 SHA256。

    生产快照  11e690a397ddae3b6eed469f07518c1933840c02a68b3a08f746eacd50678b9d
    普通安装  f23c00c9e0759c8e5b5bb00578c1eadbcfcaec6d6f1515428992991d7d139d61
    解压安装  16d8e40550310528c2220f5607dbd77951ff82fdff700cb6a43334282e1de724
    ZIP       70fd3ae6e9123b8abb214fdbe47b28983087c049dbb615791cace2f3e7f1765b
    manifest  4aac7cfa2cfad00675372b9d2f560f1b3d5c95982dfb0c37a50e7c8aab3ccadf
    extra     8da83aa260fb963b05927718bb805db89b16be94e9a9a82a5ec707642d42e2ab
    values    829d685df91eef71b01ba971206953cc2f70ac561d95037d4497f6a82cf40415
    主组输出  92c36897a1a31c5eb42832a0a6e72d931be80774d0251bf299d623acabb48c8d

第二阶段 Windows 复验报告（历史）

    extra-summary.json  82f326ad217b3570e513e334c5e665a98c1195287cade10250f3d7ded576fd18
    installed-suites-summary.json  ee4aeabcbaabfdbc1316b3051f8be64ca168a47e13503143eccf0ad13df542bb
    installed-summary.json  9b43eff34384d8a8707dc817e9ebafd1edb9382742a0f90954d00f6e50fb238e
    values-summary.json  1d4d8ba443ca2dfc595924211e7b9dc53621d3352d5f98d05176bce68f8b382a
    zip-check-summary.json  3659e412c2acbf068cc747061305a1ea51fe70e36b168ca13ed59e6b03c00b29
    zip-extra-summary.json  d18901bf7d31ed3cfc7adbd15e7dc526ea10c1fdd1187f7a4eb09e404447405d
    zip-suites-summary.json  1988fbbbc07d51a5419528a32f92fd7a55e97149b41fd6ea1e3773fe91a45733
    zip-values-summary.json  54c906d5d2cd8dafafa840c1b5c6f4ea664be1439458025dfedd1e3b2f89a7a9

2026-12-26 · 原版 BCL 第三阶段和 dev.20261226.bcl3r5

Windows x64，MSVC 19.44，.NET SDK 10.0.403，Microsoft.NETCore.App 10.0.14。
按第二阶段同一流程构建独立 Release 安装与本地 ZIP。使用本批 manifest 摘要，
先校验 ZIP 的十个成员及解压副本。run.py 建立本批 oracle，解压组用同一 oracle。
对已锁定的 extra 和 values 夹具分别用 replay --fixtures 和 --fixtures-sha256，
按前文 suites.py 命令复跑，两个来源各通过 17 个 C# 14 入口、3 组扩展、
4 组值消费者和 23 组实时差分。另对两个来源分别编译 Stock 和 priority/consumer.c。
Stock 每组通过 16 个单行、11 个批次行和 5 次预期拒绝。主组按第二阶段相同的
依赖顺序，各通过 7114 个入口、35570 行。详见
docs/evidence/bcl-phase3.md。未发布开发包，未覆盖 Web 端。

以下均为 SHA256。

    生产快照  c8ab8de2fc182da25bfb3c1fb12e5e6e0987ada16dd8ff7dd4d5843f70abb886
    普通安装  b72cb289a8d02f81d403f1c5374a3cdd59337d60f067a7d461114f6aa59e2833
    解压安装  4da432c202ead1f7fe8bb4f21ae2260867cf911b561d3167d4216c4a3b522be1
    ZIP       f79f844b1a138d545f94286dd760e4f3d876c35f40df993e849a9475f14bcd7d
    manifest  45908cc576ef360e0466f4f5c4bfb876ebb6232afb53da324983c6288e2c2d96
    extra     75e3d6cc0e5266ebd9cea5b7ca52b22d7d6e1fe82dddc88e016f1153b95b82f2
    values    0ffcb9b5ad192368adc5fd917348081190a5bae78b9757e416711a06b7aff31a
    主组输出  92c36897a1a31c5eb42832a0a6e72d931be80774d0251bf299d623acabb48c8d

第三阶段 Windows 复验报告

    extra-summary.json  8b9f6d7d73289412060793f9364560e468350869a7bf642ee6f5c3bd435bf749
    installed-suites-summary.json  eba853630b5a4099e03f98f766506f659967166fd707df128f4501603fdf29ff
    installed-summary.json  e845f3ead99f54d527c25111d5b439c19b5ea2212f4ce15d8d7e1ef1f1cf29d0
    values-summary.json  030cdb31e56bfb1dd9654a9ea340b5e8abed2c5ea52e9c16c751ed0110b53879
    zip-check-summary.json  3aedadca2b761328dd49b3b70683e820dd6da8ccf7c23f1a4a5aaba874f02866
    zip-extra-summary.json  2d453c7bd2bf7feb6a14c83f0a115ba115298b5d81fa59eb4711c5b1e20c1f33
    zip-suites-summary.json  c77612091c33cf1db04e2586f7ae15dc15092bd34df23a95b41bfea9c546e77f
    zip-values-summary.json  3d32d4c32d4a9ab5782a55b30d74e5ae7693bf17393fa2245e61a9f5a7643b0e

dev.20261226.bcl3r6

Windows x64，MSVC 19.44，.NET SDK 10.0.403，Microsoft.NETCore.App 10.0.14。
在上批流程中使用下列本批摘要。独立生成和验证本地安装包，核对 ZIP 的十项清单、
CRC 和解压后的每个文件。安装版提供本次参照，解压版复用同一参照及夹具。
两个来源各通过 17 个 C# 14 入口、3 组扩展、4 组值消费者和 23 组实时差分。
各自重新编译的 Stock 消费者核对 16 个标量、11 项批处理和 5 项批拒绝。
priority/consumer.c 显式加载 Microsoft.VisualBasic.Core、System.Runtime
和 System.Private.CoreLib，每版各通过 7114 个入口、35570 行输入。
abi_errors.py 另核对每版 179 项公共错误、异常位置与恢复断言。
详见 docs/evidence/bcl-scale.md。开发包仅用于本地验证，未发布或用于 Web。

以下均为 SHA256。

    生产快照  179752e282f9ce918763ddbec2c0eb51fa4b7cebeba8a77e4a73b3b72980c05e
    普通安装  41454e3c9d3f0f0839525369bffc61abc659f9deb5992f503b6a7f1063dcbd03
    解压安装  76f1a799f9be8b5209e55993e4c33eb651d4ba1f721a97eeb2c3da69b03d6886
    ZIP       cb0b83faaa0918a0d338dec0cde1aa9c13e9f5054784f3e5f3d6e02cf3ecbfe9
    manifest  f5c9647d3770f9c89ec3a8b074922fbdc8bf4165905ed8d994f73d42d9ef38f0
    extra     75e3d6cc0e5266ebd9cea5b7ca52b22d7d6e1fe82dddc88e016f1153b95b82f2
    values    0ffcb9b5ad192368adc5fd917348081190a5bae78b9757e416711a06b7aff31a
    主组输出  92c36897a1a31c5eb42832a0a6e72d931be80774d0251bf299d623acabb48c8d

Decimal 按值调用与范围限制 Windows 复验报告

    extra-summary.json  864df33bf1f8b56faede651e14834909546749c97d202e9cf4078c8c7b480795
    installed-suites-summary.json  782584e30a11674e4fe4c4e3192bfaf9408fe5e2131f1a30c889d09c4d3786ca
    installed-summary.json  a3cefcc3eef1d5fa76c0f3384a22b2bbcab6252d2fd3312d2a2b4143e12161fd
    values-summary.json  df379aa81e3bdcc03a0eea231150f906af782f9023959a237cbb5d4a60870dab
    zip-check-summary.json  8153e22ff916f0ac929835827ed06abc158aa63de7843655c422fc97d5c1c21f
    zip-extra-summary.json  ced0bc183c608a43287b7befb86953a40aff035aeec1dd9e4d90ae7cd049057b
    zip-suites-summary.json  1eede0be7812b17d3c68151b01337e9de2bca9e1a09bff6dce0f73c35bd37e87
    zip-values-summary.json  ef3be0567ccaa92fa63cd60eedefc686d0f9c8c18bc0d7f23c439a16b622deda

dev.20261226.bcl3r7

Windows x64，MSVC 19.44，.NET SDK 10.0.403，Microsoft.NETCore.App 10.0.14。
在上批流程中使用下列本批摘要。独立生成和验证本地安装包，核对 ZIP 的十项清单、
CRC 和解压后的每个文件。安装版提供本次参照，解压版复用同一参照及夹具。
两个来源各通过 17 个 C# 14 入口、3 组扩展、4 组值消费者和 23 组实时差分。
各自重新编译的 Stock 消费者核对 16 个标量、11 项批处理和 5 项批拒绝。
priority/consumer.c 显式加载 Microsoft.VisualBasic.Core、System.Runtime
和 System.Private.CoreLib，每版各通过 7114 个入口、35570 行输入。
abi_errors.py 另核对每版 179 项公共错误、异常位置与恢复断言。
详见 docs/evidence/bcl-mixed.md。开发包仅用于本地验证，未发布或用于 Web。

以下均为 SHA256。

    生产快照  d68c19e0c0a1c3e47a007085f37cae803ff8f005e88c566d22bfbc7457c86617
    普通安装  8a607d3a9d276019e7ea654c08011d12d9e81102955115d925228ecfe0c74aba
    解压安装  c6a8d79a17b23356956cdf52a2cb5844994c967097cf87375b055b80f2a38ef6
    ZIP       ca9ae518b2b3c536d6d270cf55ac0e0ca12153f8bf2f9415adf880a890432c6b
    manifest  be618bcd7a1f3d47c863f2e0042d3b91fd16e34bee4e3590b2539a564d50e4d0
    extra     75e3d6cc0e5266ebd9cea5b7ca52b22d7d6e1fe82dddc88e016f1153b95b82f2
    values    0ffcb9b5ad192368adc5fd917348081190a5bae78b9757e416711a06b7aff31a
    主组输出  92c36897a1a31c5eb42832a0a6e72d931be80774d0251bf299d623acabb48c8d

混合声明直接调用 Windows 复验报告

    extra-summary.json  426ffbb8f8d636d19be8461eccf02e8c6e1a4ec4d8607ba58c1ac7dca5b42d33
    installed-suites-summary.json  8e45b1bef698bdf7d672effde40fc12b74fa56e1422e371f6fc30c4909666ffe
    installed-summary.json  05ad892b63b5306cb8c17818e89729b9dad8c226810f7edb8bc9002ff4ff4263
    values-summary.json  498eba6bacbc09c864a9c9270e2a64559bdc5ad23f8c6b0dd978fac8cbf6c4ae
    zip-check-summary.json  3fff0c80c233fd73ecacc26786934e2b3f27d198fd8ca9236a14b5147dde27eb
    zip-extra-summary.json  47d254d5e055f22c1e01fc505d80077265cab3ca1a58762b4c8a54b25d41c7b1
    zip-suites-summary.json  1bd10a92cbcbf28f6798d4699de2ca14d325ee6572518a659878e2ffd1baf836
    zip-values-summary.json  28c72f586d7757628db533a92f6a0884d7705cd0bbe8ce206a0122be6c27bf27

dev.20261226.bcl3r8

Windows x64，MSVC 19.44，.NET SDK 10.0.403，Microsoft.NETCore.App 10.0.14。
在上批流程中使用下列本批摘要。独立生成和验证本地安装包，核对 ZIP 的十项清单、
CRC 和解压后的每个文件。安装版提供本次参照，解压版复用同一参照及夹具。
两个来源各通过 17 个 C# 14 入口、3 组扩展、4 组值消费者和 23 组实时差分。
各自重新编译的 Stock 消费者核对 16 个标量、11 项批处理和 5 项批拒绝。
priority/consumer.c 显式加载 Microsoft.VisualBasic.Core、System.Runtime
和 System.Private.CoreLib，每版各通过 7114 个入口、35570 行输入。
abi_errors.py 另核对每版 179 项公共错误、异常位置与恢复断言。
详见 docs/evidence/bcl-signed.md。开发包仅用于本地验证，未发布或用于 Web。

以下均为 SHA256。

    生产快照  4d3980b5d5eee1e132439c26537520a59120b366ff30a9e4d764d1f64a8f6033
    普通安装  c371b44d438ace1b8cab1a284b1306216332d081cefb63e9eb582706e38aff39
    解压安装  8be95f666e1b8c1cbe28b1c552a0adb783449e8f376500ad48fb44afbc59e588
    ZIP       67b819f9e5aef5ab68fb90c35db4d0043f8cbeb598343d94e28c3996e98084f1
    manifest  ba46b46e7e54e4660a2ffb444610b90c714423c59583b79d41d83c87fa769ba7
    extra     75e3d6cc0e5266ebd9cea5b7ca52b22d7d6e1fe82dddc88e016f1153b95b82f2
    values    0ffcb9b5ad192368adc5fd917348081190a5bae78b9757e416711a06b7aff31a
    主组输出  92c36897a1a31c5eb42832a0a6e72d931be80774d0251bf299d623acabb48c8d

符号位与有符号位转换 Windows 复验报告

    extra-summary.json  9df781da0f69f72d5094c1d7475a7d425da22603f06643c4c12969ea773eefc2
    installed-suites-summary.json  3b2e33230375144fa466fd1cf024cd49b5020b4711138087782b6c7efb219332
    installed-summary.json  74ec1ee2ad4b19385f5296ee83271eafe4c9284148b9f1ab37a148ee81ae1a3c
    values-summary.json  60349d5a64dcbf2628b26936e330049adb47a26f3f434bc8f7f742a6cb1b20bf
    zip-check-summary.json  0fcf347e4e78695ecc5609985729e03f539a7023646572d61f8085b105a83120
    zip-extra-summary.json  adb84a57c5949571ec0aa633a105f8f5d477f6a07810f93fe106053c9ad644da
    zip-suites-summary.json  a096374af38e3bd56c578a898fb05bb44e990a0102f00970a1bf56e6b2be31e3
    zip-values-summary.json  d8d85bfddddc6b2dfc85b5cdba37686d5d94fcd80f02f7057dd8e66fc942655d

2026-12-27 · Windows x64 双来源独立安装复验 typed.kitq1

基准 3b234c8a32865b00aeed15e7933c849a217d358e 加未提交源码。MSVC 14.44.35207，
SDK 10.0.403，Microsoft.NETCore.App 10.0.14。普通安装来自 relQ 的 Release
构建与 cmake --install $b --component NovaCLRBase。另一份从同一源码独立
执行 local_sdk.py build、verify --cpp 和 export_zip.py，解压后逐文件比对，
再对解压目录执行 verify --cpp。两份安装各有自己的库摘要，未混用头库。

在仓库根使用本页列出的 run.py、extra.py、values.py、suites.py 命令。
安装组先执行 run.py 并保留 oracle，两份数据分别 prepare 后记录 fixtures.json
的 SHA256。ZIP 组用独立固定的 manifest 摘要和同一份 oracle、fixtures。
每组 17 个语言用例、3 个额外套件、4 个值类型套件及 23 个实时消费者通过。
离线检查使用 python -B tests/compat/coverage/test_preflight.py。
六项离线测试不能代替宿主执行，公开声明缺项由 preflight.py 另计。

以下均为 SHA256。

    输入快照  a687c3134fc8880e5fde89b67a07a5fcd7694785928bf53e3fcc027bc4290c3d
    公开头    c220a94bf93c400f0fb1a7d88bc4a66a3a9bcd8222d2cf7754b2bd98b03aea68
    普通安装  e7215902b73548ad81707204814e9f0184d9914dc4b5f7ea21aaee5d58f55196
    解压安装  209e063a79087fcaefaad02224a1cd6287831255027514436550cc91051f7732
    manifest  f595eefd20c2ecfd52d8cf89ee58470194133e510e86560ea2c02f5546e4d1cf
    ZIP       d5e4d20578b49a1653fb2d95b3beaf9e5e48de79d8a0d3bc8cfd6a9ece4364dd
    extra     378d9e3cec909bc5017451e08a3fd4654a8759d552dfe9d24fd4a243754da811
    values    e9c6953a787096c569565ba66ce0376c0ee949562ef0cdf302969656f5ce92cc

    installed-summary.json  66f8ae1f5d4864c02ef1463726e293ac29f5074551782eceb66e3e8b99932b8d
    extra-summary.json  058d6acec2cca16d33e3bd6a8035e7ee4bfde8a2395ce04fb2bf1fa1a1ac84c4
    values-summary.json  4067a3642a9d0850cf667022ad2e9c9fdc95db9402d58c41d4877fb5039226fc
    installed-suites-summary.json  b19c2a6ab94f6933cfb312d0ef566f81521078bb0543adabf0f76ebb3bb0ef81
    zip-check-summary.json  87dedb0c224eba285e4571e97091051c2e1c2fbe69e354e705c124696c701be0
    zip-extra-summary.json  4259deb49db34430ff2872cc523cd54aaf1f52b8c4c85531d24313eac3e66ad4
    zip-values-summary.json  6fcdfedaa595aad6fa6c24ae26c05a5cf61b136ca868bbd16a9ec5e18832bf97
    zip-suites-summary.json  cfe783e71a4cee8331f8db43427c4376506d89c6ed2547b657fd9fee9f504c7b

2026-12-27 · Windows x64 双来源独立安装复验 typed.kitr1

基准 3b234c8a32865b00aeed15e7933c849a217d358e 加未提交源码。MSVC 14.44.35207，
SDK 10.0.403，Microsoft.NETCore.App 10.0.14。普通安装来自 relR 的 Release
构建与 cmake --install $b --component NovaCLRBase。另一份从同一源码独立
执行 local_sdk.py build、verify --cpp 和 export_zip.py，解压后逐文件比对，
再对解压目录执行 verify --cpp。两份安装各有自己的库摘要，未混用头库。

在仓库根使用本页列出的 run.py、extra.py、values.py、suites.py 命令。
安装组先执行 run.py 并保留 oracle，两份数据分别 prepare 后记录 fixtures.json
的 SHA256。ZIP 组用独立固定的 manifest 摘要和同一份 oracle、fixtures。
每组 17 个语言用例、3 个额外套件、4 个值类型套件及 23 个实时消费者通过。
离线检查使用 python -B tests/compat/coverage/test_preflight.py。
六项离线测试不能代替宿主执行，公开声明缺项由 preflight.py 另计。

以下均为 SHA256。

    输入快照  6f6576dd15005dd4416b67e539cd16cfdab50605cbd889a0e6e9d4fd0a96afe9
    公开头    c220a94bf93c400f0fb1a7d88bc4a66a3a9bcd8222d2cf7754b2bd98b03aea68
    普通安装  3c904a86f2caceb900be38f836327aa5a00bccfb2e5481fb10482c6d93d4ebb7
    解压安装  2b71d10f359c601334a2767e9990aeb5d9290e3778b4c237255bcaa6d176683a
    manifest  c2dfe1ba5a972b9eda6ff425c34dcfaef38e75d88300886a441c767a4372a798
    ZIP       3563b069a214363c37a2b84e9d58ff2713763b7add055fe05a2da6e4d3999e0e
    extra     71614faecd56891146ccfeceb5906682baddf2e2deff9fb89b52dce1769ecf10
    values    3323d4b5b7951df313c622189d098853eefd5a5a1250825faf31ae56fbb18269

    installed-summary.json  ac3428dd8af2683ed0b586f8cc93b99d7ad0c5a03dd1a683bf5d31c7f15e7c9d
    extra-summary.json  6f2ae316eab50bd74a309bdda60d879ecc9703b363a01e1c049f25660a2a90fd
    values-summary.json  ba55cbcaa708890db94260b7f3e9a13a79935bcb9eace28686e89d500965bbab
    installed-suites-summary.json  a4a343fa6504f6f284152bc406c0b10bf7fa10346e68abc97635f5bd6da5bdd8
    zip-check-summary.json  a22f4910e8153b4e966e5f4a9075c69425fe4cb9058a6d0174eee492c4dcfb56
    zip-extra-summary.json  c48e90de3a9157ff71d3725fefb5e837ad75d3bfe1ed9ca8a15f99cf8601102a
    zip-values-summary.json  729f0b13c98c26f31721dc433f70502ca4e9fbc181c975eaf81d552d55536b7c
    zip-suites-summary.json  6cd1af177253d59dae2a48e6c37d0173a2899acbecb1a59669fab327cd51ff68

2026-12-27 · Windows x64 双来源独立安装复验 typed.kitu1

基准 3b234c8a32865b00aeed15e7933c849a217d358e 加未提交源码。MSVC 14.44.35207，
SDK 10.0.403，Microsoft.NETCore.App 10.0.14。普通安装来自 relU 的 Release
构建与 cmake --install $b --component NovaCLRBase。另一份从同一源码独立
执行 local_sdk.py build、verify --cpp 和 export_zip.py，解压后逐文件比对，
再对解压目录执行 verify --cpp。两份安装各有自己的库摘要，未混用头库。

在仓库根使用本页列出的 run.py、extra.py、values.py、suites.py 命令。
安装组先执行 run.py 并保留 oracle，两份数据分别 prepare 后记录 fixtures.json
的 SHA256。ZIP 组用独立固定的 manifest 摘要和同一份 oracle、fixtures。
每组 17 个语言用例、3 个额外套件、4 个值类型套件及 23 个实时消费者通过。
离线检查使用 python -B tests/compat/coverage/test_preflight.py。
六项离线测试不能代替宿主执行，公开声明缺项由 preflight.py 另计。

以下均为 SHA256。

    输入快照  4d4c53e79b123c8bc81ca5bda3929334397c2f81a784b0411b918683d1fab646
    公开头    c220a94bf93c400f0fb1a7d88bc4a66a3a9bcd8222d2cf7754b2bd98b03aea68
    普通安装  5ae852eaab89ba1f53cd08c7b72eb75738ec020a520756cfa10d2074d0a5441b
    解压安装  502df4df5e5a86d2d1c2a00bcff9c2a9b0eba8532998a1f6aa375b6c9bddd4ac
    manifest  c0bd9a5de474055181e4774c49617aaadd8ff979151455788f215bd87feb9f84
    ZIP       4f506365cf211527d626fa4c40949e80fe12aa5c0f9cecaee3d151e1d2b35010
    extra     82bacf7685130579231cf4cec01ee68663dc3795e9dd56e115e4f449d874e617
    values    0176c4efe7072f3b4691d50e681d5188e9a71548bef4fe6228cafeb4aa5da58f

    installed-summary.json  bda18b5b40cb7a21376afc6a77e78abc587ae4e8b08420fda101da3a1dc9c555
    extra-summary.json  6dc4c82f5254ecddb3d5ca7d33a0b9994ff859822df05a73c6d014e6ba481658
    values-summary.json  aa3c4d14ebb9e61e70a9e9e1fb7b134c975a0bd0d493e434b99e24ac93737fe4
    installed-suites-summary.json  dc8d445d842f0026cbe0ef2f8a9be4bddf1d3aad5ec72f923add1ddfb103604d
    zip-check-summary.json  e06a70182dcb5c333dca21fde850b76066b271faee47e9757496df8f0eafba94
    zip-extra-summary.json  86fda5b353fa165144d243f35f87372c793a3a94c9fc1eb694670d7492ceb219
    zip-values-summary.json  926ae12118ee624379f4f40633297b8c999807a43a707950e56f181ae1e07329
    zip-suites-summary.json  b8f7447fa95e36b5b81d940c739aecb140a7c00fa19850f662aacf19e35a021b
