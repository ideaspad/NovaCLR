TASK-008 实验用 browser-wasm CoreLib 输入

从仓库根目录用 Python 3.11+ 和 PowerShell 执行。缓存与输出须位于源码树外。
首次下载要求能通过 HTTPS 访问微软 dnceng 的 dotnet-experimental 源。
目标目录所在文件系统须支持硬链接，Windows 自检使用本地 NTFS。

    $work = Join-Path $env:TEMP ("nova-wasm32-" + [guid]::NewGuid().ToString("N"))
    python -B tools/corelib/wasm32/fetch.py --cache "$work/cache" --output "$work/System.Private.CoreLib.dll"
    python -B tools/corelib/wasm32/fetch.py --cache "$work/cache" --output "$work/offline/System.Private.CoreLib.dll" --offline
    python -B tools/corelib/wasm32/test_fetch.py -v

三个命令都应退出 0。首条有缓存时复用。离线机只需将以下原名的完整 nupkg
放入指定缓存。离线未命中、包或 DLL 校验失败、成员缺失或重名均拒绝。
不覆盖不同内容，出现错误时保留失败输入，使用新路径复验。

包名和版本
    runtime.browser-wasm.microsoft.dotnet.ilcompiler.llvm.10.0.0-rc.1.26357.1.nupkg
    33640635 字节
    SHA-256 6ac954f90dc7b79b434b8692f84be0521faaf8ba98552f2de39fc6e09cd4da2f

唯一读出的成员
    runtimes/browser-wasm/native-hidden/System.Private.CoreLib.dll
    5694976 字节
    SHA-256 5788ef75682375c2b0aae3bd0e6377086085d4d0ca385e72d0f3b7fb4ac8b1ee
    MVID 89757c77-a571-43cf-8983-5cbf9e4a32bc

fetch.py 锁定下载地址与两级摘要，检查原包后只读取指定成员。只分发脚本，
源码树不包含第三方二进制。该输入属于 .NET 10 NativeAOT 实验包。获取与
校验只证明字节与锁定样本一致，运行时须另验目标、元数据、布局和调用签名。
不能据此推断正式补丁兼容性、浏览器执行或完整框架支持。
