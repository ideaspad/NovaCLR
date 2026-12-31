本机隔离回滚演练（Windows x64）

在 x64 MSVC 开发者 PowerShell 中使用 Python 3.11、cl、link、dumpbin 和
受信且无并发写入的本地归档。仅在本机新临时目录演练，不改部署目录和宿主配置。
每次在 --evidence 已有目录下或系统临时目录下另建随机子目录。失败保留现场。

先按 tests/kernel/reference/verify.ps1 构建固定输入。该脚本的微软观测只供对照。
下文 $packages 为同一目录中各 NovaCLR-R编号-win-x64-msvc.zip 的存放处。

  $inputs = Join-Path $env:TEMP ([guid]::NewGuid())
  ./tests/kernel/reference/verify.ps1 -Dotnet $dotnet -OutDir $inputs
  $cases = Join-Path $inputs original/KernelCases.dll
  $script = 'tests/kernel/release/rollback/run.py'
  foreach ($config in 'Debug','Release') {
      foreach ($pair in '0-1','1-2') {
          python -B $script --packages $packages --cases $cases --pair $pair --configuration $config
          if ($LASTEXITCODE) { throw 'rollback check failed' }
      }
  }

0-1 表示 R0 → R1 → R0，1-2 表示 R1 → R2 → R1。run.py 中 PINNED 对应特定归档。
R0 包内清单核对除清单自身外的全部文件。R1 起的清单核对 sources/，因此必须
同时核对独立 ZIP 摘要以覆盖头库。不要从待测包自行生成期望值或自动接受新摘要。

核验 R5 候选时另传独立交付记录中的 $sha 和 win-x64 10.0.14 实现包目录 $fx。
R5 的标准头需含 NCR_ApiR3 前缀，三份配套实现程序集由宿主单独提供。

  python -B $script --packages $packages --cases $cases --pair 2-5 --configuration Release --framework $fx --r5-sha256 $sha
  if ($LASTEXITCODE) { throw 'rollback check failed' }

每轮先验证并从上一整包建立基线。故意损坏的归档和换入上一版库的解压副本均须在
链接前拒绝。再从正确候选建立新进程，重放成功与故障请求。模拟下游失败时停收，
完成一条已接受的请求，确认关闭和进程退出后从上一归档重新解压、重新链接和加载。
不沿用上次进程产生的对象文件、可执行文件、映像或代码缓存。回滚由本脚本显式安排。

result.json 仅在全部检查成功后落盘。failure.txt 保留首个非预期失败。refusals.json
记录候选预检拒绝。每代目录保存文件清单、编译和进程记录、依赖头、链接映射与导入表。
stale.json 预期退出 22，表明重新链接的宿主在接触 VM 前拒绝旧世代。正常 host.json
预期退出 0，候选正常排空后因模拟下游失败退出 23。恢复后的头库、输入摘要、宿主输出和
静态导入必须与基线一致。R0 只测生命周期，R1 起查 Clamp 与错误输出，R2 起查泛型静态
状态从 112 开始、第二次为 324，R5 候选另验 Interior。若失败，停止激活并保留本轮目录。

边界：世代编号属于演练宿主，旧库实例的数值句柄不能带到另一进程。旧上下文、映像、
方法句柄的拒绝只在同一个库实例内验证。无部署、在线切换、外部业务数据恢复、多线程
排空或动态文件访问全量审计。程序以受限进程环境、实际头依赖、链接映射和导入表验证
新消费端，无需旧源码目录或旧构建树。开发机仍须有对应 MSVC 与系统运行库。
