# 操作系统实验报告：Lab6 处理器调度

## 实验基本信息

| 项目 | 内容 |
|---|---|
| 实验名称 | Lab6 处理器调度 |
| 小组成员 | 2411102 程浩轩、2411112 徐子恩、2410935 胡家华 |
| 提交分支 | `lab6` |
| 源码目录 | `code/` |

### 小组分工

| 成员 | 负责内容 |
|---|---|
| 2411102 程浩轩（成员1） | 功能模块一：`alloc_proc`、`interrupt_handler`；Challenge 1：FIFO 调度算法及测试 |
| 2411112 徐子恩（成员2） | 功能模块二：Round Robin（RR）调度；Challenge 1：SJF 调度及测试 |
| 2410935 胡家华（成员3） | 功能模块三：Stride 调度；Challenge 1：调度算法对比与集成 |

## 一、实验目的

Lab6 在前序实验的进程管理、时钟中断和上下文切换基础上引入调度类框架，将进程入队、出队、选择和节拍处理统一为五个接口。本报告记录模块一、模块二 RR，以及 FIFO、SJF 扩展的实现与测试。

重点理解运行队列、进程状态和时间片之间的关系，利用 RR 的队尾入队、队首选择和时间片轮转机制实现公平调度，并区分模块测试与完整内核运行验证。

## 二、实验环境

| 项目 | 环境或说明 |
|---|---|
| 主机环境 | Windows、WSL Ubuntu |
| 目标架构 | RISC-V 64 位，Sv39 |
| 交叉编译工具链 | `riscv64-unknown-elf` 工具链 |
| 编译与运行 | Make、QEMU `virt`；Python 3 用于评分脚本 |
| 编辑与代码分析 | Codex |

## 三、实验整体逻辑分析

### 3.1 本章节的逻辑主线

创建进程时，`alloc_proc` 初始化运行队列指针、链表节点和时间片；`sched_init` 选择调度类并初始化运行队列，`wakeup_proc` 将需要唤醒的进程设为可运行并入队。RR 使用双向循环链表维护就绪进程，新进程加入队尾，每次选择队首。

时钟中断通过 `sched_class_proc_tick` 调用当前调度类的节拍接口。RR 扣减时间片，耗尽时设置 `need_resched`，再由公共调度流程完成重新排队和上下文切换；FIFO 不因时钟节拍主动请求抢占。

### 3.2 功能逐步实现与调用顺序

1. **调度初始化：**`kern_init → sched_init → default_sched_class.init → RR_init`。
2. **进程准备与唤醒：**`alloc_proc → 初始化调度字段`；`wakeup_proc → sched_class_enqueue → RR_enqueue`。
3. **时间片处理：**`trap → interrupt_handler → sched_class_proc_tick → RR_proc_tick`。
4. **进程选择与移除：**调度框架通过 `RR_pick_next` 选择队首，再通过 `RR_dequeue` 移出队列；时间片耗尽的可运行进程重新加入队尾。
5. **扩展算法：**FIFO 按入队顺序选择，SJF 按预计 CPU 运行时间选择；两者均采用非抢占式策略。

## 四、实验内容与实现

### 4.1 功能模块一：进程控制块初始化与时钟中断

**负责人：2411102 程浩轩**

#### 4.1.1 模块功能与设计思路

功能模块一初始化 PCB 中的调度字段，并在时钟中断到来时通知当前调度类，为运行队列和时间片管理提供入口。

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

模块一沿用前序实验的进程管理和中断入口，通过统一调度接口连接 RR、FIFO 和 SJF 等策略。

### 4.2 功能模块二：Round Robin（RR）时间片轮转调度

**负责人：2411112 徐子恩**

#### 4.2.1 模块功能与设计思路

RR 按先进先出顺序选择进程，每个进程最多连续使用一个时间片。时间片耗尽后设置重新调度标志，由公共框架将仍可运行的进程放回队尾。RR 实现位于 `code/kern/schedule/default_sched.c`。

#### 4.2.2 核心函数及职责

| 函数 | 职责 |
|---|---|
| `RR_init` | 初始化运行队列、进程数量和最大时间片，当前上限为5个节拍。 |
| `RR_enqueue` | 将进程插入队尾，维护队列归属与数量，补充无效或耗尽的时间片。 |
| `RR_dequeue` | 检查队列归属，删除并初始化节点，清除队列指针、减少数量。 |
| `RR_pick_next` | 返回队首进程；空队列返回 `NULL`，不执行出队。 |
| `RR_proc_tick` | 扣减剩余时间片，耗尽时设置 `need_resched`。 |
| `default_sched_class` | 以 `RR_scheduler` 为名称注册五个接口。 |

#### 4.2.3 核心实现代码

```c
static void
RR_init(struct run_queue *rq)
{
    list_init(&rq->run_list);
    rq->proc_num = 0;
    rq->max_time_slice = MAX_TIME_SLICE;
    rq->lab6_run_pool = NULL;
}

static void
RR_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(list_empty(&proc->run_link));
    assert(proc->rq == NULL);

    // Join the tail, keeping any valid remaining time slice.
    list_add_before(&rq->run_list, &proc->run_link);
    if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice)
    {
        proc->time_slice = rq->max_time_slice;
    }
    proc->rq = rq;
    rq->proc_num++;
}

static void
RR_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(!list_empty(&proc->run_link));
    assert(proc->rq == rq);
    assert(rq->proc_num > 0);

    list_del_init(&proc->run_link);
    proc->rq = NULL;
    rq->proc_num--;
}

static struct proc_struct *
RR_pick_next(struct run_queue *rq)
{
    if (list_empty(&rq->run_list))
    {
        return NULL;
    }
    return le2proc(list_next(&rq->run_list), run_link);
}

static void
RR_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    if (proc->time_slice > 0)
    {
        proc->time_slice--;
    }
    if (proc->time_slice <= 0)
    {
        proc->need_resched = 1;
    }
}

struct sched_class default_sched_class = {
    .name = "RR_scheduler",
    .init = RR_init,
    .enqueue = RR_enqueue,
    .dequeue = RR_dequeue,
    .pick_next = RR_pick_next,
    .proc_tick = RR_proc_tick,
};
```

#### 4.2.4 与其他模块的关系及注意事项

入队时保留有效的剩余时间片，避免进程每次重新入队都获得完整配额；出队时使用 `list_del_init`，保证节点可再次入队。`proc_num` 与链表同步维护，断言用于防止重复入队、错误归属和数量下溢。RR 不改变进程状态，也不直接执行上下文切换，相关操作由公共框架负责。

#### 4.2.5 提示词与算法分析

实现提示词：

```text
阅读 sched.h、proc.h、sched.c 和现有链表接口，仅在 default_sched.c 的
lab6 function2 标记处实现 RR_init、RR_enqueue、RR_dequeue、RR_pick_next、
RR_proc_tick，并注册名称为 RR_scheduler 的 default_sched_class。
入队采用队尾插入，保留有效剩余时间片，无效或耗尽时补充；出队同步维护
run_link、rq、proc_num；空队列返回 NULL；节拍耗尽时设置 need_resched。
使用断言检查重复入队和队列归属，保留队友代码与 Stride，通过编译和测试验证。
```

Lab5 的 `wakeup_proc` 只更新进程状态，由旧调度器遍历进程总表寻找可运行进程；Lab6 还会调用当前调度类的 `enqueue` 将进程加入运行队列。若只更新状态而不入队，新的调度器将找不到该进程。

RR 实现简单、进程轮流获得 CPU，适合交互式和分时系统。时间片过小会增加切换开销，过大则接近 FIFO、短进程响应变慢。支持优先级时，可在提示词中增加多级就绪队列、配额和防饥饿规则；支持多核还需增加每 CPU 队列、锁、迁移和负载均衡，当前单核实现没有这些机制。

### 4.3 扩展练习 Challenge 1：FIFO 先进先出调度算法

**负责人：2411102 程浩轩**

#### 4.3.1 模块功能与设计思路

FIFO（First In First Out）按照进程进入就绪队列的先后顺序选择执行对象。算法实现不需要建立优先级排序结构，只需要维护一个双向链表。队头表示最早等待的进程，队尾接收新进入的进程。

为避免影响其他成员负责的 RR 和 Stride，FIFO 被实现为独立调度类 `fifo_sched_class`，新增文件 `kern/schedule/fifo_sched.c`，沿用 `sched.h` 中已有的五个函数指针接口。`default_sched.c` 和 `default_sched_stride.c` 均未被覆盖；系统默认调度类仍由公共 `sched.c` 决定。

#### 4.3.2 核心函数及职责

| 函数 | 实现内容 |
|---|---|
| `fifo_init` | 初始化就绪队列头、进程数量及队列辅助字段 |
| `fifo_enqueue` | 检查进程并插入队尾，记录所属队列，更新队列数量 |
| `fifo_dequeue` | 删除指定进程，清除所属队列，更新队列数量 |
| `fifo_pick_next` | 空队列返回 `NULL`；否则返回队头进程 |
| `fifo_proc_tick` | 不因时钟节拍主动扣减时间片或触发抢占 |
| `fifo_sched_class` | 将以上函数绑定到统一调度类接口 |

#### 4.3.3 核心实现代码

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

#### 4.3.4 与其他模块的关系及注意事项

FIFO 仅新增独立调度策略，头文件 `kern/schedule/default_sched.h` 增加 `extern struct sched_class fifo_sched_class;`。工程 Makefile 已包含 `kern/schedule` 源码目录，因此新增的 `.c` 文件可以自动参与编译，不必修改构建规则。

系统默认使用 RR。FIFO 不因节拍抢占，进程退出、阻塞或主动让出 CPU 后，由公共调度流程选择下一个进程。

### 4.4 扩展练习 Challenge 1：SJF 短作业优先调度算法

**负责人：2411112 徐子恩**

#### 4.4.1 模块功能与设计思路

SJF（Shortest Job First）优先执行预计 CPU 运行时间最短的就绪进程。本实现采用非抢占式策略：短作业到达时先进入就绪队列，当前进程继续执行，直到退出、阻塞或主动让出 CPU。

在 PCB 末尾增加 `uint32_t sjf_burst`，由创建者在入队前指定预计运行节拍数；值为0时使用默认值5。`alloc_proc` 已通过 `memset` 清零整个 PCB，因此不需要改动模块一初始化代码。未指定估计值的进程具有相同默认长度，按 FIFO 顺序选择。

#### 4.4.2 核心函数及职责

| 函数 | 职责 |
|---|---|
| `sjf_init` | 初始化链表、进程数量和辅助字段。 |
| `sjf_enqueue` | 按 `sjf_burst` 升序插入，相同长度保持入队顺序；维护 `rq` 和 `proc_num`。 |
| `sjf_dequeue` | 检查归属与数量，移除并初始化节点，清除队列指针。 |
| `sjf_pick_next` | 返回队首最短作业，空队列返回 `NULL`。 |
| `sjf_proc_tick` | 不因时钟节拍扣减配额或主动请求抢占。 |
| `sjf_sched_class` | 以 `SJF_scheduler` 注册五个调度接口。 |

#### 4.4.3 核心实现代码

`kern/schedule/sjf_sched.c`：

```c
static void
sjf_init(struct run_queue *rq)
{
    list_init(&rq->run_list);
    rq->proc_num = 0;
    rq->max_time_slice = MAX_TIME_SLICE;
    rq->lab6_run_pool = NULL;
}

static void
sjf_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(list_empty(&proc->run_link));
    assert(proc->rq == NULL);

    if (proc->sjf_burst == 0)
    {
        proc->sjf_burst = rq->max_time_slice;
    }

    // Insert before the first longer job; equal bursts keep FIFO order.
    list_entry_t *le = list_next(&rq->run_list);
    while (le != &rq->run_list)
    {
        if (proc->sjf_burst < le2proc(le, run_link)->sjf_burst)
        {
            break;
        }
        le = list_next(le);
    }
    list_add_before(le, &proc->run_link);
    proc->rq = rq;
    proc->time_slice = 0;
    rq->proc_num++;
}

static void
sjf_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(!list_empty(&proc->run_link));
    assert(proc->rq == rq);
    assert(rq->proc_num > 0);

    list_del_init(&proc->run_link);
    proc->rq = NULL;
    rq->proc_num--;
}

static struct proc_struct *
sjf_pick_next(struct run_queue *rq)
{
    if (list_empty(&rq->run_list))
    {
        return NULL;
    }
    return le2proc(list_next(&rq->run_list), run_link);
}

static void
sjf_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    // Non-preemptive SJF runs until exit, blocking, or an explicit yield.
    (void)rq;
    (void)proc;
}

struct sched_class sjf_sched_class = {
    .name = "SJF_scheduler",
    .init = sjf_init,
    .enqueue = sjf_enqueue,
    .dequeue = sjf_dequeue,
    .pick_next = sjf_pick_next,
    .proc_tick = sjf_proc_tick,
};
```

#### 4.4.4 与其他模块的关系及注意事项

`default_sched.h` 声明 `sjf_sched_class`，`sched_init` 根据 `SCHED_SJF` 编译宏选择它，未定义该宏时仍使用 RR。切换算法后需重新构建：

```bash
make clean
make DEFS+=-DSCHED_SJF
```

链表有序插入为 O(n)，队首选择和出队为 O(1)。进程在队列中时不修改 `sjf_burst`；需要调整估计值时，先出队再重新入队。SJF 适合运行时间可预测的批处理任务，能降低短作业等待时间；持续到达的短作业可能使长作业饥饿，实际效果也依赖运行时间估计的准确性。

## 五、测试与验证

### 5.1 功能模块一编译与时钟接口检查

**测试目的：**检查进程管理与中断处理源文件的编译，以及时钟事件和调度节拍接口的引用。

**测试方法：**在 `code/` 目录执行：

```bash
make -B obj/kern/process/proc.o obj/kern/trap/trap.o
riscv64-unknown-elf-nm -u obj/kern/trap/trap.o | grep -E 'clock_set_next_event|sched_class_proc_tick'
```

**测试截图：**

![模块一源文件编译与时钟接口检查](image/01_module1_compile_timer_interfaces.png)

**结果分析：**截图中的两条 `+ cc` 输出表明 `proc.c` 和 `trap.c` 编译成功。`trap.o` 引用了 `clock_set_next_event` 和 `sched_class_proc_tick`，分别用于设置下一次时钟事件和分发调度节拍。`U` 表示外部符号引用，链接时由其他目标文件提供定义。

### 5.2 RR 编译与导出符号检查

**测试目的：**检查 RR 调度模块能否编译，并正确导出调度类。

**测试方法：**在 `code/` 目录执行：

```bash
make -B obj/kern/schedule/default_sched.o
riscv64-unknown-elf-nm -g obj/kern/schedule/default_sched.o
```

**测试截图：**

![RR 模块编译与调度类符号检查](image/02_rr_compile_symbols.png)

**结果分析：**输出中的 `+ cc kern/schedule/default_sched.c` 表明 RR 源文件编译成功；`D default_sched_class` 表明目标文件已定义并导出调度类变量。`U __panic` 是断言使用的外部函数引用，由内核链接时提供。

### 5.3 SJF 编译与导出符号检查

**测试目的：**检查 SJF 调度模块能否编译，并正确导出调度类。

**测试方法：**在 `code/` 目录执行：

```bash
make -B obj/kern/schedule/sjf_sched.o
riscv64-unknown-elf-nm -g obj/kern/schedule/sjf_sched.o
```

**测试截图：**

![SJF 模块编译与调度类符号检查](image/03_sjf_compile_symbols.png)

**结果分析：**输出中的 `+ cc kern/schedule/sjf_sched.c` 表明 SJF 源文件编译成功；`D sjf_sched_class` 表明调度类变量已导出，可由调度框架引用。符号地址为0是可重定位目标文件的正常现象。

### 5.4 FIFO 编译与导出符号检查

**测试目的：**检查 FIFO 源文件的编译和调度类变量导出。

**测试方法：**在 `code/` 目录执行：

```bash
make -B obj/kern/schedule/fifo_sched.o
riscv64-unknown-elf-nm -g obj/kern/schedule/fifo_sched.o
```

**测试截图：**

![FIFO 模块编译与调度类符号检查](image/04_fifo_compile_symbols.png)

**结果分析：**截图显示 `fifo_sched.c` 编译成功，`D fifo_sched_class` 表明调度类变量已定义并导出；`U __panic` 是断言使用的外部函数引用。

### 5.5 测试结果汇总

| 测试项目 | 记录结果 | 结论范围 |
|---|---|---|
| 模块一编译与接口检查 | 两个源文件编译成功，时钟接口引用正常 | 进程管理与中断处理的编译及接口连接正常 |
| RR 编译与符号检查 | 编译成功，导出 `default_sched_class` | RR 目标文件生成及调度类导出正常 |
| SJF 编译与符号检查 | 编译成功，导出 `sjf_sched_class` | SJF 目标文件生成及调度类导出正常 |
| FIFO 编译与符号检查 | 编译成功，导出 `fifo_sched_class` | FIFO 目标文件生成及调度类导出正常 |

## 六、实验总结与收获

### 6.1 对操作系统的理解

进程调度由 PCB、运行队列、时钟中断和上下文切换共同完成。模块一准备调度字段并传递节拍，RR 负责队列顺序和时间片管理，公共框架负责切换执行对象。RR 通过有限时间片改善响应与公平性；SJF 根据预计运行时间优先执行短作业，降低平均等待时间。非抢占策略与时间片轮转分别适用于不同的任务场景。

### 6.2 AI 协作开发的经验

本次使用 Codex 阅读调度框架并实现 RR、SJF，通过编译和符号检查确认调度类能够生成目标文件并向框架导出。代码阅读与实现过程加深了对队列组织、时间片和预计运行时间的理解。
