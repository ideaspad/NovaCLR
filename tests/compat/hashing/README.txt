TASK-046 Windows SHA-2 平台服务

设计与边界

首条命令为 Get-Content tests/compat/hashing/README.txt。
在 net10 适配目录提供内部 C++ 服务，支持 SHA256、SHA384、SHA512 的 HashData、
AppendData、GetCurrentHash 和 GetHashAndReset 语义。Windows 通过系统 bcrypt
导入库调用 CNG。每个对象单独持有算法与摘要句柄，不共享可变状态，调用方
串行访问。禁用复制和移动。摘要对象先于提供程序释放，显式 dispose 幂等，
析构覆盖提前退出。仅使用无密钥摘要。非 Windows 返回 UnsupportedPlatform。

输出先在固定大小临时缓冲区中完成，成功才复制到目的区。失败时 written 为零，
目的区不变。错误输入和容量不足不改变累积状态，提供程序写入失败则终止该流。
只读快照通过 BCryptDuplicateHash 在副本上结束。重置后从空输入重新开始。
空输入接受长度为零的空指针。原生区间仅由调用方保证可访问。
每次读写的长度对应 .NET Span 的 Int32 范围。非零长度的空地址或超限长度
返回 InvalidInput，短目的区返回 DestinationTooSmall，未知算法在 Windows
返回 UnsupportedAlgorithm。dispose 后追加、快照或取值返回 Disposed。
提供程序失败以 ProviderFailure 报告。快照使用的副本失败不破坏原流。

对照在独立 .NET 10 进程使用 System.Security.Cryptography 生成公开输入及
预期值，C++ 测试只调用本组件。采用 RFC 6234 的 abc、两种多块边界消息、
一百万个 ASCII a，另以空输入验证重置。验证 API 的短输出、释放和异常行为。
内部状态不等于托管异常对象或版本化 ABI。未接入 C03、C04 的托管方法绑定，
未实现密钥、随机数、证书、身份、权限或其他平台提供程序。无密钥释放结论。

复验

在仓库根的 x64 Developer PowerShell 执行以下命令。Debug 改用新目录和 Debug 配置。

    $out = Join-Path $env:TEMP ("nova-hashing-" + [guid]::NewGuid().ToString("N"))
    cmake -S tests/compat/hashing -B $out -G Ninja -DCMAKE_CXX_COMPILER=cl -DCMAKE_BUILD_TYPE=Release
    cmake --build $out --parallel 2
    ctest --test-dir $out -V --output-on-failure
    Get-FileHash "$out/oracle/expected.txt" -Algorithm SHA256
    dumpbin /DEPENDENTS "$out/compat_hashing.exe"
    dumpbin /DEPENDENTS "$out/compat_hashing_unavailable.exe"

hashing_oracle 在构建目录内重新执行 Program.cs，输出每种算法的消息序号、
长度、半程值、完整值和释放结果。独立生成器先验证 RFC 6234 中 abc 的
三个已知摘要，再核对 .NET HashData 与 IncrementalHash。Windows 上两方
可能共用 CNG，独立进程并不证明两种不同算法实现互相验证。
compat_hashing 单独构造公开消息，从中点开始按最多 127 字节分段追加，
核对短目的区、未使用的输出尾部、重置后空值、释放和错误后继续追加。
compat_hashing_unavailable 编译同一份源码，显式定义 NOVACLR_HASHING_NO_PROVIDER
且不链接 bcrypt。预期三个算法的入口都返回 UnsupportedPlatform，输出不变。
独立工程在非 Windows 仅注册 hashing_unsupported，直接使用缺省的无提供程序分支。
本目录无新运行库依赖或安装目标，根工程仅需将该子目录加入兼容性测试。

2026-12-18 作者自检

Windows x64，MSVC 19.44.35229，CMake 4.5.1，Ninja 1.13.2，
.NET SDK 10.0.403，Microsoft.NETCore.App 10.0.14，编译并行度 2。
独立 Release 与 Debug 各通过 3/3。三个算法在 0、3、56、112、1000000 字节
共 15 组输入的半程和终值对照一致，三个释放后调用均按预期拒绝。
提供程序缺失分支在 Windows 上禁用 BCrypt 后实跑通过。dumpbin 两种配置均
确认常规测试导入 bcrypt.dll，禁用版本未导入。未实跑非 Windows 机器，
未注入 CNG 内部故障，未测操作系统资源泄漏计数。两次 oracle/expected.txt
的 SHA-256 均为 015491678D7DCF9B10676125BC2C1D4CC12CED9CFB17D6526FB638C31A1D5DD6。

依据

https://www.rfc-editor.org/rfc/rfc6234.html#section-8.5
https://learn.microsoft.com/windows/win32/api/bcrypt/nf-bcrypt-bcryptcreatehash
https://learn.microsoft.com/windows/win32/api/bcrypt/nf-bcrypt-bcryptduplicatehash
https://learn.microsoft.com/dotnet/api/system.security.cryptography.incrementalhash.gethashandreset?view=net-10.0
