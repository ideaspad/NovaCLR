TASK-027、028、035 的弱引用字段与终结顺序

在仓库根目录执行，传入同次构建的两个宿主和全新的输出目录。
    python -B tests/compat/priority/weak_field_lifetime/verify.py --plain <priority_plain.exe> --native <bcl_audit_host.exe> --output <new-directory>
需要 SDK 10.0.403、Microsoft.NETCore.App 10.0.14、C# 14 和 Python 3。
脚本在隔离目录离线构建输入，先核对真实 .NET 行为，再用两个宿主分别读取同一份 DLL 和 TSV。
失败时目录保留。额外的 field_store_test.cpp 按项目内部测试方式链接 novaclr，
传入输出目录的 bin/Release/net10.0/WeakFields.dll，核对字段绑定、浅复制、死槽和错误属主。

每种入口运行五个 Int32。TemporaryWrappers 验证无显式收集时局部描述符随调用释放，
五次共分配 75000 个，审计轨迹逐次核对 newobj。Publish 与 Resume 故意共用已装载的映像，
在不同方法计划中读回实例与静态字段。AcrossEntries 在同一入口跨次读回。
把创建对象、读取复活实例和解除强根分成禁止内联的方法，避免依赖参考 JIT 的死局部处理。

Resurrection 与 StrongAlias 都由真实 C# 析构器把对象放回复活根。短弱在终结前失效，
有外部别名的长弱仍可读。仅挂在新入队对象上的两个长弱包装器保留对象身份，
原目标句柄已失效，重新赋值抛 InvalidOperationException。给相同包装器增加静态别名后，
在终结器中读取成功，复活后通过别名清空可由原字段观察。Requeue 在首次终结时重新登记，
第二次终结后再收集。审计宿主按入口核对两个托管 Finalize 方法实际执行的 stsfld 分布。

其余入口覆盖复制、装箱、结构体数组、老代所有者换绑及空字段异常。拒绝分支单独运行，
读取不支持的线程静态弱字段与弱字段借用，要求状态 5、输出哨兵未改且没有已执行的审计事件。
边界仍是同映像且非泛型的字段声明者、既有弱目标集合、同步显式收集与同步终结器排空。
没有验证独立终结线程、自动收集策略、通用跨映像字段、任意值布局、AOT 或 WASM。

CTest 的 compat_weak_field_lifetime 同时使用普通宿主、分派跟踪宿主与 weak_field_store_test。
直接运行上述脚本时加上 --storage <weak_field_store_test.exe> 即能使用同一份 DLL 复验存储。
