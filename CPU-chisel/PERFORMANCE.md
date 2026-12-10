# 2026-12-10 局部优化结果

2026-12-10：在 `codex/ipc-verified-20261210` 保存正确性验证后的局部优化；父提交为 `32831f3`，不合并 main。D-cache 保留 4 KiB，I-cache 总计 16 KiB。当前几何平均 IPC 为 **0.76494971**，相对 main 已记录基线 0.58691037 提升 **30.34%**。IPC 尚未达到 1，**尚未确认整机面积不超过 36,000 µm²**。

当前候选在本次恢复后重新测试。基线为父提交已记录结果，不声称本次重测。测试程序、预期输出及指令计数未修改，LATENCY=10，MAX_CYCLES=100000000。

| 用例 | 基线 cycles | 当前 cycles | 当前 IPC |
| --- | ---: | ---: | ---: |
| perf_median | 14057 | 11660 | 0.5970 |
| perf_multiply | 15089 | 14072 | 1.5436 |
| perf_qsort | 272399 | 218979 | 0.6389 |
| perf_rsort | 462370 | 306161 | 0.6393 |
| perf_towers | 8013 | 6789 | 0.7774 |
| perf_vvadd | 11299 | 6607 | 0.6847 |

17 项既有正确性、普通/随机 AXI 回归及模块测试通过。修改说明、验证范围、面积边界及复现命令见 [REPAIR_NOTES.md](REPAIR_NOTES.md)。

## 历史结果

benchmark                  instructions       cycles        IPC
perf_median                        6961        15262     0.4561
perf_multiply                     21722        16661     1.3038
perf_qsort                       139900       289805     0.4827
perf_rsort                       195719       462631     0.4231
perf_towers                        5278         8149     0.6477
perf_vvadd                         4524        11413     0.3964
GEOMEAN                                                  0.5610
