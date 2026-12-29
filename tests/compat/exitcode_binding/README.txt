TASK-024 / TASK-025 · 隔离上下文中的只读方法绑定

设计与验收

重建 TASK-054 第八批两份调用方，核对归档摘要后使用独立的 .NET 10.0.14
元数据参照。仅查询调用点、转发、定义和签名。禁止调用两份 Main、包装器、
属性访问器、其他进程状态或平台服务。独立进程在两个可回收 AssemblyLoadContext
中按原始 IL 操作数调用 Module.ResolveMethod，以 System.Reflection.Metadata
检查 AssemblyRef、ExportedType、TypeDef、MethodDef 和签名。

NovaCLR 给两个 LoadContext 各自装入一份调用方、两个转发程序集和 CoreLib。
其他 AssemblyRef 由参照列出为显式平台叶，不能借此代替转发目标。核对两个
上下文的描述、完整签名及定义与参照逐项相同。两个调用方的 IL_0009 分别
指向 0A00000E 和 0A000011，互换调用方后同号 Token 属于另一个方法。除两处
Environment.get_ExitCode，另外六处真实调用中包含同签名不同名称的对照。
独立 .NET 参照按默认行为共用运行时的 CoreLib。NovaCLR 在本测试中显式
装入两份相同字节的私有 CoreLib。八处转发各自保留所属上下文内的类型身份，
四组对应位置的定义描述逐项相同，分属不同私有映像的类型句柄不得合并。
这里只把元数据和方法解析结果与参照对比，私有映像隔离按内部加载契约断言。
失败断言包括缺少转发目标、上下文混用、卸载后继续用旧句柄和重新加载。
每次拒绝记录操作及实际状态码。四组 Token 在两个调用方中各自解析，
卸载其中一方后逐个重查仍存活的定义，随后让另一份调用方在新代装入。
重查同时比较程序集标识、MVID、TypeDef、MethodDef、声明属性、实现标志
与签名。旧代的描述副本在上述过程中应保持有效，旧句柄则一律拒绝。
只读解析成功不代表具有执行权限。实际状态观察和服务执行留给 TASK-048
及 TASK-043。测试不新增公开接口，不读取历史执行输出替代本次比对。

复验

在 Windows x64 Developer PowerShell 安装 Python 3.11、CMake、Ninja、
MSVC C++17、.NET SDK 10.0.403 和 Microsoft.NETCore.App 10.0.14。
从仓库根运行下列命令。输出目录置于仓库外。

    $b = Join-Path $env:TEMP "NovaCLR-exitcode"
    cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
    cmake --build $b --target exitcode_binding_test --parallel 1
    ctest --test-dir $b -R "^loading_exitcode_binding$" --output-on-failure --no-tests=error

在同一终端单独复跑并指定新的原始结果目录。

    python -B tests/compat/exitcode_binding/verify.py --host "$b/tests/compat/exitcode_binding/exitcode_binding_test.exe" --out "$b/manual"

仅复核内部加载器时，也可在独立目录链接该组件静态库。选用未使用的输出目录，
使用与上文一致的 MSVC x64 环境，先确认每条命令退出 0 再执行下一条。

    $s = Join-Path $env:TEMP "NovaCLR-exitcode-loader"
    cmake -S tests/compat/loading -B $s -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl
    cmake --build $s --target novaclr --parallel 1
    cl.exe /nologo /std:c++17 /EHsc /utf-8 /W4 /WX /O2 /MD /Isrc tests/compat/exitcode_binding/binding_test.cpp "$s/novaclr.lib" "/Fo$s/test.obj" "/Fe$s/test.exe"
    python -B tests/compat/exitcode_binding/verify.py --host "$s/test.exe" --out "$s/check"

退出 0 要求 docs/evidence/bcl-signed/icall-inputs.sha256 锁定的两份 DLL 和
三份实现映像全部相同，8 个原始位置与 icall-first-errors.tsv 相符，当前
oracle.tsv 与 native.tsv 逐行相等，native.log 中的拒绝与恢复断言通过。
其中 reject 记录操作和实际状态，共 13 条。状态 2 覆盖不同上下文的
句柄、无效 Token 和已卸载的代次。状态 4 覆盖装载缺件和转发目标缺失，
状态 5 覆盖平台仅提供标识的转发程序集。recheck 记录阶段、MemberRef、
目标 MethodDef 和签名，在拒绝后、对侧卸载后及本侧重载后各 4 条。
驱动按本次 oracle.tsv 生成预期，缺行、重行或身份不一致均报错。
record.sha256 记录五份输入、两个执行主体、平台清单和比对文件的摘要。外部
DLL 及原生测试程序仅记文件名。未指定 --out 时，在测试工作目录创建独立的
exitcode-* 子目录。失败保留现场。
platform.txt 记录调用方和本轮显式实现映像声明的其他平台引用。image 行提供规范
程序集标识、MVID 原始 16 字节和 SHA-256。site 行依次给出调用方程序集、名称、
MethodDef、签名、IL 位置、MemberRef、TypeRef、AssemblyRef、引用身份、类型、
成员、引用签名、ExportedType、转发 AssemblyRef、目标身份、TypeDef、
MethodDef、定义签名、属性、实现标志和 MVID 原始字节。

2026-12-26 独立组件复验

Windows x64、MSVC 19.44 Release、SDK 10.0.403、Microsoft.NETCore.App 10.0.14。
两份调用 DLL、三份实现 DLL 均与归档一致。八处签名和方法身份、13 条拒绝与
12 条重查通过。ExitRead 和 State 经 System.Runtime 的 ExportedType 270000BA
抵达 CoreLib 的 TypeDef 0200008E、MethodDef 0600054B，签名 000008、声明属性
0896、实现标志 1000。oracle.tsv 与 native.tsv 的 SHA-256 均为
f48870a4d5824fba0f9287830ffb0ddaba51dc6dc0b02f1b200536a322330cee。
此处只记录独立组件的运行结果，联合构建及公开宿主验证应单独取证。
