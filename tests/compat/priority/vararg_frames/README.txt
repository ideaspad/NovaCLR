TASK-026 活动变参帧与拒绝恢复

按 ../README.txt 构建 $p 下的两个宿主。在 Windows x64 和 .NET 10.0.14 下，
用全新目录检查执行验收。$p 指向 .15。若有 .14 历史构建，将 $old 指向
其 tests/compat/priority 目录，仅此时才执行带 --expect-unsupported 的命令。

    $rejected = Join-Path $env:TEMP ("nclr-reject-" + [guid]::NewGuid().ToString("N"))
    $actual = Join-Path $env:TEMP ("nclr-accept-" + [guid]::NewGuid().ToString("N"))
    python -B tests/compat/priority/vararg_frames/verify.py --native "$old/compat_priority.exe" --plain "$old/priority_plain.exe" --output $rejected --expect-unsupported
    python -B tests/compat/priority/vararg_frames/verify.py --native "$p/compat_priority.exe" --plain "$p/priority_plain.exe" --output $actual

微软参照使用有效的 __arglist(x, 3)，检查剩余数量、第一项的实际类型、
两次 GetNextArg 和 End。仅在有效参数帧中调用 GetNextArgType，避免对
未初始化参数句柄取类型。五个结果为 3、4、2、-2147483645、-2147483646。

历史拒绝命令须返回 0。两个宿主的五次 Fetch 均在 IL_0002 回报状态 5 和
cannot resolve MemberRef call，输出哨兵不变，未进入被调方法。随后同一上下文
的五次 Control 返回预期值，未污染后续执行。执行命令默认要求全部成功，
.14 已复现退出 1。.15 用原 DLL 和新编译的相同 DLL 分别通过双宿主复跑，
各 5 次 Fetch 和 5 次 Control。CTest 名为 compat_priority_vararg_frames。
该独立对照不重复计入主组。主组 ActiveArgCases 另含固定参数、零项和多项、
嵌套调用、迭代器复制和类型识别。当前仅支持同模块静态 Int32 返回值及
全 Int32 参数。未初始化的默认迭代器不得用于获取真实变参类型。

原始输入 SHA-256
    Varargs.dll  5898732238255443309e92c1158df50cbf19626a165f43bd00fc455df64c25cf
