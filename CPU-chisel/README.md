# 在原稿上修复 CPU

基于 `56ceb004d3fec975d5c33a937f12bef32b6453da`，沿用原文件和模块：Decoder、Issuer、Executer/ALU/LSU/BRU、Committer、Predictor、Cache、CPU、StudentTop。

保留四发射、四 ALU、环形 RS/ROB、共享两级部分积乘法器与 32 级除法器、ROB 中 store-to-load forwarding、LHT/PHT 与 Gshare 混合预测、四个 I-cache bank、四路 SRAM Cache、LRU 和脏块回写。Config 中容量与发射配置保持原样。CPU 直接控制 AXI。

修复包括立即数位段、类型/拼写、默认连线、x0/同组依赖/CDB 与退休旁路、JALR 旧操作数、RS 队列移位、乘除法进位及符号边界、按字节转发、部分写缺失、替换脏行、独立 AW/W 握手和回滚后的事务排空。

Cache 元数据按 way/set 表示，并让每路每种元数据只有一个索引写入口；容量、查找与替换算法不变。RS/ROB 广播按物理槽更新，保留环形队列与从老到新的选择顺序，避免动态写展开为大量重复逻辑。

2026-11-29：`CPU` 类直接维护有序 AXI 读，并在 D-cache miss 期间继续查询 I-cache；总读 outstanding 深度为 `issueWidth+loadConcurrency`。重定向保留事务并丢弃旧指令响应，没有新增模块、类或源码文件。

`Config.scala` 中 `loadConcurrency=4`：LSU 使用参数化待返回 slot，D-cache 的多个 load miss 通过 CPU 内状态和现有 Cache replay 重叠 AXI 等待。单 Cache lookup/replay、LRU 和脏回写保持原结构。

`storeBufferWidth=4`：普通 RAM store 进入 committed FIFO 后即可退休，后台按序写 D-cache；LSU 按年龄合并 FIFO/ROB forwarding，年轻 load replay 也合并 committed bytes。已完成但与待 replay word 重叠的 head 保留到 hazard 消失，非重叠 store 不再等待全部 load。MMIO 退出等待全部写入排空，单写通路和 store 提交组边界未取消。

Cache 查询已流水化：load hit 返回同拍可接收新查询，I-cache 旧组交付 Decoder 同拍可查询下一组；store/refill/writeback 仍独占 SRAM，整组四发射交付和背压保持不变。当前配置为256 sets/4-way，数据容量约为原128 sets配置两倍；4B缓存行、ROB、取指缓冲和前缀译码未改。

前端加入 64 项直接映射 BTB：方向预测在 fetch 查询，首个 taken 条件分支/JAL 截断组并提供下一 PC，预测元数据随 Decoder 传递，Issuer 不重复重定向。BTB miss 与 JALR 保留 Issuer 后备；RAS 和执行阶段误预测恢复未实现。实现原理和验证范围见 [REPAIR_NOTES.md](REPAIR_NOTES.md) 与根目录 progress.md。

逐文件说明见 [REPAIR_NOTES.md](REPAIR_NOTES.md)。

最新交接状态见 [progress.md](../progress.md)；本地环境安装、IPC 和综合的完整命令见 [LOCAL_TESTING.md](../docs/LOCAL_TESTING.md)。

## 复现

```sh
scala-cli run CPU-chisel --server=false -M cpu2026.Generate
make build APPIMAGE=
scala-cli run CPU-chisel --server=false -M cpu2026.ModuleTests
scala-cli run CPU-chisel --server=false -M cpu2026.CommitterTests
python3 tests/regression.py --sim build/sim --seeds 20
for case_dir in testcases/correctness_*; do
  [ "${case_dir##*/}" = correctness_pi ] && continue
  python3 scripts/testcase.py --case "${case_dir##*/}" --sim build/sim --max-cycles 100000000 --latency 10
done
python3 tests/build_stress.py
python3 tests/regression.py --sim build-stress/sim --seeds 20 --stress
AXI_READ_DEPTH=1 python3 tests/regression.py --sim build-stress/sim --seeds 0 --stress
```

2026-11-26 历史验证：编译与 RTL 生成通过；模块测试通过；官方正确性 18/18 通过（排除 `pi`，`MAX_CYCLES=100000000`、`LATENCY=10`）；普通与随机阻塞 AXI 各通过 21 个程序、6,574 项自检。这些历史结果不代表后续修改的验证结论。

`qsort`、`tak` 超过默认 100 万周期，不能声称默认周期限制全部通过。当前 Committer 每周期最多按序退休 issueWidth（4）条，store 串行且每周期最多更新一个分支；完整周期与验证范围见 [VALIDATION_ISSUEWIDTH.md](VALIDATION_ISSUEWIDTH.md)，IPC 与面积见 [PERFORMANCE.md](PERFORMANCE.md)。
