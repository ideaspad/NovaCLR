TASK-047  连续 UTF-8 文档读取

目标是独立验证 .NET 10 Utf8JsonReader 的单段、最终缓冲区、单根文档子集。
以非递归状态机区分属性、值和容器闭合。输入由调用方持有，原始值借用输入，
字符串只在显式获取时解码并校验 UTF-8 与 UTF-16 代理对。整数转换只处理整数
词法，溢出和非整数返回失败。默认最大深度 64，允许显式设置。错误位置按行、
行内 UTF-8 字节计算。失败后保留最后一个成功令牌并重复报告同一错误。

微软 .NET 10 参照进程与 NovaCLR C++ 组件读取同一批十六进制数据，逐令牌比较类型、
深度、起点、已消费字节数、原始值、转义标志、字符串和整数转换。无效输入比较
已成功的令牌前缀及异常位置。参照进程不参与组件运行。尚未接入托管调用、流式分段、
注释、尾逗号选项、多个根值、反序列化或写出，不能由此宣称完整 System.Text.Json。

原生组件在 src/bcl/net10/json/reader.h 和 reader.cpp 中，命名空间为
novaclr::bcl::net10::json。构造 Utf8JsonReader 时传入 std::string_view 和最大
深度（0 取默认值）。调用方应保持原始字节有效且内容不变，直至读者和令牌视图
全部废弃。read() 返回 Token 后可读取 token() 和 bytes_consumed()。属性名的
提交位置包括冒号。get_string 返回 UTF-8 字节，try_get_int64 和 try_get_uint64
分别核对有符号与无符号整数范围。转换失败不修改输出。小数和指数保留词法，
不提供浮点转换。End 包括尾部空白。Error 的 error() 给出从零开始的输入偏移、
行号及行内字节偏移。错误后保持令牌和已提交字节数是本地组件保证，未比较微软
异常抛出后的读者内部状态。扫描时间随输入字节数线性增长，容器栈按实际深度分配。

在仓库根 VS 2022 x64 Developer PowerShell 7 运行，需 Python 3.11+、CMake、
Ninja、.NET 10 SDK 和运行时。独立目标直接编译组件及测试，不依赖托管加载器。

$ErrorActionPreference='Stop'
$b=Join-Path $env:TEMP ('novaclr-json-ctest-' + [guid]::NewGuid().ToString('N'))
Write-Output $b
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVACLR_COMPAT_TESTS=ON
if ($LASTEXITCODE) { throw 'CMake configuration failed' }
cmake --build $b --target compat_json -j 2
if ($LASTEXITCODE) { throw 'JSON build failed' }
ctest --test-dir $b -R '^compat_json$' -V --output-on-failure
if ($LASTEXITCODE) { throw 'JSON check failed' }

固定语料包括所有单字节、整数上下界、转义和代理对、错误 UTF-8、重复属性、
嵌套边界及逐字节截断。Python 的固定种子为 47010，额外生成合法文档和变异副本。
输入文件每行为十进制深度、空格和十六进制数据。默认在临时目录工作，差分失败时
打印保留目录、行号和首批差异。要同时保留成功结果，在同一终端运行以下命令。

python -B tests/compat/json/verify.py --native "$b/tests/compat/json/compat_json.exe" --output "$b/json-traces"

2026-12-18 作者自检

基于 3b234c8a3286 工作区，Windows x64，MSVC 19.44.35229，Ninja Release，
Python 3.14.6，SDK 10.0.403，微软运行时 10.0.14。参照程序集 System.Text.Json，
Version=10.0.0.0，Culture=neutral，PublicKeyToken=cc7b13ffcd2ddd51。
CTest compat_json 通过。2351 份输入包含 1767 个语法错误，逐项比较 17053 个令牌。
摘要为本次构建记录，复验用实际加载环境及两侧逐行结果判定。

SHA-256
compat_json.exe 3f7d034c2d26abfb844fa79c585e92ae3d4e1744e88ebc7290485c1ca210dbbe
Reference.dll   f9336f9be84eb7f0a0efcfca5ed7eb9129b31792a659c71096f36bdb1e86f6ce
cases.txt       c339d7153b232fc11ff5769254f150fe2dd519c1b97ebd437e1d02d924351abe
reference.txt   f3b7df15a20bbb9c50c3fdfb27b52617f5391583cc412d36c3fffeedc14a23e5
native.txt      f3b7df15a20bbb9c50c3fdfb27b52617f5391583cc412d36c3fffeedc14a23e5

额外探索用早期独立编译的同一读取器和未输出版本的同源参照跑了 30000 个短输入，
两侧逐行一致。未去重，不并入上面的固定验收集。用先前 --output 的产物重放。

@'
import subprocess, random, pathlib, sys
p = pathlib.Path(sys.argv[1])
r=random.Random(123456)
alphabet=b' {}[]"\\bfnrtu01234567890.+-eEfalstun\n\t\r:,/'
data=[r.choice([b'{"a":',b'',b'[1,',b'[true',b'"',b'[',b'{"u":0,',b'false',b'0',b'-0.',b'123e-',b'{"a": [',b'{"a":12'])+bytes(r.choices(alphabet,k=r.randint(0,13))) for _ in range(30000)]
cases=''.join('0 '+x.hex()+'\n' for x in data).encode()
commands = (["dotnet", str(p/"json-traces/bin/Release/net10.0/Reference.dll")],
            [str(p/"tests/compat/json/compat_json.exe")])
a, b = [subprocess.check_output(cmd, input=cases, timeout=60).splitlines() for cmd in commands]
if len(a) != len(data) or a != b: raise RuntimeError("exploratory rows differ")
print(len(a))
'@ | python -B - $b
