# 2026-12-17 · 微软 .NET 10 参考组重复性实测

[原始 A](reference-a.json) · [原始 B](reference-b.json) · [工作量定义](../../development/benchmark-cases.md) · [统计与复跑](../../development/benchmark-suite.md)

**结论**　同机、同程序连续采集两组，五项校验和全部符合预期。B 相对 A 的中位耗时变化最大约 1.22%，出现在对象分配。两组都测到每个对象操作分配 24 字节。所有项目均为 NO_ALERT。该次 A/A 复测只能说明这次运行的重复性，不能据此给出 NovaCLR 的性能或跨运行时排名。

## 数据

| 用例 | A ns/op | B ns/op | B/A | A / B 相对 MAD | 最短正式批 ms（A / B） | 最大 B/op（A / B） |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| BM-001 分支限幅 | 1.330 | 1.330 | 1.0002 | 0.35% / 0.39% | 2.732 / 2.739 | 0 / 0 |
| BM-002 依赖乘加 | 0.882 | 0.883 | 1.0022 | 0.26% / 0.92% | 3.651 / 3.651 | 0 / 0 |
| BM-003 委托映射 | 2.204 | 2.204 | 1.0001 | 0.19% / 0.40% | 4.564 / 4.564 | 0 / 0 |
| BM-004 对象分配与保留 | 6.611 | 6.530 | 0.9878 | 1.41% / 1.54% | 3.131 / 3.137 | 24 / 24 |
| BM-005 64 个冷却计数器的一步 | 83.562 | 83.827 | 1.0032 | 0.23% / 0.12% | 5.414 / 5.417 | 0 / 0 |

按未舍入数计算 B/A。每项工作量不同，只做横向的 A 与 B 对照。零分配指该线程正式批次内没有观察到托管分配。BM-005 包含简单规则循环，未包含宿主调用、渲染和帧调度。

## 采样条件

- Windows 10 build 19045，win-x64，Intel Core i7-9700K，8 个逻辑处理器。SDK 10.0.302，运行时 10.0.10，Release，关闭分层编译、使用工作站 GC，计时频率 10,000,000 Hz。
- 每组独立构建。Reference.dll 的 SHA-256 均为 `cb59175c93e943103796aa9b8baa3a8f59d2d6913a54bb227b1635204cba9cc7`。源码、工具摘要和命令在 JSON 内。
- 每组 7 轮，每轮 5 个独立进程，每进程 5 批预热和 11 批正式测量。两组合计 70 个进程、350 批预热和 770 批正式测量，没有按测量结果删除样本。
- 两组顺序执行，未控制温度、调度、频率及后台负载，未跨日验证。无不同修订间的交错对照。未测启动、RSS、GC 暂停、AOT、LeanCLR、NovaCLR、引擎或设备端表现。

## 从工作区根目录复核

```powershell
$d = 'docs/evidence/benchmark-20261217'
python scripts/benchmark.py verify "$d/reference-a.json"
python scripts/benchmark.py verify "$d/reference-b.json"
python scripts/benchmark.py compare "$d/reference-a.json" "$d/reference-b.json"
```

复核只读历史数据。采集新报告按[操作手册](../../development/benchmark-suite.md)在本机创建新目录，使用本机标签。跨机器报告分开解释。
