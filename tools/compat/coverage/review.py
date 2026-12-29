"""Typed work areas for the former TASK-049 catch-all. Unknowns stay explicit."""

# Match exact short type names within the indicated namespace. Keep a separate
# VB contract where a similar BCL operation does not imply VB runtime semantics.
def lookup(name, groups):
    for task, area, names in groups:
        if name in names.split():
            return task, area
    return 49, "UNCLASSIFIED"


def review(item):
    assembly = item["assembly"]
    namespace, _, name = item["type"].partition("+")[0].rpartition(".")
    name = name.partition("`")[0]
    if namespace == "Microsoft.VisualBasic.FileIO":
        return 44, "vb-file-io"
    if namespace == "Microsoft.VisualBasic.CompilerServices":
        if name.endswith("Type") or name == "Conversions":
            return 49, "vb-coercion"
        return lookup(name, [
            (33, "vb-late-binding", "LateBinding NewLateBinding"),
            (49, "vb-operators", "LikeOperator Operators ObjectFlowControl"),
            (49, "vb-project-state", "ProjectData IncompleteInitialization StaticLocalInitFlag Utils Versioned"),
            (49, "vb-module-options", "DesignerGeneratedAttribute OptionCompareAttribute "
             "OptionTextAttribute StandardModuleAttribute"),
        ])
    if namespace == "Microsoft.VisualBasic":
        return lookup(name, [
            (44, "vb-file-io", "FileAttribute FileSystem OpenAccess OpenMode OpenShare SpcInfo TabInfo"),
            (42, "vb-dates", "DateAndTime DateFormat DateInterval FirstDayOfWeek FirstWeekOfYear"),
            (43, "vb-interop", "VBFixedArrayAttribute VBFixedStringAttribute ComClassAttribute"),
            (39, "vb-collection", "Collection"),
            (49, "vb-finance", "Financial DueDate"),
            (49, "vb-strings", "Strings CompareMethod VbStrConv ControlChars"),
            (49, "vb-interaction", "AppWinStyle CallType Interaction MsgBoxResult MsgBoxStyle"),
            (49, "vb-coercion", "Conversion Information TriState VariantType"),
            (49, "vb-project-state", "ErrObject"),
            (49, "vb-random", "VBMath"),
            (49, "vb-module-options", "Constants HideModuleNameAttribute MyGroupCollectionAttribute"),
        ])
    if namespace == "System.Drawing":
        return lookup(name, [
            (49, "drawing-colors", "Color ColorTranslator KnownColor SystemColors"),
            (49, "drawing-geometry", "Point PointF Rectangle RectangleF Size SizeF"),
        ])
    if namespace == "System.Transactions":
        if name in {"IDtcTransaction", "TransactionInterop", "EnterpriseServicesInteropOption",
                    "IPromotableSinglePhaseNotification", "ITransactionPromoter", "TransactionPromotionException"}:
            return 49, "transaction-promotion"
        if "Enlistment" in name or name in {"ISimpleTransactionSuperior", "ISinglePhaseNotification"}:
            return 49, "transaction-enlistment"
        return 49, "transaction-lifecycle"
    if namespace == "System.ComponentModel.DataAnnotations.Schema":
        return 47, "database-schema"
    if namespace == "System.ComponentModel.DataAnnotations":
        if name.startswith(("Display", "UIHint", "FilterUIHint", "Scaffold", "Metadata", "Associated",
                            "Editable", "DataType", "Association", "Concurrency", "Key", "Timestamp")):
            return 49, "model-display-metadata"
        return 49, "model-validation"
    if namespace == "System.ComponentModel.Design.Serialization":
        return 49, "designer-serialization"
    if namespace == "System.ComponentModel.Design":
        if name.startswith(("Standard", "DesignerVerb", "Command", "Menu", "IMenu")):
            return 49, "designer-commands"
        if "Event" in name or "Transaction" in name:
            return 49, "designer-change-events"
        if "License" in name:
            return 49, "component-licensing"
        return 49, "designer-services"
    if assembly == "System.ComponentModel.EventBasedAsync":
        return 38, "event-based-async"
    if namespace == "System.ComponentModel":
        if "License" in name:
            return 49, "component-licensing"
        if name.startswith("MaskedText"):
            return 49, "masked-input"
        if "Descriptor" in name or name in {"TypeConverterAttribute", "TypeDescriptionProviderAttribute"}:
            return 47, "type-descriptors"
        if name.startswith(("Binding", "List", "IBinding", "IList", "ITyped", "AddingNew", "Cancel",
                            "INotify", "DataError", "IDataError", "PropertyChang", "CollectionChange",
                            "ICancel", "IRaise", "ComplexBinding", "DefaultBinding", "LookupBinding",
                            "Bindable", "IChange", "IEditable", "IRevertible", "DataObject")):
            return 49, "component-binding"
        if name in {"Component", "ComponentCollection", "IComponent", "IContainer", "ISite", "Container",
                    "ContainerFilterService", "INestedContainer", "INestedSite", "NestedContainer",
                    "MarshalByValueComponent", "ISupportInitialize", "ISupportInitializeNotification"}:
            return 49, "component-lifecycle"
        if name == "ComponentResourceManager":
            return 41, "component-resources"
        if name == "ISynchronizeInvoke":
            return 37, "component-synchronization"
        if name.endswith("Exception"):
            return 30, "component-exceptions"
        if "Event" in name:
            return 33, "component-events"
        if name.endswith("Attribute") or name in {"AttributeCollection", "EditorBrowsableState",
                                                 "DesignerSerializationVisibility", "RefreshProperties",
                                                 "InheritanceLevel", "ToolboxItemFilterType", "PropertyTabScope"}:
            return 49, "component-metadata"
        return lookup(name, [
            (49, "designer-services", "ComponentEditor IExtenderProvider IIntellisenseBuilder InstanceCreationEditor"),
            (49, "component-validation", "SyntaxCheck"),
        ])
    if namespace == "System.Runtime.CompilerServices":
        if assembly == "System.Linq.Expressions":
            return 40, "expression-runtime"
        if assembly == "System.Runtime.CompilerServices.VisualC":
            return 43, "native-cpp-metadata"
        if assembly == "System.Runtime.InteropServices":
            return 43, "com-constants"
        if assembly == "System.Runtime.Loader":
            return 49, "metadata-updates"
        if name in {"TypeForwardedFromAttribute", "TypeForwardedToAttribute", "ReferenceAssemblyAttribute",
                    "DefaultDependencyAttribute", "DependencyAttribute", "LoadHint"}:
            return 24, "assembly-metadata"
        if name in {"ContractHelper", "SwitchExpressionException", "RuntimeWrappedException"}:
            return 30, "runtime-exceptions"
        if name in {"StrongBox", "IStrongBox"}:
            return 28, "boxed-values"
        if name in {"DisableRuntimeMarshallingAttribute", "FixedAddressValueTypeAttribute", "FixedBufferAttribute"}:
            return 43, "interop-layout"
        if name == "PreserveBaseOverridesAttribute":
            return 29, "override-metadata"
        if name == "ModuleInitializerAttribute":
            return 27, "module-initialization"
        if name in {"MethodCodeType", "CompilationRelaxations", "CompilationRelaxationsAttribute"}:
            return 51, "method-metadata"
        if name.endswith("Attribute"):
            return 50, "compiler-attributes"
    if namespace == "System.Runtime.ConstrainedExecution":
        return 49, "reliability-contracts"
    if namespace == "System.Runtime.Remoting" or name == "MarshalByRefObject":
        return 49, "remoting"
    if namespace == "System.Runtime":
        return lookup(name, [
            (29, "dispatch-ambiguity", "AmbiguousImplementationException"),
            (48, "runtime-diagnostics", "JitInfo ProfileOptimization"),
            (49, "reliability-contracts", "ControlledExecution"),
            (49, "metadata-updates", "AssemblyTargetedPatchBandAttribute TargetedPatchingOptOutAttribute"),
        ])
    if namespace == "System.CodeDom.Compiler":
        return 49, "code-generation"
    if namespace == "System":
        return lookup(name, [
            (43, "native-activation", "DataMisalignedException DllNotFoundException MTAThreadAttribute STAThreadAttribute"),
            (36, "attribute-metadata", "CLSCompliantAttribute ObsoleteAttribute ParamArrayAttribute"),
            (45, "uri-parsing", "GenericUriParserOptions"),
            (37, "lazy-initialization", "Lazy"),
            (33, "observer-callbacks", "IObservable IObserver"),
            (48, "application-identity", "ApplicationId Version"),
            (49, "pseudo-random", "Random"),
            (49, "service-resolution", "IServiceProvider"),
            (49, "object-cloning", "ICloneable"),
        ])
    if namespace == "System.Windows.Markup" and name == "ValueSerializerAttribute":
        return 47, "value-serialization"
    if namespace == "System.Windows.Input" and name == "ICommand":
        return 49, "command-binding"
    return 49, "UNCLASSIFIED"


# These are proposed differential checks, never success records.
SPECIAL_CHECKS = {
    "drawing-colors": "核对 ARGB、已知色、命名色与无效 HTML 颜色",
    "drawing-geometry": "核对交并、空矩形、边界点与浮点转整数舍入",
    "transaction-promotion": "检查提升标识和不支持分布式事务时的失败行为",
    "transaction-enlistment": "核对登记、准备、提交与强制回滚回调顺序",
    "transaction-lifecycle": "对照嵌套作用域、隔离级别、超时与未完成释放",
    "model-display-metadata": "核对资源名称解析、字段顺序及缺失元数据",
    "model-validation": "核对多字段约束、空值与自定义验证错误集合",
    "designer-serialization": "核对组件引用、名称解析、回写和损坏存储",
    "designer-commands": "核对命令标识、菜单选择、禁用与重复注册",
    "designer-change-events": "核对更名前后事件、取消与撤回事务",
    "designer-services": "核对设计器宿主、服务查找和插件缺失",
    "component-licensing": "在自建许可提供程序中核对成功、拒绝及释放",
    "masked-input": "核对掩码、占位符、输入位置和失败提示",
    "component-binding": "核对绑定列表和属性变更通知的取消与重入",
    "component-lifecycle": "核对容器命名、站点迁移和重复释放",
    "component-metadata": "核对元数据默认值、继承、覆盖和属性筛选",
    "component-validation": "核对名称验证与空字符串、非法字符拒绝",
    "command-binding": "核对可执行状态、参数类型、事件解绑与失败",
    "vb-coercion": "核对 VB 变体转换、区域性、空值和溢出",
    "vb-operators": "核对 VB 运算符、Like 匹配、比较与循环终止",
    "vb-project-state": "核对项目错误对象、局部初始化和恢复后的状态",
    "vb-module-options": "核对 VB 模块选项、内建常量与默认设置",
    "vb-finance": "核对现金流、利率求解、边界参数与不收敛行为",
    "vb-strings": "核对 VB 字符串索引、文本比较与控制字符",
    "vb-interaction": "按目标隔离验证交互枚举与无界面环境的行为",
    "vb-random": "核对 VB 随机种子与重复取样顺序",
    "reliability-contracts": "核对受限执行区域与不支持旧契约时的行为",
    "remoting": "核对对象包装、解包与旧远程接口的拒绝",
    "code-generation": "核对生成代码特性、缩进层级和写入失败",
    "metadata-updates": "核对更新特性与目标不支持更新时的反馈",
    "pseudo-random": "核对可重复种子、上下界与非法范围",
    "service-resolution": "核对服务类型匹配和缺失服务返回值",
    "object-cloning": "核对复制后对象身份、共享成员与自定义复制行为",
}
