TASK-024 / TASK-027 跨程序集嵌套与派生只读静态字段初始化顺序与失败缓存

在仓库根目录使用已启用 NOVACLR_COMPAT_TESTS 的 Windows x64 构建目录 $b 复验。
多配置构建追加 --config Release 与 -C Release。

cmake --build $b --target compat_nested_readonly compat_nested_readonly_checks
ctest --test-dir $b -R "^compat_nested_readonly$" --output-on-failure --no-tests=error

仅生成 .NET 10.0.14 参考轨迹和双宿主 TSV 时，$out 为尚不存在的目录：

python -B tests/compat/generic_static_exec/nested_readonly/verify.py --reference-only --output $out

需安装 SDK 10.0.403 与 Microsoft.NETCore.App 10.0.14（关闭版本前滚）。脚本使用 C# 14
分别编译 declared 与 moved 两套四程序集依赖链（Root -> Middle -> Leaf -> Client）及独立
Oracle，产生每套 42 行顺序轨迹与 25 行（125 次调用）双宿主 TSV。

declared 与 moved 共用同一份 Client.dll：
- 覆盖多层嵌套类型（Chain.Frame+Group+Base、Chain.Twin+Group+Base、Chain.Bridge+Step、
  Chain.Box+Next/End/Cold/Lazy）、跨程序集派生基类链、外围类型 .cctor 不触发、未访问基类
  .cctor 不触发、跨三程序集只读字符串引用身份保持与 in 参数取址。
- 覆盖 BeforeFieldInit（Box.Lazy、Frame.Group.LazyFail）方法调用不提前触发 .cctor，
  仅在静态只读字段访问时触发一次；失败后方法调用仍不受影响。
- 覆盖跨三程序集传递性 .cctor 失败缓存（Box.FailingEnd -> Bridge.FailingStep ->
  Frame.Group.Failing）及 BeforeFieldInit 失败缓存：修复除数后不重试、同类型相邻字段复现
  同一异常实例、TypeName/InnerException 引用身份与根因程序集诊断归属保持一致。
- moved 变体将 Shared 与 Level 迁移至祖先程序集，核对精确声明类型 MemberRef 抛出
  System.MissingFieldException（含宿主未捕获与托管捕获），且不触发 Box.End..cctor。
- C11 宿主在正/逆序加载下验证缺失传递基类与依赖的诊断归属（Leaf/Middle）、同句柄补载恢复、
  旧上下文句柄拒绝；checks.cpp 验证非公开外围/嵌套类型、密封基类、私有/实例字段篡改、
  循环嵌套 TypeRef、版本失配、校验器篡改拦截与预算/深度限制不污染静态初始化状态。

本组覆盖普通非泛型嵌套及派生类静态只读字段。仅运行 --reference-only 无法验证 NovaCLR。
