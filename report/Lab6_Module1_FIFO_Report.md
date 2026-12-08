# 操作系统实验报告：Lab6 处理器调度

## 实验基本信息

| 项目 | 内容 |
|---|---|
| 实验名称 | Lab6 处理器调度 |
| 报告范围 | 功能模块一、Challenge 1 中的 FIFO 调度算法 |
| 负责人 | 成员1（姓名、学号自行填写） |
| 实验工程 | `~/lab6-work/lab6_new` |
| 源码目录 | `kern/process/`、`kern/trap/`、`kern/schedule/` |
| 提交分支 | 待小组统一确定 |

### 小组分工

| 成员 | 负责内容 |
|---|---|
| 成员1（本人） | 功能模块一：`alloc_proc`、`interrupt_handler`；Challenge 1：FIFO 调度算法及测试 |
| 成员2 | 功能模块二：Round Robin（RR）调度；Challenge 1：SJF 调度 |
| 成员3 | 功能模块三：Stride 调度；Challenge 1：调度算法对比与集成 |

## 一、实验目的

Lab6 在前序实验的进程管理、时钟中断和上下文切换基础上引入调度类框架，将选择下一个进程、进程入队与出队、时钟节拍处理等操作组织成统一接口，使不同调度策略可以在同一运行队列框架上实现。本人的任务是完成进程控制块中的调度字段初始化、把时钟中断交给当前调度类处理，并尝试实现一种独立的 FIFO 调度策略。

本次重点理解 PCB 的调度字段与运行队列之间的联系，以及 FIFO 为什么可以仅依靠双向链表完成先来先服务的进程选择。同时区分源文件编译成功、接口符号正确和完整内核运行通过三种不同的验证层次。

## 二、实验环境

| 项目 | 环境或说明 |
|---|---|
| 主机环境 | Windows、WSL Ubuntu，使用独立 Ubuntu 终端操作 |
| 目标架构 | RISC-V 64 位 |
| 交叉编译工具链 | `riscv64-unknown-elf` 工具链 |
| 构建工具 | Make、Python 3（用于自动写入与检查代码） |
| 模拟运行工具 | QEMU（本次 FIFO 尚未取得成功运行记录） |
| 实验代码 |  `lab6.zip`|


## 三、实验整体逻辑分析

### 3.1 本章节的逻辑主线

**1. Lab6 为什么要给 PCB 增加调度字段？**

进程是否能被调度，不仅取决于 `state`，还需要知道它是否已经进入就绪队列、剩余多少时间片，以及调度算法使用的附加信息。因此 `proc_struct` 增加了 `rq`、`run_link`、`time_slice`、`lab6_run_pool`、`lab6_stride` 和 `lab6_priority`。创建进程时必须为这些字段设置明确的初始状态，防止队列关系或调度数据出现未定义值。

**2. 时钟中断与调度器是怎样关联的？**

CPU 产生时钟中断后，Trap 分发路径调用 `interrupt_handler`；处理程序设置下一次时钟事件、累加系统时钟节拍，再调用 `sched_class_proc_tick(current)`。该函数根据当前选用的调度类，将节拍转交给相应的 `proc_tick`。这样中断处理不用直接包含 RR、Stride 或 FIFO 的具体规则。

**3. FIFO 的进程选择顺序如何保证？**

FIFO 将新到达的进程插入运行队列尾部，选择时始终读取队头。若依次有 P1、P2、P3 入队，则第一次选择 P1；P1 离队后选择 P2，再之后才是 P3。顺序由链表位置决定，不需要按照 PID 或优先级排序。

**4. FIFO 与 RR 的时钟处理有什么区别？**

RR 按时间片决定当前进程是否应该让出 CPU；本次 FIFO 实现属于非抢占式先来先服务，`fifo_proc_tick` 不扣减时间片，也不主动设置 `need_resched`。进程结束、阻塞或主动让出 CPU 时，仍需要公共调度框架继续处理调度。本次仅完成策略接口，未验证完整运行时的所有切换行为。

### 3.2 功能实现与调用顺序

1. **进程创建时：** `alloc_proc → kmalloc → memset → 初始化基本 PCB 字段 → 初始化调度字段`。
2. **时钟中断时：** `trap → trap_dispatch → interrupt_handler → clock_set_next_event → ticks++ → sched_class_proc_tick`。
3. **FIFO 入队时：** `fifo_enqueue → list_add_before(&rq->run_list, &proc->run_link)`，将进程加入队尾。
4. **FIFO 选进程时：** `fifo_pick_next → list_next(&rq->run_list) → le2proc`，取队首进程。
5. **FIFO 出队时：** `fifo_dequeue → list_del → 更新 rq 和 proc_num`。
6. **FIFO 时钟节拍：** `fifo_proc_tick` 保留统一接口，不因时钟节拍主动抢占。

以上是代码中的设计与调用关系；完整的 `schedule → proc_run` 切换链路需要前序进程管理代码和其他调度器集成后才能实际运行验证。

## 四、实验内容与实现

### 4.1 功能模块一：进程控制块初始化与时钟中断

**负责人：成员1（本人）**

#### 4.1.1 模块功能与设计思路

功能模块一负责为 Lab6 调度机制准备进程状态，并在时钟中断到来时通知调度器。实现上尽量沿用已有 PCB 和 Trap 结构，只补充老师预留的两个函数，不修改调度算法文件。

`alloc_proc` 中使用 `kmalloc` 分配 PCB，再通过 `memset` 清零，初始化已有进程管理字段以及 Lab6 新增字段。`interrupt_handler` 根据 `scause` 的低位原因编号识别 Supervisor Timer Interrupt，并调用统一节拍处理接口，而不是在中断处理中直接实现某一种调度算法。

#### 4.1.2 核心函数及职责

| 函数或字段 | 职责 |
|---|---|
| `alloc_proc` | 分配并初始化进程控制块，包括调度相关字段 |
| `rq` | 记录进程当前所属的运行队列，未入队时为 `NULL` |
| `run_link` | FIFO、RR 等链表运行队列使用的节点 |
| `time_slice` | 当前进程的时间片字段，创建时先置 0 |
| `lab6_run_pool` | Stride 调度使用的斜堆节点，创建时初始化为空 |
| `lab6_stride`、`lab6_priority` | Stride 累计步长和优先级，初始化为 0 和 1 |
| `interrupt_handler` | 设置下一次时钟事件、累计节拍并调用调度器统一接口 |
| `sched_class_proc_tick` | 根据当前调度类，将时钟节拍转交给调度算法 |

#### 4.1.3 核心实现代码

`kern/process/proc.c` 中的调度字段初始化代码为：

```c
proc->rq = NULL;
list_init(&(proc->run_link));
proc->time_slice = 0;

skew_heap_init(&(proc->lab6_run_pool));
proc->lab6_stride = 0;
proc->lab6_priority = 1;
```

这部分在 `kmalloc` 分配并清零 PCB、设置 `PROC_UNINIT`、PID 占位值、启动页目录及基础链表后执行。`rq = NULL` 表示进程尚未属于任何运行队列；`list_init` 为链表节点建立初始结构；Stride 的优先级设置为 1，避免后续使用优先级进行除法计算时出现零除数。此前还将进程名称的结尾字符修正为 `proc->name[0] = '\0';`。

`kern/trap/trap.c` 中的时钟中断主要实现为：

```c
uintptr_t irq = tf->cause &
    (~((uintptr_t)1 << (sizeof(uintptr_t) * 8 - 1)));

switch (irq) {
case IRQ_S_TIMER:
    clock_set_next_event();
    ticks++;
    if (ticks % TICK_NUM == 0) {
        print_ticks();
    }
    if (current != NULL) {
        sched_class_proc_tick(current);
    }
    break;
default:
    cprintf("unexpected interrupt: cause=%lx\n", tf->cause);
    break;
}
```

`tf->cause` 的最高位表示中断，清除后即可取得中断原因编号。当前代码中的 `IRQ_S_TIMER` 定义为 5，`TICK_NUM` 为 100。发生时钟中断时先设置下一次事件，再增加 `ticks`，必要时打印时钟信息，最后通知当前调度类。这样后续切换调度算法时不需要反复改动 Trap 处理函数。

#### 4.1.4 与其他模块的关系及注意事项

`alloc_proc` 只负责准备进程的数据，不负责将进程调度起来。入队、出队和实际上下文切换由公共进程管理和调度框架完成。`interrupt_handler` 调用的是统一接口，具体是否扣减时间片由 RR、Stride 或其他调度类决定。

老师提供的 Lab6 初始工程还预留了 Lab2～Lab5 的部分代码空缺。为检查模块一编译情况，曾恢复必要的前序内存管理和系统调用代码；这些是集成依赖，不计入本次个人负责的功能模块成果。

### 4.2 扩展练习 Challenge 1：FIFO 先进先出调度算法

**负责人：成员1**

#### 4.2.1 算法原理与设计思路

FIFO（First In First Out）按照进程进入就绪队列的先后顺序选择执行对象。算法实现不需要建立优先级排序结构，只需要维护一个双向链表。队头表示最早等待的进程，队尾接收新进入的进程。

为避免影响其他成员负责的 RR 和 Stride，FIFO 被实现为独立调度类 `fifo_sched_class`，新增文件 `kern/schedule/fifo_sched.c`，沿用 `sched.h` 中已有的五个函数指针接口。`default_sched.c` 和 `default_sched_stride.c` 均未被覆盖；系统默认调度类仍由公共 `sched.c` 决定。

#### 4.2.2 核心函数及职责

| 函数 | 实现内容 |
|---|---|
| `fifo_init` | 初始化就绪队列头、进程数量及队列辅助字段 |
| `fifo_enqueue` | 检查进程并插入队尾，记录所属队列，更新队列数量 |
| `fifo_dequeue` | 删除指定进程，清除所属队列，更新队列数量 |
| `fifo_pick_next` | 空队列返回 `NULL`；否则返回队头进程 |
| `fifo_proc_tick` | 不因时钟节拍主动扣减时间片或触发抢占 |
| `fifo_sched_class` | 将以上函数绑定到统一调度类接口 |

#### 4.2.3 核心实现代码

**入队：**

```c
static void fifo_enqueue(struct run_queue *rq,
                         struct proc_struct *proc)
{
    assert(proc != NULL);
    assert(proc->rq == NULL);
    list_add_before(&rq->run_list, &proc->run_link);
    proc->rq = rq;
    proc->time_slice = 0;
    rq->proc_num++;
}
```

`run_list` 是链表头，`list_add_before` 将新进程插在头节点之前，也就是逻辑队尾，因此保持到达顺序。入队后更新进程所属队列和队列计数。

**出队：**

```c
static void fifo_dequeue(struct run_queue *rq,
                         struct proc_struct *proc)
{
    assert(proc != NULL);
    if (proc->rq == rq) {
        list_del(&proc->run_link);
        proc->rq = NULL;
        proc->time_slice = 0;
        assert(rq->proc_num > 0);
        rq->proc_num--;
    }
}
```

删除操作只针对属于当前队列的进程，避免修改其他队列。进程被移除后，维护队列指针和进程数量。完整调度路径若在进程重新入队时改变其入队时刻，队列位置会随新的入队顺序更新；本次实现不额外保存历史首次到达时间。

**选择下一个进程：**

```c
static struct proc_struct *fifo_pick_next(struct run_queue *rq)
{
    if (list_empty(&rq->run_list)) {
        return NULL;
    }
    list_entry_t *le = list_next(&rq->run_list);
    return le2proc(le, run_link);
}
```

当就绪队列不为空时，`list_next` 获得队头的第一个节点，`le2proc` 再转换成 PCB。该函数只返回候选进程，不负责进程切换。

**时钟节拍和调度类注册：**

```c
static void fifo_proc_tick(struct run_queue *rq,
                           struct proc_struct *proc)
{
    (void)rq;
    (void)proc;
}

struct sched_class fifo_sched_class = {
    .name = "FIFO_scheduler",
    .init = fifo_init,
    .enqueue = fifo_enqueue,
    .dequeue = fifo_dequeue,
    .pick_next = fifo_pick_next,
    .proc_tick = fifo_proc_tick,
};
```

本实验采取非抢占式 FIFO，因此时钟节拍处理不主动改变当前进程的调度标志。五个接口注册到全局调度类变量后，公共代码可以通过统一接口调用 FIFO 的操作。

#### 4.2.4 与其他模块的关系及注意事项

FIFO 仅新增独立调度策略，头文件 `kern/schedule/default_sched.h` 增加 `extern struct sched_class fifo_sched_class;`。工程 Makefile 已包含 `kern/schedule` 源码目录，因此新增的 `.c` 文件可以自动参与编译，不必修改构建规则。

当前 `sched.c` 仍使用 `default_sched_class` 作为默认调度器，没有切换到 FIFO。由于完整工程还缺少前序进程初始化代码，并且 RR 调度类尚未实现，现有证据仅支持 FIFO 的静态编译和接口检查，**不能声称 FIFO 已经完成真正的多进程运行调度测试**。另外，FIFO 非抢占式策略需要公共调度路径在进程退出、阻塞或主动让出 CPU 时正确处理切换，否则单独的调度类代码不足以形成完整运行流程。

## 五、测试与验证


### 5.1 功能模块一源文件编译检查

**测试目的：**确认 `alloc_proc` 与 `interrupt_handler` 的代码能够通过编译。

**测试方法：**在 `~/lab6-work/lab6_new` 运行：

```bash
make clean
make -j2
```

**已有结果：**编译日志中出现 `+ cc kern/trap/trap.c`、`+ cc kern/process/proc.c`，没有这两个文件的编译错误。由于最终链接未完成，这一结果只能说明源文件编译通过，并不代表模块一已经通过运行验收。

### 5.2 FIFO 编译与导出符号检查

**测试目的：**确认新增调度类能够参与构建，并向其他模块导出 `fifo_sched_class`。

**测试方法：**

```bash
make -j2
ls -lh obj/kern/schedule/fifo_sched.o
riscv64-unknown-elf-nm -g obj/kern/schedule/fifo_sched.o | grep sched_class
```

**已有输出：**

```text
+ cc kern/schedule/fifo_sched.c
-rw-r--r-- 1 student student 34K ... obj/kern/schedule/fifo_sched.o
0000000000000000 D fifo_sched_class
```

**结果分析：**`fifo_sched.o` 已生成，且全局数据符号 `fifo_sched_class` 已导出，说明该调度类可以在链接时被其他目标文件引用。目标文件符号地址显示为 0 是可重定位目标文件的正常现象，不代表注册失败。

### 5.3 FIFO 独立测试设计

**测试目的：**验证队列初始化、先进先出顺序、出队、空队列以及非抢占式时钟处理。

**测试方法：**在 `kern/process/tools/test_lab6.c` 中新增 `test_lab6_fifo_scheduler`，创建三个模拟进程，依次入队；检查最先入队的进程首先被选择，出队后队首按顺序变化；最后检查空队列返回 `NULL`，以及调用 `proc_tick` 不会将 `need_resched` 改为 1。

**覆盖内容：**

| 测试步骤 | 预期行为 | 当前证据 |
|---|---|---|
| 初始化 FIFO 队列 | 队列为空，进程数量为 0 | 测试代码已编写 |
| P1、P2、P3 依次入队 | 队列数量为 3 | 测试代码已编写 |
| 第一次 `pick_next` | 选择 P1 | 测试代码已编写 |
| 删除 P1 | 下一次选择 P2 | 测试代码已编写 |
| 删除 P3、P2 | 数量递减，最后队列为空 | 测试代码已编写 |
| 空队列 `pick_next` | 返回 `NULL` | 测试代码已编写 |
| 调用 `proc_tick` | 不主动设置重新调度标志 | 测试代码已编写 |

已在 `test_lab6.h` 增加测试声明，并在本地 `inject.py` 的测试注入调用中加入 FIFO 测试。**这些修改说明测试已准备好，并不表示断言已在 QEMU 中执行通过。** 测试注入脚本属于本地验证配置，小组最终提交时需要与老师规定的评分脚本要求核对，避免改动原评分行为。

### 5.4 当前阻塞及结果分析

内核最后执行 `ld bin/kernel` 时仍报告：

```text
undefined reference to `proc_init'
undefined reference to `cpu_idle'
undefined reference to `default_pmm_manager'
undefined reference to `default_sched_class'
```

其中前两个属于此前缺失的进程管理代码，第三个属于前序内存管理器注册，第四个属于其他成员负责的 RR 调度器。缺少这些符号会导致内核无法链接，所以目前不能运行完整的 FIFO 调度测试。

`kern/mm/kmalloc.c` 曾出现 `kva2page` 参数类型告警，`user/testbss.c` 曾出现数组越界告警；本阶段没有证据表明这些告警导致 FIFO 源文件编译失败，因此未将其写成 FIFO 代码的错误。

### 5.5 测试结果汇总

| 测试项目 | 记录结果 | 结论范围 |
|---|---|---|
| `alloc_proc` 编译 | 通过 | 模块一源文件编译正常 |
| `interrupt_handler` 编译 | 通过 | 时钟中断代码源文件编译正常 |
| `fifo_sched.c` 编译 | 通过 | FIFO 目标文件成功生成 |
| `fifo_sched_class` 符号 | 查到全局符号 `D fifo_sched_class` | 声明和导出正确 |
| FIFO 测试代码 | 已编写 | 尚无实际执行 PASS 记录 |
| 完整内核链接 | 未通过 | 受前序代码及其他调度模块缺失影响 |
| FIFO QEMU 调度测试 | 未进行成功验收 | 不记录为通过 |

**测试截图：**

## 六、实验总结与收获

### 6.1 对进程调度机制的理解

这次实验认识到，调度器并不是一个独立的选进程函数，而是和进程状态、运行队列、时钟中断以及上下文切换共同组成一个流程。`alloc_proc` 中的调度字段初始化虽然代码不多，但它决定了一个新进程能否被正确加入运行队列；而 `interrupt_handler` 只负责传递时钟事件，不应该把具体调度策略直接写进 Trap 处理中。

在 FIFO 的实现过程中，主要使用已有的双向链表接口完成队尾入队、队头选取和指定进程出队。与 RR 相比，FIFO 的逻辑更直接，但也存在明显的不足：如果队头进程长时间占用 CPU，后面的进程就要持续等待，响应时间和交互性可能受到影响。因此 FIFO 更适合作为理解调度框架和比较不同调度算法的基础实现。

### 6.2 代码集成与排查问题的体会

本次老师提供的 Lab6 工程保留了多个前序实验的空缺。实际编译时，最初在 `default_pmm.c` 和 `syscall.c` 出现编译错误；恢复相应的前序代码后，错误转为链接阶段的未定义符号。对照 Lab5 源码逐项检查，比直接把 Lab5 文件整体覆盖到 Lab6 更安全，因为 Lab6 已经增加了新的 PCB 调度字段和调度器结构。

这一过程也让我区分了编译和链接：`fifo_sched.c` 能编译成功，只能说明该文件本身没有触发编译错误；`nm` 能找到符号，说明调度类正确导出；但要证明 FIFO 调度确实能运行，还必须等待公共代码完整链接，并执行实际测试。报告中因此保留了尚未完成的验证项。



