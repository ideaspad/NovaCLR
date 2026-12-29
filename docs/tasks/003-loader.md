# TASK-003 · 从标准 DLL 取得受检的静态方法句柄

P1 · 原生加载器与宿主开发者 · [任务状态](TASKS.md) · [REQ-003](../product/PRD.md) · [ADR-0004](../adr/0004-native-abi.md) · [BR-003](../domain/business-rules.md) · [DESIGN-003](../design/003-loader.md) · [TEST-003](../development/acceptance.md)

## 目标与边界

在 Windows x64 的独立 C11 消费者中，载入 .NET 10、C# 14 的 Release DLL，释放输入，再按类型、名称和完整签名取得正确的非零方法句柄。先验证 [M1](../product/features/m1.md) 无泛型静态 i32 子集。解析阶段不执行 Main、类型初始化器或方法体，不引入 CoreLib 引导、程序集探测、差分路由或执行后端。IL 控制流校验与 `novaclr_invoke_i32` 留给 TASK-004。

## 前置与现场

从仓库根的 PowerShell 7 执行。先读[根指南](../../AGENTS.md)、[内核](../../src/AGENTS.md)、[宿主](../../src/host/AGENTS.md)、[元数据](../../src/metadata/AGENTS.md)、[测试](../../tests/AGENTS.md)和[交接](HANDOFF.md)。依赖安装见[开发指南](../development/DEVELOPMENT.md)。

```powershell
git status --short --branch
python scripts/check_docs.py --probe
if ($LASTEXITCODE -ne 0) { throw 'Reference check failed' }
```

预期 `Docs OK`、`Microsoft .NET reference OK` 和六值 0、4、10、10、0、7。该命令自动清理副本。没有 .NET 10 SDK 时只能先复核原生基线。按 [TASK-002](002-context.md) 的复验命令在新目录跑 H01–H08，核对四符号、安装头与静态库、目录外 C 程序退出 0。原生基线失败先定位工具链或上下文回归。起点为四符号库，当前复验应使用含加载和解释实现的完整工作区。

## 文件与契约

| 路径 | 工作与所有权 |
| --- | --- |
| [公开头](../contracts/novaclr.h)、[ABI](../contracts/ABI.md)、[错误码](../contracts/error-codes.md) | 保持已有声明和版本。实现 load 与 resolve。保留[完整调用样例](../examples/consumer.c)作声明检查，它还引用 invoke，不能作为本轮链接入口 |
| [context.h](../../src/host/context.h)、[context.cpp](../../src/host/context.cpp)、[diagnostic.h](../../src/host/diagnostic.h) | 宿主负责人扩展内部访问与关闭逻辑。现有 process_slot 和 check_ready 分别限定于实现文件和类内，复用资格判断，勿绕开或复制。现有 fail 只借用静态字面量，动态位置诊断须先扩展线程自有存储 |
| `src/metadata/`、待建 `src/vm/` | 解析层实现有界视图、映像和签名。VM 持有映像、方法记录和子句柄表。按[依赖方向](../architecture/dependencies.md)分层，文件名和内部容器可选。不得从 VM 打开 DLL 路径 |
| [CMake 工程](../../CMakeLists.txt)、待建 `tests/metadata/` | 测试负责人建 C 消费者、内部解析测试和独立参照，构建负责人把实现加入 novaclr 并向 CTest 注册用例。保留 H01–H08 |

两个入口先检查参数、上下文、所有者线程、Ready 状态，再进行业务处理。加载复制调用期间借用的 `size` 个字节，验证通过才发布程序集。解析校验程序集种类和所属代次，按区分大小写的限定类型名、方法名及无空白签名精确匹配。零结尾 UTF-8 的字节上限依次为 1024、1024、4096，不含终止符。仅成功时写一次输出。销毁先撤销方法与程序集资格、释放映像，再允许重建。遵守[编码规范](../development/coding-style.md)和[安全边界](../development/SECURITY.md)。

## 实施顺序

1. 先写只用公开头的 `tests/metadata/loader_consumer.c`，按 L01 操作。对四符号库编译应成功，链接应仅缺两个 NovaCLR 符号 `novaclr_load`、`novaclr_resolve`。保存首次失败，不增加占位实现。
2. 先约定只读映像和方法记录的生存期。测试人员可并行制备 L02–L06 输入，宿主人员先验证资格和资源回收，元数据人员从 L03 的截断负例开始。
3. 校验 PE 节和 RVA 到文件区间的映射、CLI 头、元数据流、堆与表宽、编码索引、TypeDef 的方法范围、MethodDef 签名和方法体。先验证剩余长度和行数再形成切片。区分方法头、指令区和附加节，保留原始 IL 相对偏移。
4. 先接通加载发布，再接解析与拒绝路径。对照[方法契约第 1 节](../contracts/method-routing.md)分别记录模块内位置与逻辑定义。按 L06 验证销毁再创建。最后将 C 消费者移到源树外，只凭安装产物重跑。

## 验收与失败

| 编号 | 输入与操作 | 期望 |
| --- | --- | --- |
| L01 | 创建 → load 原始 Probe.dll → 覆写并释放宿主字节 → resolve `Probe`、`Clamp`、`i32(i32,i32)` → 销毁 | 各步 0，两个输出均非零，内部方法记录与独立参照一致。未调用的 Console、Span 和对象代码不阻塞解析 |
| L02 | 空输入、零长度、空输出、空字符串指针分别试验。给足可读区，比较达到和超出名称长度上限的合法 UTF-8 名称 | 无效参数返回 2。恰好 1024 字节的有效但不存在的类型名进入查找并返回 4，超出一字节返回 2 |
| L03 | 保留一份有效映像，另取副本分别只传前 1 字节、使节越界、破坏堆索引、截断声明的方法体。构造窄表和宽表的有效及越界样本 | 损坏映像返回 3，记录首错阶段和可确定的偏移。有效表按实际宽度解析。不得靠删掉文件末尾填充来假定方法体已截断 |
| L04 | 原始 DLL 上查 `clamp` 或 `i32(i32)`，另以内部候选集模拟两个完全匹配的定义 | 未匹配或歧义均返回 4，不取首行。结构合法但超出签名支持范围的入口单独报 5，不影响受支持入口 |
| L05 | 在两个隔离副本中给 Probe 增加 `public static int Clamp(int x) => x;`，分别放在二参方法前和后。另建改名副本并同步调用点 | 对照两种顺序，两个重载分别解析到各自 MethodDef。要求实测二参 Token 变化而逻辑定义保持，若未变化则重制样本。改名后旧名查找返回 4，新名成功 |
| L06 | 工作线程访问有效上下文、内部执行态重入、用方法句柄冒充程序集、销毁并重建后试旧句柄 | 前两项返回 8，错误种类与失效资格返回 2。旧方法由内部查表验证。新上下文仍能复跑 L01，H01–H08 无回退 |

所有拒绝用例以 `UINT64_MAX` 初始化可写输出并核对未修改。检查失败诊断和未发布新资格，已有有效映像仍能解析。重复失败不遗留候选资源，不允许异常跨 ABI。错误命中、越界、身份混用或任一必验项缺证时停止交付。

## 复验命令

**现可执行**　从仓库根另建可保留的参考输入。下段构建需要 .NET 10 SDK，最后一段只读元数据，使用 PowerShell 7 的 System.Reflection.Metadata。

```powershell
$work = Join-Path $env:TEMP ("novaclr-loader-" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work -ErrorAction Stop | Out-Null
Copy-Item -LiteralPath docs/examples/Probe/Program.cs,docs/examples/Probe/Probe.csproj -Destination $work -ErrorAction Stop
Push-Location -LiteralPath $work
try {
    dotnet --version
    if ($LASTEXITCODE -ne 0) { throw 'Missing SDK' }
    dotnet build Probe.csproj -c Release
    if ($LASTEXITCODE -ne 0) { throw 'Probe build failed' }
    $dll = Join-Path $work 'bin/Release/net10.0/Probe.dll'
    Get-FileHash -Algorithm SHA256 -LiteralPath $dll -ErrorAction Stop
} finally {
    Pop-Location
}
```

```powershell
$stream = [IO.File]::OpenRead($dll)
try {
    $pe = [System.Reflection.PortableExecutable.PEReader]::new($stream)
    $md = [System.Reflection.Metadata.PEReaderExtensions]::GetMetadataReader($pe)
    foreach ($h in $md.MethodDefinitions) {
        $def = $md.GetMethodDefinition($h)
        $type = $md.GetTypeDefinition($def.GetDeclaringType())
        if ($md.GetString($type.Name) -ceq 'Probe' -and $md.GetString($def.Name) -ceq 'Clamp') {
            $body = [System.Reflection.Metadata.PEReaderExtensions]::GetMethodBody($pe, $def.RelativeVirtualAddress)
            $token = [System.Reflection.Metadata.Ecma335.MetadataTokens]::GetToken([System.Reflection.Metadata.EntityHandle]$h)
            'token=0x{0:X8} RVA=0x{1:X} size={2} signature={3} IL={4}' -f $token,$def.RelativeVirtualAddress,$body.Size,[BitConverter]::ToString($md.GetBlobBytes($def.Signature)),[BitConverter]::ToString($body.GetILBytes())
        }
    }
} finally {
    if ($pe) { $pe.Dispose() }
    $stream.Dispose()
}
```

准备实施单时，SDK 10.0.403 构建原始样例退出 0，SHA-256 为 `e54e82e91e92b82bd44d361655c24d67360954b2e771307cb942cdb5e97f41d2`。独立读取结果如下，仅限这次输入。

```text
token=0x06000001 RVA=0x2050 size=15 signature=00-02-08-08-08 IL=02-16-2F-02-16-2A-02-03-31-02-03-2A-02-2A
```

size 是方法体总字节数，本例指令区 14 字节。对每个变体重设 `$dll`，按新名字调整筛选条件，列出全部重载。L05 自动化需独立解码声明类型、程序集身份、模块 MVID、静态性、调用约定及完整签名，并逐项核对 Token、方法体范围和从 IL_0000 起的原始字节与偏移。上述脚本只提供起点，不可将固定 Token、RVA 或摘要写入运行库。

**原生复验**　CTest 的 make_fixtures 在构建目录生成四个 Probe 变体与独立参照。loader_consumer、invalid_image_test、identity_test、ownership_test、pe_test、signature_test 和 tables_test 覆盖 L01–L06。在新目录按 [TASK-002 构建步骤](002-context.md)分别配置 Debug、Release 并构建，保留全量 CTest、安装和 H08 步骤。安装脚本在目录外另编译 `loader_consumer.c`，使用原始 Probe.dll，期望退出 0。再回到根目录执行 `python scripts/check_docs.py --all`（MSVC 追加 `--toolchain msvc`） 和 `git diff --check`。完成时补入实际目标、命令及各项输出。

## 交付与撤回

按[交接模板](../templates/handoff-template.md)更新[任务](TASKS.md)、[验收](../development/acceptance.md)与[交接](HANDOFF.md)，在 [验证记录](verification.md)写入修订、工具链、生成步骤、哈希、独立参照、CTest、六符号消费输出和失败恢复记录。未验证平台、执行能力及独立抽验另列。失败时保留最小输入和首错，隔离本轮安装，恢复已验证的配套头与库，只撤回本轮修改。TASK-004 接手先复跑 L01、L03，再用受检只读方法体和声明签名建立 [C01 的控制流与栈校验](../design/004-interpreter.md)。
