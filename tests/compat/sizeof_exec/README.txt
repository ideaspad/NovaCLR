TASK-028 / 051 · 公开调用 sizeof

设计与范围

独立 DLL 使用 C# 14、net10.0、Release。每个公开入口都是 SizeCases 中的静态
i32()，只对一个无引用值类型取 sizeof。微软参照逐方法核对完整 IL 必须是
FE 1C、四字节类型 Token 和 ret，再按模块解析实际类型。分别校验人工预期、
Unsafe.SizeOf<T>() 和真实调用结果，且 RuntimeHelpers 必须判定不含托管引用。
使用托管大小，避免把原生封送大小当作托管布局。

本地 TypeDef 组有空结构、自然顺序布局、Pack 1、Pack 2、显式重叠和指定
总大小、嵌套结构、空结构成员，以及二元、三元、四元本地整数记录。
另用 C# 元组语法发出真正的 System.ValueTuple 泛型 TypeSpec，对照独立
大小值。此组当前要求 NovaCLR 返回 5 并保留调用结果，单独报告，不计为
本地结构体执行成功。仅通过公开 novaclr.h 操作，宿主不依赖内部类型布局。

每个入口同时核对单次调用和三行批量调用。成功时逐行比对字节数并检查尾部哨兵。
拒绝时检查所有哨兵、原方法名、方法 Token、IL_0000 和批量调用首错行 0。
拒绝组之后在原上下文重跑最后一个本地类型，验证恢复。总计 30 次调用，
其中 22 次成功，8 次按预期拒绝。本测试不覆盖含引用字段的结构和任意泛型。

复验

从仓库根的 x64 Developer PowerShell 执行，使用 Python 3.11+、.NET 10 SDK、
Microsoft.NETCore.App 10.0.14。原生联测另需 CMake、Ninja 和 MSVC。

  python -B tests/compat/sizeof_exec/verify.py --reference-only
  cmake -S . -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DNOVACLR_COMPAT_TESTS=ON
  cmake --build <build> --target compat_sizeof_exec
  ctest --test-dir <build> -R "^compat_sizeof_exec$" --output-on-failure -V
  python -B tests/compat/sizeof_exec/verify.py --native <exe> --output <新目录>

--output 在全新目录保留 DLL 和 sizes.txt。每行依次为方法、元数据表、
微软实测大小、方法 Token、类型 Token。在保存目录可原样重放。

  <exe> bin/Oracle/release/SizeOfExec.dll sizes.txt

Windows x64、SDK 10.0.403 和运行时 10.0.14 的微软参照按以上顺序测得
1、12、7、8、13、24、3、8、12、16 字节。四种 ValueTuple 分别为
2、8、16、16 字节。其中三元 int 元组为 16 字节，本地顺序布局 Triple
为 12 字节。参照和原生结果分开报告。撤回本测试需同时撤回根 CMake 注册。

2026-12-18 作者自检

基于 3b234c8a32865b00aeed15e7933c849a217d358e 的工作树，含并行的未提交改动。
旧库直链在 EmptySize 返回 5，结果仍为 -123456789，触发预期失败。
  invoke: 0x06000001 IL_0000: unsupported IL opcode [SizeOfExec.dll!SizeCases.EmptySize]
当前工作树用 MSVC 19.44.35229 x64 Release 在新构建目录链接默认解释后端，
CTest compat_sizeof_exec 单项通过，输出如下。
  NovaCLR sizeof TypeDef=10 TypeSpec-rejected=4 recovery=1 OK
本次 SHA256 仅供追溯，测试判据仍为同一份 DLL 的真实调用结果。
  SizeOfExec.dll  43C067AE769A32871ECD6CA655BF68CD4F99BFC1D6A58E82C57E02FB8D308CD0
  旧 novaclr.lib  361E692044E6F02CBD4814C253BC577E45A48369DFC628E61F78824782C23ADF
  新 novaclr.lib  034E03FDC5A66CDFD85600AC500978B0EC40724D4481F0240FD319F7731C825A
