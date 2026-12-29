TASK-026 · 调用帧的根保留及所属检查

在仓库根使用 Windows x64 Developer PowerShell，按 docs/development/DEVELOPMENT.md
配置启用了 BUILD_TESTING 和 NOVACLR_COMPAT_TESTS 的外部构建目录 $b。
参考进程需要 .NET 10 SDK 和 Microsoft.NETCore.App 10.0.14。

    cmake --build $b --config Release --target typed_frame_roots_test
    ctest --test-dir $b -C Release -R '^typed_frame_roots_test$' --output-on-failure -V

生成规则把 C# 14 源复制到 $b/tests/compat/frame_roots/fixture，在该处生成
FrameRoots.dll。dotnet exec 固定使用 10.0.14，输出同级构建目录内的 expected.tsv。
每行记录入口名、输入和参考结果。使用新的外部目录重建输入可以保留旧的失败现场。
测试不读取 .NET 以外的期望值，也不修改归档基线。

同一 DLL 的二十个入口分别输入 Int32 最小值、-13、0、37 和最大值。NovaCLR
独立编译受检计划并直接解释，再经 ABI v1 进行批量和单条调用。三路结果须逐一
等于参考值，缺行、重复、换序、额外数据和错误返回均失败。

- ArrayRoot 与 ViaAggregate 在调用 Collect 时只在外层求值栈保留数组或内含
  数组的结构体。测试还核对该槽的根种类、结构体布局和参数移交前的栈高。
- InteriorField、InteriorJoin、RefRecursion 和 ViaSpan 覆盖对象字段内部地址、
  数组元素与字段地址合流、递归借入地址和只读 Span。Merge 在两条分支产生数组。
- Cleanup 和 Catch 分别从 finally 与 catch 回收。StaticEntry 由类型初始化器在
  方法体开始前触发回收，要求已传入的数组仍可读。
- WeakLive 保留强引用，WeakGone 在创建数组的方法返回后仅保留弱引用。两者共同
  检查保活与回收，防止一次回收也没有执行的实现只靠存活用例通过。
- ViaFilter 在本帧异常筛选时回收，处理器仍须能读取原数组局部。
- FilterTrue、FilterFalse、FilterThrows 在被调方法抛出除零异常时，分别只靠
  调用方尚未消费的数组、元素地址、含数组的结构体保活。筛选器自身另有一个
  数组和整数留在求值栈。筛选器触发回收后通过弱引用读取原数组，分别返回真、
  返回假、抛出 InvalidOperationException。后两者须转入原除零异常的下一条
  catch。调用方退出后再次回收，弱引用不应再命中。测试同时检查两处栈的根种类
  和高度，并排除变量中额外强引用造成的假阳性。
- UnwindInterior 在内层帧只通过数组元素地址保活，只有异常退出时的 finally
  分支读取该地址。外层筛选器在第一遍搜索时回收并通过弱引用读取数组，随后
  内层 finally 再次回收并核对元素。测试还在抛出调用处核对唯一强根为内部
  地址局部。ReturnInterior 走同一方法的正常返回分支。两种退出都在外层
  再次回收，要求弱引用失效。
- ReturnedOffset 返回结构体数组第一个元素中内嵌的整数地址，在调用求值栈
  保活。ReturnedPayload 先返回第二个元素的地址，再取嵌套结构体地址返回。
  两条路径都在创建数组的方法退帧后回收，必须还能经弱引用读到另一元素里
  的数组，并通过返回的地址读写。持有地址的调用方返回后再回收，弱目标
  必须消失。typed_verify 的 --references 同时核对只读及局部地址拒绝。

另外在独立的计划副本中依次移除根图、换入同形异方法根图、换入另一映像中
同一 MethodDef 的根图。每种错误重复两次，均要求状态 3、当前入口 Token 和
IL_0000。未更换根图的计划副本必须仍能执行。这些人为更换仅发生在内部测试，
ABI v1 不提供访问根图的接口。

本测试仅核对上述受检解释帧。它不验证跨映像 AOT、Wasm32、增量回收或其他
回调中的重入回收。
