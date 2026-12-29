TASK-054　第十二批字符串索引与整数 IsPow2

Windows x64，.NET SDK 10.0.403，Microsoft.NETCore.App 10.0.14。第十一批受检实例方法宿主为 before，第十二批首次集成双宿主为 after。依次显式装载 Microsoft.VisualBasic.Core、System.Runtime、System.Private.CoreLib。两组都使用同一 Priority.dll 与微软参考 cases.tsv。普通与审计宿主各通过 7,114 个入口、35,570 行输入。未加载 System.Collections，未使用新增入口或后续的 Char 迁移宿主。

审计 2,912,342 条分派，308 个物理位置、1,414 个入口共 258,155 次直调从原生转入原版。String.Chars 的 258,115 次调用全部返回，每次逐一检查 060009E1 在 IL_0016 以 2B0001BF 请求一次 Unsafe.Add<Char> 地址服务。固定组未出现索引展开。越界、空引用与错误布局另由 string_chars.py 专项验证。其余 40 次为 SByte、Byte、Int16、UInt16、Int32、UInt32、Int64、UInt64 的 IsPow2，各 5 次。每次以 IL_0001 进入相应 BitOperations.IsPow2 重载。原有托管子树、其余分派逐项不变。

changes.csv 中 direct 为转入原版的直调，nested 为新增的原版嵌套进入，retained 为同一定义仍保留的原生直调。BitOperations.IsPow2 的 Int32、Int64、UInt64 重载分别有 15、5、5 次嵌套进入，且各有 5 次原生直调，故三项由仅原生变为混合。UInt32 重载有 15 次嵌套进入，此前未知。本批合计变更 13 项公开声明。by-task.csv 与第十一批沿用互斥分类，54,602 项中仅原生 19,916、仅原版 159、混合 4、未知 34,523。服务既不计入嵌套进入，也不计入直调迁移。

从仓库根运行小表核验，检查摘要、按任务转移和反例。完整离线重放另需 inputs.sha256 对应原始文件。第十一批 declarations.csv 的重建方法见 bcl-receivers/README.txt。以下使用本机保留路径，选择不存在的输出目录，以 outputs.sha256 核对 3 张重建表。完整声明表保留在构建区。

python -B tests/compat/bcl_audit/test_priority_indexing.py
$r = 'F:\nclr-build\cx32a'
python -B tests/compat/bcl_audit/priority_indexing.py --index "$r/d32/tmp/project/declarations.csv" --before "$r/d32/tmp/fixed" --after "$r/f32/tmp/fixed" --out "$env:TEMP/nova-indexing"

重采样沿用 bcl-receivers/README.txt 的三程序集主组命令、次序及日志要求。使用 inputs.sha256 明示的原始输入和双宿主。该表只描述本次运行路径，不代表缺件回退、其他平台、所有泛型实参或完整 BCL 兼容性。
