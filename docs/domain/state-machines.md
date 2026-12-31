# 上下文与方法状态机

[不变量](business-rules.md) · [错误码](../contracts/error-codes.md) · [宿主设计](../design/002-host.md)

## 单内核目标状态

[内核契约](../contracts/kernel.md)与[宿主生命周期提案](../design/024-host-lifecycle.md)分开记录五个维度。任何一个维度的完成都不能重置其他维度。下图画的是新内核目标，R0 关闭只从所有者线程的空闲点同步完成。异步关闭属于后续扩展。

```mermaid
stateDiagram-v2
    state 寿命 {
        [*] --> Open
        Open --> Closing: 停止新准入
        Closing --> Closing: 已登记的工作、注销或清理尚未完成
        Closing --> Closed: 已无外部使用者且释放完成
    }
    state 健康 {
        [*] --> Healthy
        Healthy --> Faulted: 中止且不能安全继续
    }
    state 目录 {
        [*] --> Loading
        Loading --> Loading: 登记或可恢复拒绝
        Loading --> Sealed: 原子发布目录和能力
    }
    state 单次调用 {
        [*] --> Preparing: 校验入口或凭证
        Preparing --> Rejected: 入场前拒绝
        Preparing --> Running: 获得执行权与入口租用
        Running --> Running: 守卫后验证并租用下一目标
        Running --> Returned: 提交结果
        Running --> Thrown: 托管异常完整展开至宿主
        Running --> Aborted: 强制中止
    }
    state 暂停周期 {
        [*] --> Idle
        Idle --> Requested: 封住准入并确定参与者
        Requested --> Idle: 停车超时取消本周期
        Requested --> Scanning: 全部稳定
        Scanning --> Resuming: 扫描完成
        Resuming --> Idle: 重新仲裁
    }
```

- Open、Healthy 和 Sealed 是新业务调用的必要条件，还须同一提交点检查线程、回调、暂停与句柄资格。正在执行时的晚绑定只改变本次调用记录，不能重新开放目录。
- 关闭与故障可以同时成立。Closing、Healthy 允许推进既有完成链，Closing、Faulted 仅处理外部确认及受控清理。排空超时保持 Closing。执行资格与保活租用分别判定，存在未退出的用户时不能进入 Closed。
- 完整展开后仍须按当前健康与寿命决定下一步。执行期强制中止不能保证完整清理时先置 Faulted。外部诊断副本可活过关闭。公有调用状态中的 Thrown 指穿过最外边界的未处理异常，VM 内部的抛出事件可被捕获。

### 方法、类型和执行的独立进度

| 对象 | 正常进度 | 拒绝、驱逐和重新使用 |
| --- | --- | --- |
| 闭合类型 | Declared → BasesResolved → LayoutReady → DispatchReady | 约束组内候选不对外发布。失败撤销在建阶段，不污染已发布的无关类型 |
| 方法 | 声明 → 验证中 → 已验证 → 入口就绪 | 已验证仍可没有代码。无租用可驱逐入口，重建须复核同一语义。预热不产生额外持有 |
| 类型初始化 | 未触发 → 运行中 → 完成或失败 | 准备、预热、凭证与驱逐均不触发或重置 .cctor。失败根随类型存活 |
| 抛出 | 搜索 → 清理 → 进入处理器或越过边界 | 嵌套分派先保存父记录。清理内已捕获的异常返回原续点，逃出的新异常才取代旧目的地 |

### CoreLib 引导进度（提案）

[引导方案](../design/021-corelib-bootstrap.md)在同一上下文内记录以下进度。各项是能力的生效范围，未增加宿主状态。

| 进度 | 在何时改变 | 失败和重试 |
| --- | --- | --- |
| 尚无对象计划 | 封闭输入已确定，标量闭包可独立验证 | 无对象计划不得进入对象方法 |
| 引导计划已发布 | Preparing 内的基础身份、布局、必要服务及启动依赖全部通过 | 失败不发布本次新增集合，已发布入口保持原状态 |
| 正建立临时根 | Running 内首次请求对象能力，受保护地建立堆、静态根和特殊对象 | 可完整撤销时退回已发布计划。禁止宿主重入 |
| 对象能力可用 | 根及特殊对象一起提交，后续按规则触发模块及类型初始化 | .cctor 失败按闭合类型保留。不可撤销的引导故障进入 Faulted，禁止重放 |

## R0 的实际可观察状态

[同步前缀](../contracts/ABI.md)只提供空槽 → 活动 → 退役该代次。错误线程和重复创建不改变活动槽，过期标识不能关掉新实例。线程诊断独立于槽，成功关闭后仍可查。R0 没有 Loading 后的装载、封闭及执行入口。

## NY23 历史宿主行为

```mermaid
stateDiagram-v2
    [*] --> Empty
    Empty --> Ready: create 成功
    Empty --> Empty: 初始化失败
    Ready --> Ready: load / resolve
    Ready --> Executing: 入口校验成功
    Executing --> Ready: 返回或受控异常
    Executing --> Executing: 拒绝重入或销毁
    Ready --> Closed: destroy 成功
    Closed --> [*]
```

| 操作 | 前置 | 失败效果 |
| --- | --- | --- |
| create | 无活动实例且 ABI 一致 | 释放临时资源，原活动实例保持 |
| load | Ready，所有者线程 | 不增加已发布程序集或覆盖旧映像 |
| resolve | Ready，有效程序集 | 不发方法句柄，保留当前上下文 |
| invoke | Ready，有效方法和正确参数 | 验证失败不进入 Executing。受控异常按栈展开后返回 Ready |
| destroy | Ready，无活动帧与未退出的工作线程 | 拒绝后仍由原持有者负责关闭 |
| diagnostic | 当前线程 | 查询不会重置原错误，容量不足仅更新 needed |

```mermaid
stateDiagram-v2
    [*] --> Unresolved
    Unresolved --> Resolved: 完整签名匹配
    Resolved --> Verified: 入口验证通过
    Resolved --> Rejected: 非法或不支持
    Verified --> Interpreted: 选择解释
    Verified --> Compiled: 命中兼容 AOT
    Interpreted --> Verified: 完成或展开
    Compiled --> Verified: 完成或展开
    Rejected --> [*]
```

方法图描述一次解析与调用选择。拒绝只终止本次尝试，不能让未调用的合法方法失效。关闭撤销整个上下文，包括已缓存方法。后续新建的上下文使用新代次，旧句柄不可恢复。

## 单基线启动计划的状态

仅在 [TASK-012](../tasks/TASKS.md) 的实验宿主内使用。该状态属于方法路由，与 Context 是否 Ready 分开。即使一次调用后上下文回到 Ready，路由仍保持已发布状态。

```mermaid
stateDiagram-v2
    [*] --> Unprepared
    Unprepared --> Checking: 所有者线程准备受信输入
    Checking --> Rejected: 任一项失败
    Checking --> Published: 全量校验后一次提交
    Published --> Published: 调用或拒绝再次修改
    Rejected --> Closed: 清理临时状态并关闭
    Published --> Closed: 排空后关闭
    Closed --> [*]
```

Checking 及 Rejected 均不可获得候选业务句柄。Published 不回到 Checking，销毁后重建使用新的上下文身份。完整包恢复由宿主发起，首版不支持跨版本保留活动帧。
