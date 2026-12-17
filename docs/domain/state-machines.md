# 上下文与方法状态机

[不变量](business-rules.md) · [错误码](../contracts/error-codes.md) · [宿主设计](../design/002-host.md)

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
