R8 证据对账工具

用途

只读预检，核对独立冻结的用例分母、候选制品、逐条结果与原始记录是否对应。
使用 Python 3.11+ 标准库，从仓库根运行。未提供候选时只列缺证，预期退出 3。

    python -B tests/kernel/release/check.py
    python -B tests/kernel/release/test_check.py -v
    python -B tests/kernel/release/check.py --bundle DIR --plan-sha256 HASH

DIR 为本地可信且检查期间不变的目录。HASH 取自运行前独立保存的 plan.csv 整文件 SHA-256。
检查时从送审目录现算再填入将失去分母锁定作用。缺少任一必要制品或授权时保留缺口。

退出 0 仅表示送交记录在结构上对齐，仍需逐项复核原始证据。1 表示输入缺失、损坏或错配。
2 表示参数错误。3 表示没有候选、缺行或结果不合格。自测另用临时目录，全部预期满足才返回 0。
自测的合成记录只验证工具。任何退出码都不批准兼容或发布。

交接

1. 评审者按 docs/tasks/055-single-kernel.md、docs/development/kernel-validation.md K01–13、
   docs/development/acceptance.md TEST-049–054、docs/operations/DEPLOYMENT.md 锁定候选与用例。
   inputs.csv 是本工具对完整双目标候选的最低分类，不能代替完整成员键、语言矩阵和各组断言。
   all 作用于计划的每个目标，wasm32 另有浏览器专项，竖线分隔的各后端分别留证。未支持项单列，
   不得删除或改标成功。额外产品、平台、DHE 或不同的发布范围须另行评审，不能套用此预检。
2. 在 DIR/blobs/ 下按小写 SHA-256 命名非空文件，无扩展名。目录型输入须先冻结成完整归档。
   包含各目标的 SDK 包及实现包、统一的引用包和实际应用输入。包内保留修订、工具链、ABI、
   优化、依赖、各成员摘要与重建命令。一次锁定一套 .NET 10 补丁和应用，多应用分别复核。
3. 运行前写 DIR/plan.csv，再独立归档 HASH。每个目标、组、用例、后端组合必须唯一。case_id
   可用稳定键指向原始清单内的完整成员签名与输入。049.members 要逐项登记，不能只填总数。
   后端 host 表示独立宿主测试，review 表示审查材料。实际执行的解释、AOT 和两种混调分别写
   interp、aot、interp-aot、aot-interp。expected 来源为独立参照、规范、手算或明确评审判据，
   可用确定编码结果的摘要，不能从被测输出推导。正常拒绝的反例写预期拒绝及不变式。

   target,group,case_id,backend,package,patch,reference,implementation,application,expected

   target 至少含 win-x64 和 wasm32。patch 形如 10.0.14。package、reference、implementation、
   application 分别为上述候选目标包、引用包、实现包、实际应用的摘要，作为本次候选身份。
   各组自身的附加输入及逐例命令详列于原始材料。CSV 均为 UTF-8、表头严格按所示顺序、
   逗号分隔、必要时加双引号，不留空字段或首尾空白。
4. 采集端保存每目标、每实际后端独立的原始记录到 blobs/，另存以下一行数据的 CSV 回执，
   连表头也按内容摘要放入 blobs/。同目标同后端可共用一份包含多个可定位用例的记录。

   plan,target,package,runner,backend,raw

   plan 为 HASH，raw 为原始记录摘要。runner 为 NovaCLR，审查行使用 review。原始材料应能复核
   执行主体和目标、环境、方法及实际调用点、原版或服务来源、事件顺序、结果与失败恢复。
   审查材料须含责任人、范围、判定及依据。保留审批原件和许可范围，不用程序自签。
5. 采集端写 DIR/reports.csv。前九列与计划一一对应，plan、runner 与回执相同。actual_backend
   填实际后端，不能用请求值覆盖。status 取 PASS、FAIL、BLOCKED、UNSUPPORTED、NOT_RUN。
   gaps 表示本项已知未闭合数，含未知、缺绑定、缺依据替代、跳过及未决差异。
   observed 按 expected 相同规则编码，trace 填回执摘要。未运行的未获字段用 - 占位。
   只有 PASS、零缺口、预期与观察相同且主体、后端和原始证据匹配的记录才可对齐。

   target,group,case_id,backend,package,patch,reference,implementation,application,plan,runner,actual_backend,status,gaps,observed,trace

边界

工具不运行 DLL、不反推完整用例分母、不识别归档内实际补丁或冒充主体、不理解任意原始日志内容。
来源、签批真实性、独立参照、未列目标、完整分母、逐成员实调和差异仍由审查者核对。不能只看组数。
真实验收另需正式 Windows x64 及 Wasm32 构建与浏览器环境、同补丁引用与实现、上游套件、
获准应用及代表负载、性能预算、可回滚旧包、许可和审批材料。四步引擎向量只验证协议样例。
