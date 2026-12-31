# R0 独立宿主与安装包复验

2026-12-30（UTC+8） · [TASK-066](../tasks/TASKS.md) · [TEST-066](../development/acceptance.md) · [R0 设计](../design/025-kernel-host.md) · [K01、H1、H2](../development/kernel-validation.md)

**验收范围**　只执行本仓库 R0 新静态库，通过独立 C11 客户端检查安装、版本、错误、诊断和创建关闭。C1 只验目标与 ABI。R0 无 DLL 入口，不执行托管指令。微软与 LeanCLR 均不参与此构建或链接。没有启用多线程托管执行。

## 1. 重建输入

Windows x64，MSVC 19.52.37032，CMake 4.5.2，Ninja 1.13.2，Python 3.11.9。基础修订 `0368fc229ddc65b356ed3cb96ae0cfa1dd1f6567` 加本次未提交工作树。仅取该提交无法重建新内核。在已配置 x64 MSVC 的 PowerShell 中从交付源码根目录运行。

```powershell
$evidence = Join-Path $env:TEMP ('nova-r0-' + [guid]::NewGuid())
python -B tests/kernel/verify_install.py --toolchain msvc --out $evidence
if ($LASTEXITCODE) { throw 'R0 install verification failed' }
foreach ($config in @('Debug', 'Release')) {
    ctest --test-dir "$evidence/$config" -R '^kernel[.]ownership$' --repeat until-fail:20 --no-tests=error --output-on-failure
    if ($LASTEXITCODE) { throw 'owner race failed' }
    ctest --test-dir "$evidence/external-$config" --repeat until-fail:10 --no-tests=error --output-on-failure
    if ($LASTEXITCODE) { throw 'consumer failed' }
}
```

[验证器](../../tests/kernel/verify_install.py)会在新目录中保留构建、安装、独立工程和反例。目录已存在或指向仓库内部时参数检查退出 2，不写入。查看各构建目录的 Testing/Temporary/LastTest.log、外部目录的 consumer-deps.json、构建目录中的 Ninja 依赖及安装清单。手动单配置命令见[实施单](../tasks/055-single-kernel.md)。

## 2. 作者自检与隔离复跑

**最早失败**　先加入 C11 消费者。尚无新头时，`cl /nologo /Zs /W4 /WX /std:c11 /TC /utf-8 /Iinclude tests/kernel/consumer/main.c` 退出 2，C1083 找不到 novaclr/api.h。只指向空前缀的 CMake 配置退出 1，缺少 NovaCLRConfig.cmake。提供头和安装包后，以相同调用要求通过。

| 范围 | 可复验观察 |
| --- | --- |
| 完整工作树，默认 Release | 只产生 novaclr.lib 和三个测试程序。CTest 3/3。另测 BUILD_TESTING=OFF，唯一库仍能独立安装，外部 C11 1/1 |
| 最小源树，Debug 与 Release 分开 | 每个配置 3/3。迁移带中文和空格的安装路径后，另一目录只用 C 编译和链接，kernel.consumer 各 1/1。头和库由同一配置提供 |
| 二进制与依赖 | 每个包恰有一个头、一个库、三个 CMake 导入文件。实际归档只含 api.cpp.obj 与 lifecycle.cpp.obj，两个成员均为 x64。外部 C 函数仅 ncr_query。表长 32，三个指针偏移 8、16、24 |
| [C 断言](../../tests/kernel/abi/contract.c)与[外部消费](../../tests/kernel/consumer/main.c) | 错主版本与过长表不写指针，拒绝错误线程后原所有者仍能关闭。两线程的诊断分开，容量零、差一、精确和尾部哨兵正确。过期句柄不能关闭新实例。库内连续重建 1,024 轮 |
| [并发](../../tests/kernel/abi/ownership.cpp)和[末代次](../../tests/kernel/abi/generation.cpp) | 每进程 32 轮，每轮 8 线程同时尝试创建。持有胜者至所有尝试结束，恰好一个成功。两配置各重复进程 20 次，共 1,280 轮。外部 C11 各复跑 10 次。内部单槽最后一个可用代次关闭后持续拒绝再创建 |

**检查修正**　曾在中文 MSVC 环境发现外部工程 `ninja -t deps` 的 main.c.obj 依赖数为 0。不能把空图当通过。库内以 /sourceDependencies 生成的 Ninja 依赖取证，外部工程保留直接编译报告并显式依赖安装头，交叉检查编译参数、归档、链接和导出配置。[检查实现](../../tests/kernel/dependencies/audit.py)不解析本地化的包含提示。

## 3. 反例和恢复

| 干扰 | 预期与实际观察 |
| --- | --- |
| 请求缺失的历史 SDK 扩展、Debug 和 Release 双向混装 | 分别在根配置与外部查包时拒绝。改用正常选项与匹配包后通过 |
| 在隔离副本中使 runtime 通过模拟的 metadata 头间接包含 interp 私有头 | 可以编译，实际依赖图报告 lifecycle.cpp 多余头。撤销后重建图恢复 |
| 外部 C 工程包含私有头，或只增设未使用的私有搜索目录 | 前者被编译器报告检出，后者被编译参数检查检出。恢复后两次均再次运行外部测试 |
| 已有对象增加不带项目前缀的 C 函数 | 归档成员不变，外部符号检查报出 unrelated_symbol。撤销后仅有 ncr_query |
| 把离线工具直接编入归档，或把它作为独立库传给消费者 | 分别被成员清单、导出接口和最终链接输入检查拒绝。恢复后重新安装，在新目录重新链接执行通过 |
| 修改声明、状态码、ABI 文档、错误目录与两份样例 | [六个隔离反例](../../tests/kernel/test_contract_docs.py)逐个拒绝，每次恢复原件后复检通过 |

**完整工作树隔离复跑**　作者用 `git ls-files --cached --others --exclude-standard` 枚举跟踪和未忽略的新文件，共 6,512 份，逐一复制实际内容至仓库外的新目录。另用独立 Python 3.11.9，确认 sys.path 没有原仓库路径。依次运行 `python -B scripts/check_docs.py --all --toolchain msvc`、第 1 节的安装验证、[独立参照](kernel-contracts.md)第 6 节。三个步骤退出码均为 0。文档覆盖 155 页和 66 条追踪关系。安装仍通过两个配置、七项依赖干扰与恢复。微软进程两组观测与原目录一致。

**包的二次迁移**　把上述两棵安装树按 Debug、Release 分开，与独立 C11 工程、许可说明及摘要清单一同在本机压缩。另在含空格和中文的空目录解压，校对清单列出的全部 15 个文件。分别以包内 consumer 为源码目录、对应配置的解压子目录为 CMAKE_PREFIX_PATH 构建。两个配置各通过 kernel.consumer 1/1，清理消费端构建后重编复测仍通过。未依赖原工程的构建目录。

**交叉复跑**　另一位参与过架构讨论、未编写本次 R0 代码的复核者，在独立新目录执行基础文档检查及上面的安装验证命令。默认 Release 与双配置隔离测试、外部 C11、七项依赖拒绝和恢复均通过。此轮未重复全套参考检查，未主张陌生接手验证。

上述退出码为各步骤自身结果。总验证仅在所有预期拒绝和恢复都成立时返回 0。作者自检和作者换目录复跑不算独立接手。未验证异常注入下的系统锁故障、非 Windows 工具链、Wasm、移动端、跨库副本、托管回调、结构化业务失败及性能。本次包只供本地复验，未发布。

## 4. 定位同一输入

按下列顺序取文件实际字节的 SHA-256，逐行拼为相对路径、一个空格和小写摘要。每行含末尾 LF，再对整段 UTF-8 无 BOM 文本取 SHA-256，得到 `922957e5a6ec2b8b87b5e067933d66b7f738a4c4863c09cb59aeaa045a4b7b04`。用于判断是否同一批源文件，安装目录与编译时间可变，不要求跨目录二进制逐字节复现。

```text
CMakeLists.txt 7610c1483c8f17b73cb7969a1dad16577ffbec3877737b1ee81daf687d1a3e38
cmake/NovaCLRConfig.cmake 4a15d9c8db304627d5e6b319fa762e9f68e06d255755eb4e74e8b72ec63aa639
cmake/msvc_dependencies.py a250089073ab007bed1c3027d24df4bc61e70509b3559b7fd8cba5b588d89e25
include/novaclr/api.h ebe23a5a57471247f98bab19db0599d0cf4e821ddeb627b22c6d875fa4609ab5
src/host/api.cpp a0c671d1208d28fc1646f5149349491d6390ffec44c76cec1dfe52134f402b29
src/runtime/context_slot.h 885ec27290c89dd2b23dacd1c2707068850de2eeab2dda04e0cd4e4414d35bb4
src/runtime/lifecycle.h fe46bae077a2835d56e7ef1e14c46e747703c37c60b84806923f269a02f98c98
src/runtime/lifecycle.cpp 219f87fab75b6ce5f52e63a287dfcb8b2b1a2a803e57319b26775cdb7975e0b4
tests/kernel/abi/contract.c f62d42a44508e31e9ab83b813b63b09897d762d4ee066a9432f5f89a7a5082cc
tests/kernel/abi/generation.cpp 8c90df20e83c62a28ee788fdb5283709bdb7104dcdf0c9ded5dd77a8d0dae910
tests/kernel/abi/ownership.cpp e4c67fc2602f9af4f89d41c134a6f0d59686cedb49ac5e77e56bde2f648a62d9
tests/kernel/consumer/CMakeLists.txt 836ca75ebcd0aab55389982f9c0c97c1e67f130d7c5513936f6340e932c83b74
tests/kernel/consumer/main.c e137f4ed60dbcae2d8c7e1b87014da3f0f47b215c83d1e1655347f6965c42aa5
tests/kernel/dependencies/audit.py 7e9da2d390392b764cbb676683a40bcdca12af5e7d86d843d5d433e5b6b678d7
tests/kernel/verify_install.py bae62d850dda13ec26590e0d5aa5c2a40dd5bfc99d700729cb3c8f75f6106a46
scripts/check_docs.py 90d11c3e800a311a55f0929d82cd5565aeaadc7bd28f13ddac8e847fd6cb0326
tests/kernel/test_contract_docs.py b2c8fbe2fc83d548d1e9b73db55eac2043a489a87c41f7d5fbe9baa66ca77cf1
```
