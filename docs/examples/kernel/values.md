# C11 宿主传递对象和数值

这个 Windows x64 示例用两个独立的强引用访问同一托管对象，再把对象与四种标量一起传给一个方法。只需 [values.c](values.c)、[ValueCells.cs](ValueCells.cs)、[values.ps1](values.ps1) 和同一配置的 R8 安装目录。三个文件可一起复制到仓库外运行。

## 运行

在已加载 x64 MSVC 开发环境的 PowerShell 7 中进入示例目录。使用含 SDK 10.0.403、参考包及 win-x64 运行时 10.0.14 的 dotnet。把安装前缀传给 `-Prefix`，其下应有 `include/novaclr/api.h` 和 `lib/novaclr.lib`。下面假设已把解开的开发包放在当前目录下的 sdk 中。

```powershell
$work = Join-Path $env:TEMP ("nova-values-" + [guid]::NewGuid())
foreach ($cfg in 'Debug','Release') {
    ./values.ps1 -Prefix "./sdk/$cfg" -Configuration $cfg -OutDir "$work/$cfg"
}
```

只有一份安装时，运行对应配置即可。可另用 `-Dotnet` 指定 dotnet.exe 的完整路径。每次使用新输出目录。脚本按配置使用 `/MDd` 或 `/MD`，链接安装库和系统 bcrypt.lib，检查编译器实际读取的头文件，失败即停止。预期两次各输出一行相同的业务结果。

```text
same=1 value=42 mix=4294967337.75
```

脚本只编译一次用户 DLL。它在 oracle 目录用独立的微软进程生成参照，随后把相同字节的 DLL 和三份匹配的框架实现复制到 native 目录。进入该目录后可单独执行 `./values.exe`，无需参照进程参与求值。对比文件为 `oracle/reference.txt`、`native/actual.txt`，每个配置另存 `hashes.csv` 和 `native/headers.json`。这些目录含外部框架文件和本机路径，不随示例分发。

## 观察值的含义

1. 先协商完整的 NCR_ApiR8。普通 DLL 用 load，三份框架分别用 load_framework，最后调用普通 seal。每次用完整签名解析值方法，例如 `f64(f32,i64,f64,i32,object)`。
2. Create(40) 与 Alias 返回两个不同句柄。托管方法 Same 比较引用身份得到 1。通过第一个句柄加 2，释放它以后，该句柄再读返回 NCR_STALE_HANDLE。第二个句柄仍持有对象，Read 主动触发 GC 后读到 42。
3. Mix 相加的输入依次为 1.25、4294967297、−0.5、−2 和对象中的 42。样例用 memcpy 复制浮点位模式。负的 i32 先转成 uint32_t，保证载荷高 32 位为零。所有保留字都为零。
4. 释放第二个句柄后，再读同样返回 NCR_STALE_HANDLE，并逐字检查上一次结果未被改写。句柄失效不能用来判断对象何时被回收。错误退出也会尝试关闭已创建的上下文。

该例只覆盖同步普通目录中的值调用。异常导出、宿主回调、静态编译包和 Wasm32 需要分别验证。
