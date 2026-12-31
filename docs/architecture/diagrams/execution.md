# 单内核的准备与调用时序

[目标架构](../ARCHITECTURE.md) · [状态和契约](../../contracts/kernel.md) · [准备提案](../../adr/0010-method-preparation.md)

## 入口准备与执行

[当前准备边界](../../design/033-call-obligations.md)采用普通调用的有限区。图中建议性预热、严格请求与开放分派仍为后续能力。真实接收者在已验证的有限目标中选择，固定缺件不得推迟到执行时才报告。

```mermaid
sequenceDiagram
    participant H as 宿主
    participant V as VM
    participant L as 映像与类型
    participant P as 方法准备
    participant B as 后端与服务
    H->>V: 创建、登记 DLL、请求封闭
    V->>L: 核对来源、目标、能力和可选启动路由
    alt 封闭失败
        V-->>H: 保留 Loading，不发业务句柄
    else 完整发布
        V-->>H: Sealed，可按完整签名解析
    end
    Note over H,B: 以下假设已成功封闭并解析方法
    H->>V: 普通调用、建议性预热或严格请求
    V->>P: 提交方法实例、后端要求、额度
    P->>P: 核对方法结构、栈合并与异常后继
    P->>L: 核实固定依赖、参数变换、布局与初始化义务
    P->>P: 合并写入、返回来源和借用事实，重核受影响来路
    P->>B: 只读核对所需服务、效果、后端资格和根图
    alt 建议性预热
        P-->>V: 逐项报告，归还临时租用
        V-->>H: 报告成功、失败或未决，不签发凭证
    else 严格请求
        P->>P: 证明清理、回调与分派的完整闭包
        P-->>V: 备齐入口及租用，或拒绝且不发布
        V-->>H: 凭证或首错，不执行托管代码
    else 普通调用
        P-->>V: 有限直调区验证结果与根入口
        opt 入口拒绝
            V-->>H: 输出不变，无业务写入
        end
    end
    Note over H,B: 只有普通调用通过预检或另行持证调用才进入下段
    V->>V: 核对资格，发布参数根并按需激活对象
    V->>B: 按触发顺序初始化，进入入口
    opt 普通调用首次到达未发射方法或越过守卫
        B->>V: 保留调用者、参数根、已提交写入及续点
        V->>P: 固定目标按摘要发射，守卫目标另验直调区
        P-->>V: 取得目标租用或报告首错
        alt 成功
            V->>B: 交接实参，进入目标
        else 守卫或发射拒绝
            V->>V: 保留首错，终止当前请求，目标进入为零
        end
    end
    opt 已经进入的后端交还控制
        B-->>V: 返回、抛出或中止
    end
    V-->>H: 仅成功提交输出，失败附阶段与处置
```

[准备契约](../../contracts/kernel.md)允许普通 invoke 在内部完成验证。预热不授予执行资格。实际分派可以发生在严格凭证内，但目标必须来自已批准集合。任何路径都不得因晚失败重新执行已写入的业务操作。

## 跨帧异常为何不能提前弹帧

```mermaid
sequenceDiagram
    participant A as 上层解释帧 A
    participant VM as VM 异常控制器
    participant B as 下层编译帧 B
    A->>B: 调用，外层带过滤器
    B->>B: 写入 1 后抛出，内层带 finally
    B->>VM: 交出异常根、当前位置与清理续点
    Note over VM,B: B 的局部、根、清理动作保留
    VM->>A: 搜索处理器，执行过滤器
    A-->>VM: 读到 1，匹配
    VM->>B: 开始展开，运行 finally
    B-->>VM: 写入 2，结束清理
    VM->>VM: 释放 B 的根与帧
    VM->>A: 进入处理器，读到 2
```

只有逃出过滤器的托管异常才按未匹配处理。过滤器内捕获后仍可正常返回。父帧在调用点的活值、过滤器所需活值和 B 的待清理活值同时有效。若 B 在清理内部抛出并捕获新异常，恢复原展开记录。若新异常逃出清理，才从新抛出位置重启搜索并废弃旧目的地。两者均不得重做已完成的清理。上图角色互换也必须成立。

## GC、回调返回与关闭竞争（R7 提案）

```mermaid
sequenceDiagram
    participant H as 所有者
    participant V as 准入与生命周期
    participant T as 阻塞的服务
    participant G as 回收器
    T->>V: 发布根，保留租用，交还执行权
    G->>V: 封住准入，记录周期与参与者
    H->>V: 请求关闭，停止接受新业务
    T->>V: 登记原生完成通知，不直接读堆
    alt 全员稳定
        V-->>G: 可以扫描
        G->>V: 完成后恢复仲裁
    else 停车超时
        V-->>G: 取消本周期，不扫描
    end
    H->>V: 限额推进，重查当前代次与租用
    alt 健康
        V->>T: 仅允许已受理的续行
    else 已故障
        V->>T: 仅允许原生归还与清理
    end
    T-->>V: 在途退出，外部注销另行确认
    alt 仍有使用者或待确认项
        V-->>H: 保留 Closing 与相关存储
    else 已安全排空
        V-->>H: 交付首故障副本，释放一次，Closed
    end
```

准入与冻结共用一个提交点。若返回先取得执行权，该线程必须进入本次暂停参与集合。准入锁不跨扫描、外部调用和等待持有。详见[锁顺序](../../design/023-managed-memory.md)与[注销和排空](../../design/024-host-lifecycle.md)。

## 浅复制中的槽回写与轮询（提案）

对照[真实 IL](../../evidence/corelib-boundaries.md)和[服务绑定](../../design/021-corelib-bootstrap.md)。图中仅展开带引用分支。每次可回收的操作都先发布根。

```mermaid
sequenceDiagram
    participant C as 调用者
    participant M as MemberwiseClone 帧
    participant V as VM 服务
    participant H as 堆与根
    participant B as Buffer 托管体
    C->>M: 持有源 this，预留接收区
    M->>M: 保存源 this 到局部 0
    M->>V: 借用局部槽，源 this 独立存活
    V->>H: 建立同形的零初始化目标
    alt 分配失败
        V-->>M: 不回写，按已支持的失败协议退出
    else 新目标已受保护
        V->>M: 更新局部 0 后释放多余临时根
        M->>V: 查询受限范围和引用图
        V-->>M: 数据起点、范围和是否含引用
        M->>B: 传目标与源的内部地址和所有者
        loop 每个字节批次及余段
            B->>V: 移动本段并提交完整引用的屏障
            B->>V: FastPollGC
            V->>H: 如需收集，保活两个所有者
        end
        B-->>M: 复制完成
        M-->>C: 交接局部 0，接收根生效后释放发送根
    end
```

## P4 差分实验的启动顺序

下图为[实验设计](../../design/012-dhe.md)内部顺序，不增加公开 C 函数。该实验单独评估，不参与新内核的启动验收。

```mermaid
sequenceDiagram
    participant H as 独立实验宿主
    participant P as 离线计划
    participant V as VM 注册器
    participant E as 调用入口
    H->>P: 基线制品与候选构建
    P-->>H: 完整绑定与依赖理由
    H->>V: 在封闭输入的私有阶段提交启动计划
    V->>V: 验证全部实例、桥、目标和根图
    alt 任一项不成立
        V-->>H: 丢弃临时表并记录首次失败
    else 全部通过
        V->>E: 一次发布完整路由
        V-->>H: 可以解析业务入口
        H->>E: Tick
        E-->>H: 结果与可关联的实际后端记录
    end
```

失败时宿主另选完整包。已经进入业务的方法不能因为后端异常而重试。
