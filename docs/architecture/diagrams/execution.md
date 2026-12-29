# 加载与调用的交互

[架构入口](../ARCHITECTURE.md) · [状态机](../../domain/state-machines.md)

```mermaid
sequenceDiagram
    participant H as C 宿主
    participant A as ABI
    participant L as 加载与解析
    participant V as 验证与执行
    H->>A: create 与 load
    A->>L: 有界复制并检查结构
    alt 映像非法
        L-->>A: 错误位置
        A-->>H: 错误码，未发布程序集
    else 结构合法
        L-->>A: 模块身份，增载后清除旧标量程序缓存
        A-->>H: 程序集句柄
        H->>A: resolve 完整签名
        A->>L: 查找入口
        L-->>A: 方法身份
        A-->>H: 方法句柄
        H->>A: invoke_i32
        A->>V: 验证可达代码
        opt 外部静态调用
            V->>L: 解析 AssemblyRef、类型转发、名称和完整签名
            L-->>V: 唯一目标或失败
            V->>V: 校验原版方法及传递调用，保留 VM 布局服务
        end
        V->>V: 共享深度与步数执行，失败不重放
        V-->>A: 临时结果或错误
        A-->>H: 成功后才写回结果
    end
    H->>A: destroy
    A-->>H: 撤销句柄
```

加载失败时上下文仍存在，由宿主负责销毁。诊断在下一次覆盖前复制。脚本已经造成的外部副作用由宿主单独管理。

## P4 差分实验的启动顺序

下图为[实验设计](../../design/012-dhe.md)内部顺序，不增加公开 C 函数。普通 M1 路径沿用上图。

```mermaid
sequenceDiagram
    participant H as 独立实验宿主
    participant P as 离线计划
    participant V as VM 注册器
    participant E as 调用入口
    H->>P: 基线制品与候选构建
    P-->>H: 完整绑定与依赖理由
    H->>V: 在干净上下文中准备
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
