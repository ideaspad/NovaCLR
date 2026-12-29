TASK-030  合同诊断在托管监听器中抛出异常

本组只能由独立子进程的验证器启动。不要将 ContractCases.cs 放入共享
Priority 工程，不要直接调用 ContractRefs.dll 或在宿主中调用 TriggerFailure。

在已核验的 Windows x64、.NET 10.0.14 环境下执行

python tests/compat/priority/contract_refs/verify.py --native <compat_priority.exe> --plain <priority_plain.exe> --output <新目录>

仅重建和验证 .NET 参考数据

python tests/compat/priority/contract_refs/verify.py --reference-only --output <新目录>

执行边界

1. 检查器先拒绝启动钩子、分析器和附加依赖等会影响分派的环境配置。
   参考程序检查调试器、平台、运行库版本及三个程序集的 SHA-256。
   只接受已审查的 System.Private.CoreLib、System.Diagnostics.TraceSource、
   ContractRefs。更换运行库或测试程序集后须先做新的只读 IL 审查。
   不可为通过检查而自动更新指纹。
2. 已核验的 TraceInternal.get_Listeners 首次访问会安装 TraceProvider。
   Debug.ContractFailure 在 IL_0023 调用 WriteAssert，后者在 IL_005B
   通过虚方法调用 WriteLine。TraceProvider.WriteLine 同步进入
   TraceInternal.WriteLine，再调用 TraceListener.WriteLine。
   回调的托管异常可以穿透上述路径。Debug.ContractFailure 在 IL_002C
   调用的 FailCore 位于该调用之后，不能允许它运行。
3. --preflight 子进程通过公开的 Trace.Listeners 清除默认监听器，
   注册必抛异常的监听器，核验 Debug.WriteLine 异常确实传播。
   隔离参考进程再次执行相同检查。五个输入分别使用新监听器，
   只有从本次监听器收到了指定探针异常，才执行被测公开方法。
   实际回调从显式消息或自动格式化消息判断收到的内容，再立即抛出
   InvalidOperationException，调用者捕获并核验。所有输入均要求
   回调抛出，正常返回、拒绝执行和进程异常退出均不算通过。
4. NovaCLR 只实现受控诊断传递，监听器由已验证的密封直接子类提供，
   使用自己的托管执行栈。要求先清空默认列表再添加监听器。没有
   监听器、监听器均返回或请求终止时返回不支持。运行时从不调用
   原生断点或退出入口。本组未核对平台特定的堆栈文本格式。
5. cases.tsv 来自上述隔离参考执行，sites.tsv 来自实际的 MethodDef
   及 MemberRef。双宿主都要通过全部输入。raw.tsv 必须依次包含
   探针调用、探针异常构造、TriggerFailure、业务异常构造。target.tsv
   只保留五条目标调用。只覆盖监听器抛出分支。
