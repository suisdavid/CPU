# 本地 IPC 测试和综合

分支 `codex/ipc-prefetch-20261212` 基于 `39a0eac`，包含四槽流式预取、重定向当拍取指、直接译码、ROB 退休槽位复用及 LSU 和 AXI 读地址直送。D-cache 为 4 KiB。所有工程内命令均从仓库根目录执行。

## 1. 代码和环境

新克隆：

```bash
git clone --branch codex/ipc-prefetch-20261212 --recurse-submodules https://github.com/suisdavid/CPU.git
cd CPU
```

已有克隆：先提交或 stash 自己的未提交改动，再执行：

```bash
git fetch origin
git switch codex/ipc-prefetch-20261212
git pull --ff-only origin codex/ipc-prefetch-20261212
git submodule update --init --recursive
```

下面使用 Linux x86-64 Docker 环境。需要先安装并启动 Docker；macOS/Apple Silicon 上也指定 `linux/amd64`，因为这里下载的是 x86-64 sv2v。Apple Silicon 仿真执行会更慢。没有可用 Docker 时，可在 Linux x86-64 虚拟机/服务器中使用相同工具版本和工程命令。

```bash
# 课程工具链：Verilator、固定版本 Yosys/ABC、ASAP7、OpenSTA。
docker build --platform linux/amd64 --build-arg BUILD_JOBS=2 -t cpu2026 .
# 增加 JDK 21、Scala CLI 1.12.3、sv2v 0.0.13。
docker build --platform linux/amd64 -f Dockerfile.local -t cpu2026-local .
docker run --rm -it --platform linux/amd64 \
  -v "$PWD":/work -w /work \
  -v cpu2026-local-cache:/root/.cache \
  cpu2026-local bash
```

后续命令都在容器的 `/work` 中运行。首轮构建和依赖下载需要联网，后续重用镜像及缓存。新加的 `Dockerfile.local` 已检查命令和固定下载地址，但本次交接未重新构建镜像。

```bash
set -euo pipefail
java -version
scala-cli version
verilator --version
yosys -V
sv2v --version
sta -version
```

本检查点验证环境为 Scala 2.13.12、Chisel 6.4.0、firtool 1.62.0、Verilator 5.032；Docker 镜像为历史工具配置，本轮未重新构建镜像。Scala/Chisel 版本由源码 directives 指定，`--jvm system` 使用容器的 JDK 21。课程 Dockerfile 固定 Yosys commit `70a11c6bf0e8dd669f56c7da3587f78b405138e2` 和对应 ABC。

### OpenSTA 链接报 `lto1: internal compiler error`

若日志在 `[100%] Linking CXX executable sta` 后出现 `return_token, at opts-common.cc:2137`，这是 GCC 13 在 OpenSTA 的 LTO 链接过程中报内部错误。更新后的 Dockerfile 在检出固定版本 OpenSTA 后，显式禁用其 Release IPO/LTO，再正常执行 Release 构建。该版本 CMakeLists.txt 会覆盖命令行的 IPO 变量，单独添加 `-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF` 不足以关闭它。

使用包含修复的 Dockerfile 后重新执行上面的两条 `docker build` 命令即可；正常可复用未变化的缓存层，不需要 `--no-cache`。修复后的 OpenSTA 配置日志应显示 `IPO/LTO: disabled for CPU image (GCC 13 workaround)`。此改动只涉及 OpenSTA 工具构建，不改动 CPU RTL、Yosys/ABC 或工艺库。

## 2. IPC

仓库已提交生成好的四提交 RTL。未修改 Chisel 时可直接构建仿真器；修改过 Chisel 时先重新生成：

```bash
scala-cli run CPU-chisel --server=false --jvm system -M cpu2026.Generate
```

构建并运行官方六个性能用例：

```bash
make build APPIMAGE= VERILATOR=verilator BUILD=build/local JOBS=2
make perf APPIMAGE= SIM=build/local/sim MAX_CYCLES=100000000 LATENCY=10 \
  | tee build/local/ipc.txt
```

默认集合由 `testcases/perf_*` 自动发现，包含且仅包含 `perf_median`、`perf_multiply`、`perf_qsort`、`perf_rsort`、`perf_towers` 和 `perf_vvadd`。`config.mk` 不再配置 correctness 程序作为默认 IPC benchmark。

`SIM=` 复用构建好的仿真器。2026-12-12 使用 `LATENCY=10`、`MAX_CYCLES=100000000` 重测基线与候选，六项官方性能几何平均 IPC 从 **0.87541023 增至 1.13614484（+29.78%）**。测试集固定在 `29f980727f7d99a1842a58f34091c7579ba3fe85`。逐项结果和对照见 [性能记录](../CPU-chisel/PERFORMANCE.md)。

只运行一个官方性能用例：

```bash
make perf APPIMAGE= SIM=build/local/sim Case=perf_qsort MAX_CYCLES=100000000 LATENCY=10
```

### 条件分支方向预测准确率

正常仿真器支持可选的 `PREDICTOR_STATS=1` 统计。下面命令使用相同官方六项和 `LATENCY=10`，检查退出答案并打印每项的已提交条件分支数、误预测数、taken 比例、local/gshare 准确率及 chooser 数据：

```bash
PREDICTOR_STATS=1 python3 - <<'PY'
import os, subprocess, sys
from pathlib import Path
sys.path.insert(0, str(Path('scripts').resolve()))
from oj_io import prepare_case, compare_output
sim = Path('build/local/sim').resolve()
for case in sorted(Path('testcases').glob('perf_*')):
    data, answer = prepare_case(case, 100000000, 10)
    run = subprocess.run([str(sim)], input=data, text=True,
                         capture_output=True, env=os.environ)
    assert run.returncode == 0 and compare_output(run.stdout, answer) is None
    print(case.name)
    print('\n'.join(x for x in run.stderr.splitlines() if x.startswith('PREDICTOR')))
PY
```

这些统计只覆盖已提交的**条件分支方向**，不包括 JAL/JALR 目标预测，也不直接表示 BTB 命中率。11 月 29 日 BTB 实验前后总方向准确率为 79.80% 与 79.83%，当时 `qsort` 为 71.46%，`towers` 为 65.13%；这是历史测量，不是本轮提前恢复版本的新预测准确率。因此当时 BTB 的 IPC 收益来自 fetch 目标重定向，而不是方向表准确率提高。

### 流水线观察与写回背压

将上面的统计命令前缀改成 `CPU_STATS=1 PREDICTOR_STATS=1`，并将最后的过滤条件改为 `x.startswith(('PIPELINE', 'PREDICTOR'))`，即可同时打印内部队列、load/replay、store 和写事务观察值。只使用 `scripts/testcase.py --kind perf` 会汇总 IPC 而不转发这些原始 stderr 行。计数按默认 16 项 ROB、4 个 LSU slot 定义；它们可重叠，`rob_unready` 是旁路前的寄存 ready，`issued` 包括错误路径，不能相加当作互斥停顿占比。标量化 RTL 若没有可访问字段会报告 `available=0`。

```bash
python3 tests/build_stress.py --verilator verilator --out build/stress-local --jobs 2
python3 tests/regression.py --sim build/stress-local/sim --stress
AXI_WRITE_DEPTH=4 python3 tests/regression.py --sim build/stress-local/sim --stress
AXI_WRITE_DEPTH=4 AXI_B_DELAY=1000 AXI_WRITE_ON_B=1 python3 tests/regression.py --sim build/stress-local/sim --stress
AXI_READ_DEPTH=1 python3 tests/regression.py --sim build/stress-local/sim --stress --seeds 0
```

`AXI_WRITE_DEPTH` 控制从机允许的未完成写响应数，默认 1；`AXI_B_DELAY` 默认 LATENCY+1，再叠加随机延迟；设置 `AXI_WRITE_ON_B` 后内存直到 B 握手才更新，用于检测 load 是否越过尚未完成的写回。仿真器 stderr 的 `max_outstanding_writes` 是实际覆盖数，不能用配置深度代替。每组完整回归为 21 个程序、6,786 项检查；定向程序为 1,766 项。

要核对预取合并、失效和总线覆盖，可用下面的命令直接读取压力仿真器的 stderr。计数器仅适用于默认的四取指 bank、四个 load 槽位和当前 RTL 信号布局。`available=0` 表示内部信号不可用。

```bash
PREFETCH_STATS=1 AXI_WRITE_ON_B=1 python3 - <<'PY'
import os, subprocess, sys
sys.path.insert(0, "tests")
from regression import directed, SUCCESS
image = directed().finish()
for seed, rd, wr, delay in [(20261213, 4, 4, 1000), (20261214, 1, 1, 12), (20261215, 8, 4, 150)]:
    env = dict(os.environ, AXI_READ_DEPTH=str(rd), AXI_WRITE_DEPTH=str(wr), AXI_B_DELAY=str(delay))
    result = subprocess.run(["build/stress-local/sim", str(seed)], input=image,
                            text=True, capture_output=True, env=env, check=True)
    assert result.stdout.strip() == str(SUCCESS)
    print(seed, result.stderr)
PY
```

正确性检查与上述六项性能统计分开：使用 CPU-Simulator 19 个既有测试中排除 `pi`、`qsort` 的 17 项，不添加新的 benchmark。`tests/regression.py` 中的定向和随机程序仅作功能回归：

```bash
scala-cli run CPU-chisel --server=false --jvm system -M cpu2026.CommitterTests
scala-cli run CPU-chisel --server=false --jvm system -M cpu2026.LsuTests
# 可选的算术模块回归
scala-cli run CPU-chisel --server=false --jvm system -M cpu2026.ModuleTests
python3 tests/regression.py --sim build/local/sim
for case_dir in testcases/correctness_*; do
  case "${case_dir##*/}" in correctness_pi|correctness_qsort) continue ;; esac
  python3 scripts/testcase.py --kind correctness --case "${case_dir##*/}" \
    --sim build/local/sim --max-cycles 100000000 --latency 10
done
```

本版 `correctness_tak` 为 837,775 周期。Verilator 5.032 与 chiseltest 6 配合时，模块测试若缺少 `__pch.h.fast` 或 `__pch.h.slow`，可在命令前加 `MAKEFLAGS='VK_PCH_I_FAST= VK_PCH_I_SLOW='`。本轮使用此设置通过 CommitterTests 和 LsuTests。

## 3. 课程默认综合：面积和时序

### 有边界的 FakeRAM 估算（历史准备记录）

以下为 2026-11-29 的准备阶段记录。2026-12-12 未进行新的整机综合。历史使用 Docker `cpu2026-local`：Yosys 0.63 (`70a11c6bf`)、sv2v 0.0.13、Verilator 5.020、OpenSTA 3.1.0、Python 3.12.3。当前容器可用内存约 7.2 GiB，低于历史默认扁平化综合被杀的环境，**不能保证全设计综合在20分钟内完成，因此本次没有启动全量 Yosys/ABC 综合**。

可以只生成 RTL、elaboration 和 RAM 清单；这些步骤本次耗时约139秒：

```bash
scala-cli run CPU-chisel tests/GenerateArea.scala --server=false --jvm system \
  -M cpu2026.GenerateArea -- build/area-current-input
timeout 240 python3 tests/measure_area.py --mode hierarchy --prepare-only \
  --filelist build/area-current-input/filelist.f --out build/area-current \
  --yosys yosys --abc yosys-abc --sv2v sv2v --asap7-lib /opt/asap7/lib
```

准备结果位于 `build/area-current/hierarchy/`，其中 `elaborated.json` 用于核对实际 SRAM 实例，`ram/manifest.json` 包含 FakeRAM 模型。当前256 sets/4-way配置的SRAM估算为 **11,265.52 µm²**。该数值不包含标准单元逻辑，不能当作CPU总面积；完整面积和频率仍需在内存充足且能证明20分钟内完成的平台上执行后续综合。

### 课程默认综合

不能直接把当前包含聚合类型的提交 RTL 交给 Yosys 前端。先从同一 Chisel 源码生成无聚合 RTL，再用 sv2v 规范化语法，不修改 CPU 配置和架构：

```bash
scala-cli run CPU-chisel tests/GenerateArea.scala --server=false --jvm system \
  -M cpu2026.GenerateArea -- build/local-area-input
sv2v -D SYNTHESIS build/local-area-input/student_top.sv \
  > build/local-area-input/student_top.v
printf 'student_top.v\n' > build/local-area-input/yosys.f
```

运行课程原有 `MODE=opt` 综合及 OpenSTA：

```bash
make synth APPIMAGE= YOSYS=yosys ABC=yosys-abc STA=sta \
  ASAP7_LIB=/opt/asap7/lib \
  FILELIST=build/local-area-input/yosys.f \
  SYNTH_OUT=build/local-synth MODE=opt CLOCK_PERIOD_NS=2.0 \
  | tee build/local-synth.log
```

**只有成功执行到结束才有完整结果。** 输出为：

- `build/local-synth/opt/report.txt`：面积与时序摘要。
- `build/local-synth/opt/report.json`：完整结构化报告。
- `build/local-synth/opt/mapped.v`：映射网表。
- `build/local-synth/opt/timing.rpt`：时序路径。
- `build/local-synth/opt/synth.log`：综合日志。

此前约 9.7 GiB 环境中的默认扁平化流程曾被 SIGKILL 终止，疑似内存不足；所需峰值内存尚未确认。应给 Docker/虚拟机更充足的内存，不能保证未经实测的内存容量一定足够。`CLOCK_PERIOD_NS=2.0` 是目标，不代表已经达到 500 MHz。

## 4. 可续跑的层次化面积流程（可选）

该流程保留层次、跳过 `opt_hier`，逐模块清理并映射。**它不等同于默认 `MODE=opt` 的课程评测结果，不运行 OpenSTA。** 最终全设计映射与面积汇总尚未跑完，本次按用户要求停止，不声称端到端通过。

先执行上面的 `GenerateArea` 命令，随后：

```bash
python3 tests/measure_area.py --mode hierarchy --prepare-only \
  --filelist build/local-area-input/filelist.f --out build/local-area \
  --yosys yosys --abc yosys-abc --sv2v sv2v --asap7-lib /opt/asap7/lib
python3 tests/resume_area.py \
  --script build/local-area/hierarchy/synth.ys --yosys yosys --stop-before-techmap
python3 tests/hierarchical_area.py \
  --script build/local-area/hierarchy/synth.ys --yosys yosys --abc-limit 0
python3 tests/parallel_area.py \
  --script build/local-area/hierarchy/synth.ys --yosys yosys --abc-prefix 0 --jobs 2
```

资源紧张可将最后一步改为 `--jobs 1`；也可使用 `hierarchical_area.py` 不带 `--abc-limit` 完成全串行流程。不要在相同输出目录并发运行两个驱动脚本。

并行流程成功后，报告为 `build/local-area/hierarchy/parallel-result/report.json`，网表为同目录 `mapped.v`。串行输出到 `module-result/`。临时文件或单模块映射成功不代表已获得总面积。

同目录、相同输入和工具下，重跑对应续跑命令会校验并复用检查点。不要换路径后手改签名强行复用；更换源码、工具或工作目录时请换新输出目录从头开始。不要对已有续跑目录重跑准备命令，以免覆盖输入。
