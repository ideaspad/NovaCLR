跨程序集只读字符串与 GC 引用

在仓库根目录使用已启用兼容测试的构建目录 $b。多配置构建追加相应的 --config Release 和 -C Release。

cmake --build $b --target compat_readonly_strings
ctest --test-dir $b -R "^compat_readonly_strings$" --no-tests=error --output-on-failure

仅生成参考轨迹时，$out 应为尚不存在的目录。

python -B tests/compat/generic_static_exec/readonly_strings/verify.py --reference-only --output $out

如已有单独构建的 C 宿主，可将 --reference-only 换成 --native $exe。省略 --output 时暂存并自动清理。需要 SDK 10.0.403 和 Microsoft.NETCore.App 10.0.14，参考进程关闭版本前滚。脚本使用 C# 14 分别编译 Leaf、Store、Peer、Client 和独立的 Oracle。Oracle 在 .NET 上产生 40 行参考轨迹，NovaCLR 在两个隔离上下文分别按正、逆加载顺序执行四个库的原始 IL。

逆序加载时先缺少传递依赖 Leaf。检查两次调用失败时输出哨兵保持不变，诊断定位真实定义程序集的类型初始化器及 IL 偏移。补载后复用原方法句柄。两种顺序均核对初始化顺序、执行次数、空值、字面量和同文异对象的引用身份。强制 GC 后以弱引用检查远端静态对象图中的字符串。断开循环入口、清空数组元素和丢弃整个数组后分别验证引用释放。预期宿主汇总为 ReadonlyStrings contexts=2 rows=80 collections=26 late=2。

本组聚焦普通非泛型定义。仅运行 --reference-only 无法验证 NovaCLR。
