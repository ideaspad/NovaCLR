TASK-048  受控进程信息和进程级环境

设计和约束
1. 只运行独立 Windows 测试组件。父驱动启动单独的微软参照和原生子进程，
   子进程环境块显式构造，不复制父环境。引导目录取自 Win32，业务数据只用随机前缀下的合成值。
   父驱动不枚举、不打印、不修改用户、系统或父进程的任何环境变量。
2. 命令行只传随机前缀。启动哨兵缺失时必须在执行测例前退出。原生组件另检查每个变量名的前缀，
   拒绝作用域外的读写。没有用户或系统持久化目标，不读注册表，不打开其他进程。
3. 在本进程内对照 .NET 10 的进程 ID、进程与操作系统位宽、系统页大小、换行符和计时单调性。
   每个 PID 只与其直接创建的子进程句柄核对。按顺序比较继承的合成初值、缺失、空值、删除、
   大小写、非 ASCII、长值和非法输入。失败后核对值未改变；第二轮新进程须重新得到初始值。
4. 等待并核对受控退出码，超时或不一致时标明失败的操作，不转储环境。组件不接入公开宿主，
   不宣称支持通用进程管理、事件、权限、注册表、系统跟踪或跨平台实现。

复验
从仓库根的 x64 Developer PowerShell 执行下列命令。需要 Windows、Ninja、Python 3、
.NET SDK 10 和已安装的 Microsoft.NETCore.App 10.0.10。构建上限两个并行任务。

cmake -S . -B build/process -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
cmake --build build/process --target compat_process --parallel 2
ctest --test-dir build/process -R "^compat_process$" -V

测试子目录直接编译 src/bcl/net10/process/process.cpp，不链接宿主。也可单独编译复验。
$root = $PWD.Path
$out = New-Item -Type Directory -Path (Join-Path $env:TEMP ("nova-process-" + [guid]::NewGuid()))
Push-Location $out
cl /nologo /std:c++17 /W4 /WX /utf-8 /EHsc /O2 /MD /MP2 "/I$root/src" "$root/src/bcl/net10/process/process.cpp" "$root/tests/compat/process/process_test.cpp" /Fe:process_test.exe
Pop-Location
python -B tests/compat/process/verify.py --native "$out/process_test.exe"

隔离和判读
SDK 构建仅在临时目录生成参照。每轮二进制探针用独立进程启动，启动环境显式传入 Win32 获取的
系统引导目录、随机命名的合成初值以及可选的启动哨兵。无需配置任何环境变量。缺少哨兵时两端
均以 77 退出且无记录。带哨兵时各以 23 退出。驱动检查 PID，比较其余 33 行后丢弃临时输出。
退出码 23 是测试程序正常返回值，验证驱动成功仍返回 0。探针子进程超时只终止该次创建的子进程。
作用域只限制名称，无法隔离同进程其他线程的读写。只在新建且一次性使用的测试子进程中调用。
两个子进程均不请求 User 或 Machine 目标。原生侧在系统调用前单独验证跨前缀合成键的读写拒绝。

2026-12-18 作者自检
3b234c8 加本轮工作区改动，Windows x64、MSVC 19.44 /W4 /WX /O2 /MP2、
.NET SDK 10.0.403、参照 10.0.10。独立编译成功，verify.py 两轮 34 项逐进程比较通过。
每端两轮退出码 23，另有两次拒绝启动退出码 77。页大小 4096，进程与系统均为 64 位。
空值保留空字符串，null 删除；重复删除缺失键不报错。5001 个 UTF-16 单元完整读取，含 NUL
的名称和值取首个 NUL 之前的部分。空名称、等号、首个 NUL 和 null 名称的异常种类及原值一致。
独立 process_test.exe 的 SHA-256 为 5f80fb0ea58cacfb96e84b5b337dbc0e7b259acc5132db5480c5bde35010c062。
初次 CMake 生成时另一目标 volatile_exec 尚缺 consumer.c，未进入编译。待该文件就位，
按上述命令在隔离的 Release 目录构建 compat_process，CTest 通过 1/1，与独立结果一致。
