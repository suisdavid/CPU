一条指令通常怎样流动
顺序是：

Fetcher 给出一组 PC
一次尝试取四条指令，四个 I-cache bank 各负责一个地址。

Predictor + BTB 提前猜方向与目标

Predictor 猜条件分支是否 taken。

BTB 给出 taken 后的目标地址。

如果组内某条分支预测 taken，该分支后面的指令先不放行，下一组从 BTB target 开始取。

I-cache 返回指令

命中：直接得到指令。

缺失：通过 AR 去外部 RAM 读，R 返回后补进 I-cache。

当前仍要求一组四个 bank 都准备好，才整组交给 Decoder。

Decoder 翻译指令
同时把 fetch 时保存的预测信息一起交给 Issuer。

Issuer 把指令放进 ROB 和执行单元

ROB 记录原始顺序。

RS 等待操作数。

某条年轻指令如果食材已经齐了，可以先于年老但未准备好的指令执行。

执行单元工作
ALU、乘法器、除法器、BRU、LSU 分别完成自己的工作。

CDB 广播结果

ROB 把对应条目标记为 ready。

等待这个结果的 RS 指令被唤醒。

Committer 按原顺序退休
即使年轻指令先执行完，也不能越过前面尚未完成的年老指令。每周期最多退休四条，但遇到 ready 缺口、store 或分支等边界会提前停止当前提交组。

Load 是怎样完成的
Load 命中
LSU 算出地址。

检查年老 store：

年老 store 地址/数据尚未确定：load 必须等待。

已经确定：可以直接转发相应字节。

查询 D-cache。

D-cache 命中后，将 Cache 数据与 store forwarding 字节合并。

LSU 通过 CDB 返回结果。

Load 缺失
分配一个 load slot，保存 ROB id、目的寄存器、访问宽度、地址和 forwarding 信息。

D-cache 发现 miss。

读请求进入响应 owner FIFO，记录“这是哪个 load slot 的请求”。

AR 发往外部 RAM。

R 按 AR 顺序返回，数据先放进对应 slot。

之后通过 replay 把数据写回 D-cache，继续使用原来的 LRU、替换和脏回写逻辑。

LSU 合并 forwarding 字节并广播结果。

因此最多可以有四个 load 在外面等数据，但 D-cache lookup/replay 仍然只有一个入口。

Store 是怎样完成的
LSU 计算 store 地址和数据，通过 CDB 更新 ROB。

store 到达 ROB 队首，说明它之前的指令都已退休。

如果 store buffer 有空间：

store 进入 committed FIFO。

Committer 立即退休它，不再等 D-cache。

后台从最老 buffer head 开始写 D-cache。

如果替换出脏行，先通过 AXI 完成 dirty writeback。

D-cache 操作全部完成后，才弹出 buffer head。

因为 store 已经退休，所以之后即使发生分支 flush，也不能清除这个 buffer 项。

为什么后台 store 要等 load_valid 清空
关键在于：load 拿到内存数据后，还会 replay 写回 D-cache。

假设内存里 A=10：

一个年轻 load 已经读到旧值 A=10，正在等 replay。

一个较老 store 已提交，要求写入 A=20。

如果先让 store 写 D-cache，笔记本变成 A=20。

随后 load replay 又把旧值 A=10 填回同一 Cache 行。

Cache 就错误地退回了 A=10。

即使这个 load 自己通过 forwarding 得到了正确的 20，之后的 load 仍可能从 Cache 读到错误的 10。

所以当前采用了最简单、最保守的安全规则：

先让所有在途 load 完成 replay，再让 committed store 写 D-cache。

这不是说所有 store 天生都必须等所有 load，而是当前 replay 方案为了避免旧数据覆盖新 store，选择的全局保护规则。地址完全不重叠的 load/store 本来可以并行，这是后续可优化的地方。

那 priority 注释为什么不矛盾？
那句：

ready instruction < read data < write data < Dcache write back
容易让人误以为它是一条覆盖全 CPU 的总顺序。实际上，优先级只解决“同一拍谁使用共享资源”，不能取代资格条件和程序顺序。

就像医院叫号：

你可以是 VIP，优先级很高。

但如果你的检查报告还没出来，护士仍不会叫你进诊室。

当前 store 就是这样：

如果还有 load_valid：
    store 没有写 D-cache 的资格
否则：
    store 才能参与 D-cache 优先级竞争
因此 store 优先级再高，也不能越过这个安全条件。

当前实际 D-cache 请求选择大致是：

已有 load 的 replay。

load_valid 全空时，committed store buffer head。

新的 LSU load。

所以当已有 load 在途时，第 2 项条件不成立，就会继续执行第 3 项，接收新的 LSU load。连续不断的新 load 可能让 store 等很久，最终使 buffer 满并反压退休。

这也是为什么我之前建议：

短期：store buffer 非空时暂停接收新的初次 load，让已有 load 排空。

长期：把 store 字节合并进 replay，或按地址判断 hazard，让不重叠的 load/store 并行。

此外，D-cache dirty writeback 优先级高，是为了尽快完成替换、释放 Cache；它和“已提交 store 是否现在可以写 D-cache”是两个不同问题。


**解释BTB实现原理
1. 每项 BTB 存什么？
当前有 64 项，每项保存：

数据	位数	小孩版含义
valid	1	这个信箱里有没有有效纸条
tag	24	姓名牌，确认纸条属于当前 PC
target	32	跳转目标地址
unconditional/type	1	是条件分支，还是一定跳转的 JAL
合计每项 58 位，64 项共 3,712 位，约 464 字节。

BTB 不保存：

条件分支方向历史。

PHT/LHT/Gshare 表。

完整指令。

返回地址栈。

JALR 的动态寄存器目标。

目的寄存器编号。

条件分支“是否 taken”仍由原来的 Predictor 决定。

2. 根据什么查询？
根据 指令 PC 查询，而不是根据指令内容查询。

因为 fetch 阶段可能还没拿到指令本身，但已经知道：

“我准备取地址为 0x100 的指令。”

这时就能同时查 BTB。

64 项 BTB 的地址拆分是：

31                     8 7      2 1    0
+-----------------------+--------+------+
|          tag          | index  | 对齐 |
+-----------------------+--------+------+
index = PC[7:2]：选择 64 个信箱之一。

tag = PC[31:8]：检查信箱里的记录是否属于当前 PC。

最低两位不参与，因为指令地址按 4 字节对齐。

判断命中的条件是：

entry.valid && entry.tag == PC[31:8]
如果只有 index 相同、tag 不同，说明是另一个 PC 占用了这个信箱，不能采用它的目标。

3. 一次查询返回什么？
fetch 每组最多四条指令，因此会并行查询四个 lane。

每个 lane 返回三项：

btb_hit
btb_target
btb_unconditional
同时，原 Predictor 还返回：

predicted_taken
方向预测元数据
CPU 最后按下面的规则决定是否采用 BTB：

指令类型	BTB 结果	方向预测	怎么做
条件分支	hit	taken	使用 BTB target
条件分支	hit	not-taken	不跳转，继续顺序取指
条件分支	miss	taken	等 Issuer 计算目标后重定向
条件分支	miss	not-taken	顺序取指
JAL	hit	不需要	总是使用 BTB target
JAL	miss	不需要	等 Issuer 重定向
JALR	不分配 BTB	不需要	仍由 Issuer 根据寄存器计算目标
所以：

BTB hit 不等于一定跳转。
对条件分支，还必须得到 Predictor 的 taken 结果。

4. 一组里有多条分支怎么办？
假设同一组四条指令里，lane 1 和 lane 3 都命中并要求跳转。

程序应该先执行 lane 1，因此使用 PriorityEncoder 选择编号最小的命中 lane，也就是最老的分支。

然后：

当前组只保留到该分支为止。

后面的 lane 不送进 Decoder。

fetch_next_pc 保存为该分支的 BTB target。

当前组交付后，下一组直接从 target 查询。

例如：

lane 0：ADD
lane 1：BEQ，预测 taken，目标 0x300
lane 2：SUB
lane 3：JAL，目标 0x800
处理结果是：

本组只交付：ADD、BEQ
下一组 PC：0x300
不会先执行 lane 2、lane 3，也不会采用 lane 3 的 0x800。

5. BTB 表什么时候写入？
当 I-cache 的指令最终返回、fetch 组交付时，CPU 查看真正的 opcode：

opcode=0x63：条件分支。

opcode=0x6f：JAL。

这两种指令的目标都可以直接从指令编码算出来：

条件分支：target = PC + B-immediate
JAL：     target = PC + J-immediate
于是写入：

valid        = 1
tag          = PC 对应的 tag
target       = 计算出的目标
unconditional = 是否为 JAL
不需要等分支退休，因为这些目标是指令编码中的静态目标。

即使这条指令后来被发现位于错误路径，写入的也只是推测结构。它不会改变寄存器、内存或 ROB；真正执行错误仍由现有 flush 修复。

6. 为什么 JALR 没有放进去？
JALR 的目标是：

target = register[rs1] + immediate
同一个 JALR PC 在不同时间可能跳到不同地址。

例如函数返回：

第一次 return → 地址 A
第二次 return → 地址 B
第三次 return → 地址 C
如果只给这个 PC 保存一个 BTB target，很容易猜错。

因此当前实现：

条件分支：BTB + 方向 Predictor。

JAL：BTB，静态目标。

JALR：保留 Issuer 后备路径。

要专门优化函数返回，下一步应该加 RAS（Return Address Stack，返回地址栈），而不是简单把 JALR 塞进当前 BTB。

7. 为什么 BTB 能提高 IPC？
没有 BTB 时，即使 Predictor 已经猜到“要跳转”，Fetcher 仍不知道目标：

Fetch：知道可能 taken，但不知道去哪
↓
继续取一些顺序指令
↓
Issuer：算出目标
↓
清空错误取指，重新从目标取
有了 BTB：

Fetch：Predictor 说 taken，BTB 同时给出目标
↓
当前组在分支处截断
↓
下一组直接从目标取
此外，预测元数据 bit31 会告诉 Issuer：

“这个目标已经在 fetch 用过了，不要再重定向一次。”

否则目标组刚到 Issuer，又会被同一分支清掉，BTB 的收益就被抵消了。

最后区分两个准确率
BTB 主要改善的是：

“知道要跳以后，能不能更早知道跳到哪里。”

原 Predictor 负责的是：

“这条条件分支到底会不会跳。”

所以实测中：

条件分支方向准确率：79.80% → 79.83%，基本没变。

官方六项 GEOMEAN：0.4162 → 0.4723。

这正说明 BTB 的收益来自更早获得目标、减少取指气泡，不是让条件分支方向预测突然变得更准。

