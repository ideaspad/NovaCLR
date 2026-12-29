TASK-031 · RuntimeHelpers.CreateSpan<int> 的静态字段输入

设计与范围

1. 调用方先在所属模块内绑定 CreateSpan<int>(RuntimeFieldHandle) 及 ldtoken。
   读取器只接收同一份映像的 PeView、Tables 和 FieldDef token。返回自有整数
   副本，不保存指针。本用例验证静态数据，不声明托管地址、GC 或完整方法执行。
2. 从 Field 标志及完整字段签名定位存储类型，核验本模块显式布局、非泛型、
   无字段值类型和唯一 ClassLayout。基类需引用 System.Runtime 10.0.0.0 中的
   System.ValueType，字段需 Static、InitOnly、HasFieldRVA 且非 Literal。
   FieldRVA 只能命中一行，拒绝跨节、进入 CLI 头或元数据、覆盖另一个起点。
   不按编译器生成的字段名、类型名、行号或常量内容匹配。分配前校验 4 字节
   对齐、大小和单次 1 MiB 预算。小端读取，保留负数和有符号极值。
3. 以 Roslyn Release 实际生成的 ldtoken 和 CreateSpan<int> 为入口，微软
   运行时计算每组期望值，原生读取器从同一 DLL 按 Token 取数并逐元素对比。
   负例只修改内存副本。损坏映像应报 3，合法但未支持的存储形式报 5，超额报
   7。每次拒绝检查原因与文件偏移，再用原始映像复验。

独立复验

在仓库根打开 VS 2022 x64 Developer PowerShell，使用已有 Python 和 .NET 10 SDK。

$root = (Get-Location).Path
$work = Join-Path $env:TEMP ("novaclr-field-" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work -ErrorAction Stop | Out-Null
Push-Location $work
try {
    $sources = 'pe','tables','type_spec','signature','assembly_refs','field_data' | ForEach-Object {
        Join-Path $root "src/metadata/$_.cpp"
    }
    cl /O2 /DNDEBUG /std:c++17 /EHsc /W4 /WX /utf-8 /I "$root/src" "$root/tests/compat/field_data/field_data_test.cpp" "$root/src/base/sha256.cpp" $sources
    if ($LASTEXITCODE -ne 0) { throw 'Native build failed' }
    python -B "$root/tests/compat/field_data/verify.py" --native "$work/field_data_test.exe"
    if ($LASTEXITCODE -ne 0) { throw 'Comparison failed' }
} finally {
    Pop-Location
}

作者自检使用 MSVC 19.44.35229 x64、SDK 10.0.403、微软 .NET 10.0.14，
C# 14 Release。两次隔离目录编译的 FieldData.dll SHA-256 均为
b2b71ca74365b8231dddbbe484f550d86f90f708491a872a86a4a4506d560f14。
五组长度 1、2、3、5、8 共 19 个整数逐值一致。单元素 42 对应显式大小
4 字节。错 Token、异映像、错误标志、错误签名、重复行、装配作用域错配、
布局及边界、预算拒绝均通过。脚本失败时保留临时目录与参考输出。
