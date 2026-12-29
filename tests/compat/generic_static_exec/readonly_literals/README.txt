TASK-024 / TASK-027 跨程序集只读静态字段和常量

在仓库根用启用 NOVACLR_COMPAT_TESTS 的 Windows x64 开发构建复验。
$b 指向已配置的构建目录。

cmake --build $b --target compat_readonly_literals
ctest --test-dir $b -R "^compat_readonly_literals$" --output-on-failure --no-tests=error

保留参考程序集和逐行结果可运行以下命令，$out 是尚未创建的路径。
python -B tests/compat/generic_static_exec/readonly_literals/verify.py --reference-only --output $out

verify.py 通过 SDK 10.0.403 的 Roslyn 编译 C# 14，用 Microsoft.NETCore.App 10.0.14
生成两份各 29 行参照。普通与改版依赖使用相同 Client.dll。另一个依赖 Peer.dll
通过 extern alias 引用同名类型和字段，两个定义域的计数器和静态存储相互独立。

普通构建检查静态构造器仅执行一次，覆盖窄整数、字符、布尔、无符号、长整数、
字符串和 in 参数取址。Inline 方法读取的是编译期内联值，不计作静态字段访问。
改版 Store.dll 把部分同名同签名字段改为常量。原 MemberRef 加载、取址或写入
必须产生 MissingFieldException，未捕获时由 C 宿主检查状态 6、异常名称与结果哨兵。
另检托管调用者捕获、常量访问未触发类型初始化、有效相邻字段仍能触发一次初始化。

每份参照由独立 C11 宿主用两种登记顺序重放。调用方先装入时，只提供同名 Peer
无法满足 Store 引用。两次早期调用须拒绝且不改输出，补装后用原方法句柄复验。
上一个上下文的旧句柄返回 2。两份参照合计 116 次结果对照，另有 4 次缺件和
2 次旧句柄拒绝。该组不覆盖任意类型转发、反射、泛型常量或所有签名类型。
