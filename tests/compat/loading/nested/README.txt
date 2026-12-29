TASK-024 嵌套类型转发与装载回滚

复用 assemblies 下的 Facade、Relay 与 Impl。前两个程序集同时转发
Example.Outer 和 Example.Outer+Inner。另编译等名等版本的 Impl，保留外层
类型，把 Inner 声明在另一个类型中。独立 .NET 10 可回收上下文分别从流中
加载两组实现，逐一核对 Impl、Relay 和 Facade 上的类型归属及嵌套查找。

微软运行时可等到查询嵌套类型才返回缺失。内部 LoadContext 按完整闭包
发布，因此要求本地装载和显式 Share 都在发布前以状态 4 拒绝残缺转发，
随后同一上下文可加载完整实现。双方都查找同名的无关嵌套类型，避免误把
其他外层类型下的 Inner 当成缺失定义。NovaCLR 另测失败代无卸载通知和
提供方卸载后借入定义的存续。该断言只涉及显式提供的程序集，不要求
平台外部叶节点提供 TypeDef，也不证明托管上下文已经完成垃圾回收。

按上级 README.txt 建立独立加载测试目录，运行
ctest --test-dir $out -R "load_context_nested" --no-tests=error --output-on-failure
CTest 通过 fixture 自动建立两组托管输入并运行独立参照。

另测 Facade → Relay → Impl 的末端只登记精确平台身份时，装载允许沿本地或
显式共享的 Relay 走到该边界。没有实际 Impl 映像时，外层和嵌套类型查询均
返回 4。缺少授权、版本不匹配、共享接收方未授权以及 CycleA 与 CycleB 的
类型转发环仍在装载时返回 4。提供方重载真实 Impl 后可解析嵌套类型，旧借用
闭包不跟随换代。这组断言针对 NovaCLR 的显式授权策略，未调用平台方法。
