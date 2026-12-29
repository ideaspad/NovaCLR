TASK-008  Windows x64 与 Wasm32 CoreLib 交叉拒绝

范围
  同一份 C++17 测试源码分别用 MSVC 和 Emscripten 构建。
  x64 进程可离线校验 Wasm32 类型描述，执行仅使用 10.0.10 win-x64 CoreLib。
  Node 加载实际 Wasm32 模块，执行仅使用微软实验 NativeAOT 的目标描述。
  此测试以 NovaCLR 内部语义解释器执行 Arrays.Select。CoreLib 只读映像
  用于核对身份、布局与绑定。没有用外部 VM 执行该入口，没有验证浏览器、
  通用 .NET 10 兼容或 AOT 方法根图。编译帧根图另由 tests/aot/refs 复验。

复跑
  Windows x64 Developer PowerShell，C++17、Python 3.11+、.NET 10 SDK、
  Microsoft.NETCore.App 10.0.10 win-x64、Node 和 .NET packs 中的 Emscripten
  3.1.56 Sdk、Cache、Python win-x64 10.0.14。也可省略 --packs 使用 PATH
  中可用的 em++。测试脚本只接受预先取得的受信 DLL，不下载运行时。
  指定 dotnet-experimental 的 runtime.browser-wasm.Microsoft.DotNet.ILCompiler.LLVM
  10.0.0-rc.1.26357.1 包下的 runtimes/browser-wasm/native-hidden/System.Private.CoreLib.dll。
  严禁使用 Mono 包。以下从仓库根执行，$package 为本地已展开的包目录。

  $win = Join-Path $env:ProgramFiles 'dotnet/shared/Microsoft.NETCore.App/10.0.10/System.Private.CoreLib.dll'
  $target = Join-Path $package 'runtimes/browser-wasm/native-hidden/System.Private.CoreLib.dll'
  $out = Join-Path $env:TEMP ('novaclr-wasm-negative-' + [guid]::NewGuid().ToString('N'))
  python -B tests/bcl/wasm_negative/verify.py $win $target $out --packs "$env:ProgramFiles/dotnet/packs"

  使用新目录，编译输入副本和输出均位于该目录，成功及失败都保留。
  任意构建、输入、断言或 Node 失败均非零退出。MSVC /O2 /W4 /WX，
  Emscripten -O2 -fexceptions -Wall -Wextra -Werror，单命令超时 600 秒。
  可单独调用 negative.exe <win-x64.dll> <wasm32.dll> [Arrays.dll]。
  缺第三个 DLL 会明确打印执行项 NOT_RUN，此时只验证类库输入和状态。

验收
  对两套 DLL 分别检查交叉目标、错误指针宽度、跨架构同名替换和截断。
  对 Wasm32 离线准备另试空指针及不改变长度的篡改。失败后维持空状态
  或原先已验证的描述。
  14 份错误候选分别改动位宽、MVID、基类、字段、外部运行时头、
  初始化要求、引用槽和方法绑定。逐项核对错误类别，并验证后续恢复。
  特别检查 Span 的内部引用不能进入普通对象引用图，m_pEEType 指针
  不能进入 NovaCLR 的对象负载。System.OperatingSystem 引用图为 0/8/12。
  独立用 System.Reflection.Metadata 读取实验 DLL，MVID 为
  89757c77-a571-43cf-8983-5cbf9e4a32bc，Span 的 get_Item 签名
  20011F98C810130008。混入 x64 的 20011F991C10130008 必须报 Binding。
  未准备和仅准备时执行同一合法入口必须返回 5，步数、调用、分配、
  静态写入、活根帧和存活对象都为零。成功激活后以 19、41、1 调用，
  要求返回 41、两次调用、一次分配、一次转换、一次索引、一次间接读，
  清场回收后无残留。

作者自检记录
  2026-12-18，Windows x64，SDK 10.0.403，MSVC 19.44.35229，
  Emscripten 3.1.56 和 Node 26.13.0。基础检查 python scripts/check_docs.py
  通过。上述双目标脚本退出 0，两个目标均打印以下三行，末行位宽各异。
  仅对应本次并行开发工作树 3b234c8 加未提交改动。以下为制品 SHA-256，
  不保证其他构建目录的二进制可逐字节复现。

  14 wrong Wasm32 profile variants rejected, previous state preserved
  Empty and offline rejected before entry, activated Arrays.Select returned 41
  CoreLib 64-bit rejection checks OK
  CoreLib 32-bit rejection checks OK

  另用两参数形式分别复跑 negative.exe 与 Node 下的 negative.js，
  均退出 0 并打印 Arrays.Select execution NOT_RUN (no Arrays.dll provided)。

  x64 CoreLib  76a49f17e83f613bc8a5b55fc98830b764e7838265aacbdbcc8f46707f80a3c9
  Wasm CoreLib 5788ef75682375c2b0aae3bd0e6377086085d4d0ca385e72d0f3b7fb4ac8b1ee
  Arrays.dll   c6fd762f2cdeac4fa44262a8c16bfa105deb76f73bb44908b8c750f672a5612d
  negative.exe 47ae318e8e6c39d6eb079963caf89a8de13c4077c9e7ba6dc666f9f22270bfd5
  negative.wasm f3a8194e91345a45eca9e6328fa18be335b1de889b49382d4f1b17dc42632bd9
