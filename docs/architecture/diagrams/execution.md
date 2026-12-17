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
        L-->>A: 模块身份
        A-->>H: 程序集句柄
        H->>A: resolve 完整签名
        A->>L: 查找入口
        L-->>A: 方法身份
        A-->>H: 方法句柄
        H->>A: invoke_i32
        A->>V: 验证可达代码并执行
        V-->>A: 临时结果或错误
        A-->>H: 成功后才写回结果
    end
    H->>A: destroy
    A-->>H: 撤销句柄
```

加载失败时上下文仍存在，由宿主负责销毁。诊断在下一次覆盖前复制。脚本已经造成的外部副作用由宿主单独管理。
