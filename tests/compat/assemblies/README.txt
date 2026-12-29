TASK-017 / AssemblyRef 与 ExportedType

设计与验收

从 ECMA-335 II.22 的 Assembly、AssemblyRef、ExportedType、NestedClass 和 TypeDef
建立内存目录。调用方提供 PeView 和同一映像的 Tables。目录复制所需元数据，
不探测目录、不执行 DLL。按名称、四段版本、区域性、公钥或公钥标记匹配，
完整公钥按原字节比对。SHA-1 仅用于 CLI 指定的 8 字节标记转换，不验签。
诊断字符串与 member_ref.h 共用格式。类型名使用 Namespace.Outer+Nested，
区分大小写。保留模块序号与 TypeDef 行号，不跨模块复用 Token。

在独立目录生成 .NET 10 程序集，让微软运行时解析正常转发链，导出最终程序集身份
与 TypeDef 行号。NovaCLR 只读相同输入，对照解析结果。另用真实框架的
System.Runtime → System.Private.CoreLib 验证强名引用。损坏的元数据返回 3，
缺失目标、版本或公钥不符、循环和歧义返回 4，不支持的多模块导出返回 5，
解析超限返回 7。每次失败后复查成功路径。未涉及跨程序集执行与 ABI 发布。

从仓库根使用 x64 Developer PowerShell、MSVC、Ninja、.NET 10 SDK 执行

    $out = Join-Path $env:TEMP ("nova-assemblies-" + [guid]::NewGuid().ToString("N"))
    cmake -S tests/compat/assemblies -B $out -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl
    cmake --build $out
    ctest --test-dir $out -V --output-on-failure

换新目录改 Debug 重跑。assembly_oracle 用 System.Reflection.Metadata 生成受控 DLL，
AssemblyLoadContext 加载正常样本。仅复制当前 .NET 10 的 System.Runtime 与
System.Private.CoreLib 到构建目录。assembly_refs_test 从 oracle/fixtures/oracle.tsv
逐行对照。临时目录包含原始输入，可独立复核，运行时库不依赖 dotnet。

接入时把 src/metadata/assembly_refs.cpp 链入 novaclr，测试增加
add_subdirectory(tests/compat/assemblies)。AssemblyCatalog::resolve 接受
read_assembly_ref、read_assembly_identity 或 MemberIdentity::assembly 产生的文本，
也允许按已登记模块序号和 AssemblyRef RID 解析。模块序号仅在当前目录内有效。
类型查找要求每一级明确列出导出，嵌套类型沿 ExportedType 父行取得转发目标。
不执行类型可见性、方法签名、强名称签名或受信来源检查，也不做重定向策略。
需要转义的名称、显式 neutral 区域性、多模块 File 导出不在范围内。
单目录最多 1024 个模块。每模块每种定义、导出和引用最多 262144 行，
累计展开名称和引用 64 MiB，程序集名称和区域性各 1024 字节，公钥 16384 字节。
