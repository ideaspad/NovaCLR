TASK-015  共享标量 IR 合成方法测试

范围与设计
  依据 ADR-0005、BR-004、TEST-004 及 tests/ir/extended.txt。测试直接建立
  一个受控的 metadata::Image 和一个静态 i32(i32) MethodDef。CIL 字节按
  ECMA-335 第 III 部分编码，预期值由独立常量和手算的控制流给出。
  合成方法前留不可执行前缀，确保错误坐标为方法内 IL 偏移。
  使用同一份输入分别测试 None、CopyPropagation、RedundantConstants。
  调用 ir::compile，只有成功发布的 Program 才交给 interp::execute。
  失败时核对返回类别、方法 Token、首错 IL 偏移和非空诊断。
  不执行文件解析、真实 BCL 绑定、AOT 入口或公开 C ABI。
  真实程序集、数学结果向量及跨后端行为由相邻 compat 测试分别覆盖。

用例与预期
  1. switch 项数或项字节截断、乘 4 会回绕的项数、极端相对偏移、
     目标在表内、操作数内或方法区间外，均在原指令拒绝，状态 3。
     另验无选择器、默认边越过结尾、不可达坏表以及栈高度冲突。
     合法总 IL 恰好 1 MiB，超出一字节返回 7，不能先分配超大表。
  2. 空表、重复目标、同方法多张表、负索引、首末项、越界选择器。
     每项位置均相对所属表末。
     验证 IR 目标索引、原偏移、分支后的栈以及预算耗尽的第一位置。
     只在实际走后向边时轮询，停止后仍可从另一条路径返回。
  3. 受检算术及转换的栈下溢报 3，合法指令保留原操作码，溢出报 6。
     验证转换和受检写入后不能复用旧常量，IR 各模式保持相同步数。
  4. 无效的表类别、零 MemberRef 行号和无 PE 映像的非零 MemberRef 在
     调用处报 3。真实表和程序集身份的检查另见 tests/metadata/member_ref
     和 tests/compat/intrinsics。

定向复跑
  从根目录的 MSVC x64 Developer PowerShell 运行，不依赖测试 DLL。
  首次执行 python scripts/check_docs.py，再用新的临时目录执行以下命令。

  $out = Join-Path $env:TEMP ("novaclr-compat-ir-" + [guid]::NewGuid().ToString("N"))
  New-Item -ItemType Directory -Path $out -ErrorAction Stop | Out-Null
  $root = (Get-Location).Path
  $sources = @("$root/tests/compat/ir/compat_ir_test.cpp",
               "$root/src/ir/program.cpp", "$root/src/interp/execute.cpp",
               "$root/src/metadata/pe.cpp", "$root/src/metadata/tables.cpp")
  Push-Location -LiteralPath $out
  try {
      cl.exe /nologo /std:c++17 /utf-8 /W4 /WX /EHsc "/I$root/src" /O2 @sources /Fecompat_ir_test.exe
      if ($LASTEXITCODE) { throw 'compile failed' }
      & .\compat_ir_test.exe
      if ($LASTEXITCODE) { throw 'test failed' }
      cl.exe /nologo /std:c++17 /utf-8 /W4 /WX /EHsc "/I$root/src" /Od /MDd /D_DEBUG @sources /Fecompat_ir_debug.exe
      if ($LASTEXITCODE) { throw 'debug compile failed' }
      & .\compat_ir_debug.exe
      if ($LASTEXITCODE) { throw 'debug test failed' }
  } finally { Pop-Location }

  预期两次打印 TASK-015 synthetic IR verification and execution OK (3 optimization modes)。
  失败时保留编译器输出、模式、诊断和断言行，恢复共享 IR 与对应执行后端
  的配套版本后重新构建。CMake 注册由主构建维护，开启 NOVACLR_COMPAT_TESTS
  后目标名为 compat_ir_test。

复验记录
  2026-12-18，起点 3b234c8 加未提交工作树，Windows x64，MSVC 19.44。
  基础文档检查通过。首次单独编译报 C3493，lambda 中引用了局部项数
  常量，改为静态编译期常量后通过。最终定向 /O2 与 /Od /MDd /D_DEBUG
  均退出 0，三种优化模式的全部断言通过。此处为作者自检，未独立接手。
