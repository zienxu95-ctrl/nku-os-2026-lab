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

Lab6 在前序实验的进程管理、时钟中断和上下文切换基础上引入调度类框架，将进程入队、出队、选择和节拍处理统一为五个接口。本报告记录模块一、模块二 RR、模块三 Stride，以及 FIFO、SJF 扩展和调度算法对比。

重点理解运行队列、进程状态和时间片之间的关系。RR 用队尾入队和有限时间片轮转；Stride 用斜堆按累计步长分配 CPU，使占用时间与优先级成正比；FIFO 与 SJF 作为 Challenge 1 的对照算法。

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
5. **Stride：**`sched_init` 默认选择 `stride_sched_class`。就绪进程放在斜堆中，每次选出当前 stride 最小的进程，并把它的 stride 加上 `BIG_STRIDE / priority`。
6. **扩展算法：**FIFO 按入队顺序选择，SJF 按预计 CPU 运行时间选择；两者均采用非抢占式策略。可用 `SCHED_RR`、`SCHED_FIFO`、`SCHED_SJF` 切换。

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

模块一沿用前序实验的进程管理和中断入口，通过统一调度接口连接 RR、Stride、FIFO 和 SJF 等策略。

#### 4.1.5 任务三：理解调度器框架（指导书理解题）

**题目 1：调度类结构体分析。** 解释 `struct sched_class` 中每个函数指针的作用和调用时机，并分析为什么需要使用函数指针组织这些调度接口，而不是直接实现固定的调度函数。

| 函数指针 | 作用 | 调用时机 |
|---|---|---|
| `init` | 初始化运行队列 | `sched_init` 一次 |
| `enqueue` | 把可运行进程放入就绪结构 | `wakeup_proc`、`schedule` 把仍可运行的 current 重新入队 |
| `dequeue` | 把选中的进程从就绪结构取出 | `schedule` 在 `pick_next` 之后 |
| `pick_next` | 按策略选出下一个进程 | `schedule` |
| `proc_tick` | 处理一个时钟节拍 | 时钟中断里的 `sched_class_proc_tick` |

使用函数指针是为了把“何时调度”和“选谁运行”分开。框架只保存一个 `sched_class *`，RR、Stride、FIFO、SJF 各自提供同一套五个函数。若把算法写死在 `schedule` 里，每加一种算法都要改公共路径。

**题目 2：运行队列结构体分析。** 比较 lab5 和 lab6 中 `struct run_queue` 的差异，说明为什么 lab6 需要同时支持链表和斜堆。

Lab5 的调度还没有独立的 `run_queue` 策略对象，可运行进程主要挂在进程总表上，由 `schedule` 顺序扫描。Lab6 的 `run_queue` 增加了 `run_list`、`proc_num`、`max_time_slice` 和 `lab6_run_pool`。链表供 FIFO、RR、SJF 按入队或突发长度组织；斜堆供 Stride 按 stride 取最小元。同一套 `struct run_queue` 让 `sched_init` 不必为每种算法准备不同类型的队列对象。

**题目 3：调度器框架函数分析。** 分析 `sched_init`、`wakeup_proc` 和 `schedule` 在 lab6 中的变化，说明如何与具体算法解耦。

- `sched_init`：选出当前 `sched_class`，设置 `max_time_slice`，调用 `init`。
- `wakeup_proc`：Lab5 只把状态改为 `PROC_RUNNABLE`；Lab6 还会 `enqueue`，否则新调度器的就绪结构里没有该进程。
- `schedule`：清 `need_resched`，可运行则 `enqueue`，再 `pick_next`、`dequeue`，空则 `idleproc`，需要时 `proc_run`。它不出现 `run_list` 或斜堆操作。

**题目 4：调度类初始化流程。** 从内核启动到调度器初始化完成：

```text
kern_init → sched_init → 选择 stride_sched_class（或宏指定的类）
         → rq = &__rq → sched_class->init(rq)
         → 打印 sched class: ...
         → proc_init 创建 idleproc/initproc
         → clock_init → cpu_idle → schedule
```

`default_sched_class` 在 `default_sched.c` 中定义，名字为 `RR_scheduler`。未定义 `SCHED_RR` 时默认关联的是 `stride_sched_class`；定义该宏后 `sched_init` 把指针改回 `default_sched_class`。

**题目 5：进程调度流程。** `need_resched` 表示当前进程应当让出 CPU。时钟中断中 `proc_tick` 可能把它置 1；`trap` 返回前若该标志为 1 则调用 `schedule`。

```mermaid
flowchart TD
    A[时钟中断 IRQ_S_TIMER] --> B[clock_set_next_event]
    B --> C[sched_class_proc_tick]
    C --> D{time_slice 是否耗尽}
    D -->|否| E[返回当前进程]
    D -->|是| F[need_resched = 1]
    F --> G[trap 返回路径发现 need_resched]
    G --> H[schedule]
    H --> I{current 仍 RUNNABLE?}
    I -->|是| J[enqueue]
    I -->|否| K[不入队]
    J --> L[pick_next]
    K --> L
    L --> M{选中进程?}
    M -->|是| N[dequeue]
    M -->|否| O[idleproc]
    N --> P[proc_run 若 next != current]
    O --> P
```

**题目 6：调度算法切换机制。** 新增算法时需要：实现五个接口并导出 `struct sched_class`；在 `default_sched.h` 声明；在 `sched_init` 增加选择（当前用 `SCHED_RR` / `SCHED_FIFO` / `SCHED_SJF` 宏，默认 Stride）。不必改 `wakeup_proc`、`schedule` 和时钟中断。这就是函数指针带来的可替换性。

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

**完整 prompt** 见 `report/prompt.md` 任务 2。实现时使用的要点是：

```text
阅读 sched.h、proc.h、sched.c 和现有链表接口，仅在 default_sched.c 的
lab6 function2 标记处实现 RR_init、RR_enqueue、RR_dequeue、RR_pick_next、
RR_proc_tick，并注册名称为 RR_scheduler 的 default_sched_class。
入队采用队尾插入，保留有效剩余时间片，无效或耗尽时补充；出队同步维护
run_link、rq、proc_num；空队列返回 NULL；节拍耗尽时设置 need_resched。
使用断言检查重复入队和队列归属，保留队友代码与 Stride，通过编译和测试验证。
```

**Lab5 与 Lab6 均存在但实现不同的函数：`wakeup_proc`。** Lab5 只把状态改为 `PROC_RUNNABLE`，由 `schedule` 扫描进程总表。Lab6 在改状态后还要 `enqueue`。若不改，进程是可运行的，但 RR 的 `run_list` 里没有它，会一直选不到。`schedule` 本身也从“扫链表”改成了调用调度类接口。

**接口与边界：** `RR_enqueue` 用 `list_add_before` 插入队尾；已有剩余时间片且不超过 `max_time_slice` 时保留，否则补满。`RR_dequeue` 用 `list_del_init`，允许再次入队。空队列时 `RR_pick_next` 返回 `NULL`。重复入队、`rq` 不匹配、`proc_num` 下溢用断言拦住。`idleproc` 不进入运行队列，由 `sched_class_enqueue` 过滤。时间片减到 0 时只置 `need_resched`，不在 `proc_tick` 里切换。

**`make grade` 与 QEMU：** 评分脚本会注入 `[Test RR Scheduler] PASS`，并运行 `priority`。用 `DEFS+=-DSCHED_RR` 编译后，QEMU 中多个可运行用户进程会按时间片交替；时间片为 5 个时钟节拍。相关编译符号、`priority` 运行和 `make grade` 截图见第五章。

**优缺点与时间片：** RR 实现简单、响应较好，适合分时。时间片过小，时钟中断和上下文切换变密，有效计算下降；过大则接近 FIFO，短进程等待变长。

**拓展：带优先级的 RR 与多核。** 若要生成带优先级的 RR，提示词应要求：多个就绪队列或按优先级排序的插入；高优先级先选；用满时间片可降级；等待过久要提升，防止饥饿。当前实现不支持多核：只有一个全局 `rq` 和一份 `current`。多核提示词还需要每 CPU 运行队列、队列锁、进程迁移和负载均衡，以及 `need_resched` 的核间中断。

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

### 4.5 功能模块三：Stride Scheduling

**负责人：2410935 胡家华**

**题目：**在 `kern/schedule/default_sched_stride.c` 实现完整的 Stride 调度模块，定义 `stride_sched_class`，并在 `sched_init()` 中切换为当前调度类。结合 `priority.c` 观察不同优先级进程获得的 CPU 时间是否大致符合优先级比例。

#### 4.5.1 机制

每个可运行进程维护无符号累计值 `lab6_stride`。优先级 `lab6_priority` 越大，每次被选中后增加的步长 `BIG_STRIDE / priority` 越小，因此同样时间内会被选中更多次。斜堆 `rq->lab6_run_pool` 按 stride 组织就绪进程，堆顶始终是当前 stride 最小的进程。

比较两个 stride 时使用

```c
(int32_t)(p->lab6_stride - q->lab6_stride)
```

这样在无符号 32 位加法溢出后，只要两次 stride 的差值小于 `2^31`，顺序仍然正确。`BIG_STRIDE` 取 `0x7FFFFFFF`，保证单次步长落在该范围内。

优先级为 0 时按 1 处理，避免除零；若 `BIG_STRIDE / priority` 结果为 0，步长改为 1，避免 stride 停滞。

#### 4.5.2 接口

| 函数 | 职责 |
|---|---|
| `proc_stride_comp_f` | 斜堆比较函数：stride 较小的进程优先 |
| `stride_init` | 清空斜堆、进程计数，记录最大时间片 |
| `stride_enqueue` | 插入斜堆，补齐时间片，绑定 `rq` |
| `stride_dequeue` | 从斜堆移除，清除 `rq` 指针 |
| `stride_pick_next` | 返回堆顶进程，并把它的 stride 加上步长 |
| `stride_proc_tick` | 与 RR 相同：消耗时间片，耗尽时置 `need_resched` |

`pick_next` 不把进程移出斜堆。`schedule()` 在选中之后调用 `dequeue`；进程时间片用完再次入队时，斜堆按更新后的 stride 重新排序。

#### 4.5.3 与框架的衔接

`sched_init` 的默认调度类改为 `stride_sched_class`。为方便对比测试，仍可用编译宏切换：

```text
默认（无宏）     stride_sched_class
DEFS+=-DSCHED_RR    default_sched_class
DEFS+=-DSCHED_FIFO   fifo_sched_class
DEFS+=-DSCHED_SJF    sjf_sched_class
```

切换算法后需要 `make clean` 再编译。公共 `schedule()` 只调用五个调度类接口，不包含 Stride 的斜堆细节。

#### 4.5.4 时间片与优先级成正比

设进程 i 的优先级为 p_i，每次被选中后 stride 增加 S/p_i，其中 S = `BIG_STRIDE`。经过足够多的调度轮次后，各进程的 stride 大致并排前进，否则 stride 更小的进程会被马上再次选中。因此对任意两个进程 i、j，有

```text
(选中次数_i) * (S / p_i)  ≈  (选中次数_j) * (S / p_j)
```

即选中次数之比约等于 p_i : p_j。每次选中占用一个时间片，所以长时间后 CPU 时间片数目与优先级成正比。这只在进程都可运行、且比较使用带符号差处理溢出时成立。

`user/priority.c` 创建 5 个子进程，优先级分别为 1 到 5，各自空转约 2000 ms 并统计循环次数 `acc`。Stride 生效时，`acc` 应随优先级单调增大。一次 QEMU 实测（pid 3–7 对应优先级 1–5）：

| pid | 优先级 | acc | 相对 pid 3 |
|---|---|---|---|
| 3 | 1 | 488000 | 1.00 |
| 4 | 2 | 720000 | 1.48 |
| 5 | 3 | 992000 | 2.03 |
| 6 | 4 | 1232000 | 2.52 |
| 7 | 5 | 1432000 | 2.93 |

比例没有精确等于 1:2:3:4:5。原因包括：时间片为 5 个节拍、时钟粒度、五个进程几乎同时就绪时的斜堆比较次序，以及 `priority.c` 用整数公式 `(acc_i * 2 / acc_0 + 1) / 2` 打印 `sched result`（本次为 `1 1 2 3 3`，会进一步抹平差异）。定性结论仍然成立：优先级越高，相同时间内得到的 CPU 越多。

#### 4.5.5 提示词是否覆盖指导书要求

完整 prompt 见 `report/prompt.md` 任务 3。它对调度规则（选 stride 最小、再加 `BIG_STRIDE/priority`）、数据结构（斜堆 `lab6_run_pool`）、溢出（带符号差值）和框架接口（五个函数指针、`pick_next` 不出队）都做了约束。当前实现与这些约束一致：`test_lab6_stride_scheduler` 要求名字为 `stride_scheduler`、选中 stride 为 0 的进程并使其 stride 增大。主机测试、QEMU `priority` 与 `make grade`（60/60）均已通过，截图见第五章。

### 4.6 扩展练习 Challenge 1：调度算法对比与集成

**负责人：2410935 胡家华（对比与集成）；FIFO 实现见 4.3，SJF 实现见 4.4**

**题目：**在 ucore 上实现尽可能多的基本调度算法（FIFO、SJF 等），并设计测试用例，定量比较不同指标，说明各算法的适用范围。

四种算法都实现为独立的 `struct sched_class`，由 `sched_init` 的编译宏选择，互不覆盖对方源文件。主机测试 `tools/test_sched.sh` 直接链接这些调度类，在同一组到达时间和 CPU 突发上比较平均等待、周转、响应时间和调度次数。

同到达、突发长度为 8、4、1，时间片为 5 时的一次仿真结果（表中平均值为三项之和再除以 3）：

| 算法 | 平均等待 | 平均周转 | 平均响应 | 调度次数 |
|---|---|---|---|---|
| FIFO | 6.67 | 11.00 | 6.67 | 3 |
| RR | 6.33 | 10.67 | 4.67 | 4 |
| SJF | 2.00 | 6.33 | 2.00 | 3 |
| Stride（优先级相同） | 2.00 | 6.33 | 2.00 | 4 |

短作业后到（到达 0、1、2，突发仍为 8、4、1）：

| 算法 | 平均等待 | 平均周转 | 平均响应 | 调度次数 |
|---|---|---|---|---|
| FIFO | 5.67 | 10.00 | 5.67 | 3 |
| RR | 5.33 | 9.67 | 3.67 | 4 |
| SJF | 4.67 | 9.00 | 4.67 | 3 |
| Stride | 4.33 | 8.67 | 2.67 | 4 |

作业长度全为 4（`equal-bursts`）时，四种算法的平均等待、周转、响应均为 3.00、6.00、3.00；FIFO/SJF 调度 3 次，RR/Stride 调度 3 次。长度相同时选择规则不再拉开差距。

适用范围：

- **FIFO**：实现简单，适合批处理；长作业在前会挡住短作业，不利于 I/O 繁忙型进程。
- **SJF**：平均等待最短，适合运行时间可估计的批处理；长作业可能饥饿。
- **RR**：响应时间较好，适合分时和交互；时间片过大时接近 FIFO。
- **Stride**：按优先级分配 CPU，相同优先级时接近公平轮转；适合需要比例共享的场景，实现比 RR 复杂，依赖斜堆和溢出处理。

Challenge 2（Linux CFS）指导书写明不计入成绩，本组未实现。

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

### 5.5 Stride 编译、主机对比与 priority 运行

**测试目的：**检查 Stride 模块能否编译并导出调度类；用主机仿真比较四种算法；在内核中用 `priority` 观察优先级比例。

**测试方法：**见本节命令。主机对比不依赖 QEMU。`make grade` 会在 `sched_init` 末尾注入 `[Test RR Scheduler] PASS` 与 `[Test Stride Scheduler] PASS`，并运行 `priority`。

**Stride 编译：**

```bash
make -B obj/kern/schedule/default_sched_stride.o
riscv64-unknown-elf-nm -g obj/kern/schedule/default_sched_stride.o
```

应看到 `D stride_sched_class`。实测截图：

![Stride 模块编译与调度类符号检查](image/06_stride_compile_symbols.png)

**结果分析：**`+ cc kern/schedule/default_sched_stride.c` 表示源文件编译成功；`D stride_sched_class` 表示调度类已导出，可被 `sched_init` 引用。`U __panic` 来自断言。

**主机对比：**

```bash
cd code
sh tools/test_sched.sh
sh tools/test_sched.sh --stride
```

应出现 `[Test Stride Scheduler] PASS` 和 `[Test Scheduler Comparison] PASS`。完整对比输出如下。

![FIFO/RR/SJF/Stride 主机对比测试](image/05_sched_comparison.png)

**结果分析：**`same-arrival` 下 SJF 与同优先级 Stride 的平均等待最低（2.00）；RR 的平均响应好于 FIFO（4.67 对 6.67）；`late-short` 时短作业后到，SJF/Stride 仍优于 FIFO。`equal-bursts` 时四种算法指标相同，说明在作业长度一致时策略差异消失。`Dispatches` 列中 RR/Stride 多为 4，对应时间片用尽后的额外切换。

**内核 `priority`（默认调度类为 Stride）：**评分与默认内核均执行 `KERNEL_EXECVE(priority)`。QEMU 启动方式：

```bash
cd code
export PATH=/home/hujiahua/toolchains/riscv-elf-toolchains/bin:$PATH
make
qemu-system-riscv64 -machine virt -nographic -bios default -kernel bin/ucore.img
```

本机 OpenSBI 0.9 需使用 `-kernel`，不能只用 `-device loader`。串口关键输出：

![QEMU 运行 priority（Stride）](image/07_qemu_priority_stride.png)

**结果分析：**`sched class: stride_scheduler` 表明默认调度类已切换。父进程将自身优先级设为 6 后 `fork` 五个子进程，子进程优先级依次为 5 到 1。约 2010 ms 后 `acc` 随优先级上升（488000 → 1432000），与 4.5.4 的比例表一致。随后打印 `all user-mode processes have quit.` 与 `init check memory pass.`，说明用户进程退出后空闲页与 `kmalloc` 用量回到 `init_main` 记录的初值。

**`make grade`：**在 `code/` 下执行。脚本注入 RR/Stride 单元测试，并带 `-DTEST=priority` 构建内核后跑 QEMU。

```bash
make grade
```

![make grade 总分 60/60](image/08_make_grade.png)

**结果分析：**`lab6 injection complete` 后 `priority` 用时约 28 s。`check result` 中 RR、Stride 注入测试为 OK；`check output` 核对 `kernel_execve`、`fork ok`、`set priority to 5`–`1`、进程退出与内存检查，以及物理内存自检字符串，全部 OK。总分 **60/60**。

### 5.6 测试结果汇总

| 测试项目 | 记录结果 | 结论范围 |
|---|---|---|
| 模块一编译与接口检查 | 两个源文件编译成功，时钟接口引用正常 | 进程管理与中断处理的编译及接口连接正常 |
| RR 编译与符号检查 | 编译成功，导出 `default_sched_class` | RR 目标文件生成及调度类导出正常 |
| SJF 编译与符号检查 | 编译成功，导出 `sjf_sched_class` | SJF 目标文件生成及调度类导出正常 |
| FIFO 编译与符号检查 | 编译成功，导出 `fifo_sched_class` | FIFO 目标文件生成及调度类导出正常 |
| Stride 编译与符号检查 | 编译成功，导出 `stride_sched_class` | Stride 目标文件生成及调度类导出正常 |
| 主机调度对比 | `tools/test_sched.sh` 输出 `[Test Stride Scheduler] PASS` 与 `[Test Scheduler Comparison] PASS` | FIFO/RR/SJF/Stride 接口与对比仿真正常 |
| QEMU `priority` | `acc` 随优先级 1–5 单调增大；退出后内存检查通过 | Stride 在内核中按优先级分配 CPU |
| `make grade` | Total Score: 60/60 | 注入测试、`priority` 输出与内存自检均通过 |

## 六、实验总结与收获

### 6.1 对操作系统的理解

进程调度由 PCB、运行队列、时钟中断和上下文切换共同完成。模块一准备调度字段并传递节拍，RR 负责队列顺序和时间片管理，公共框架负责切换执行对象。RR 通过有限时间片改善响应与公平性；SJF 根据预计运行时间优先执行短作业，降低平均等待时间；Stride 让累计步长较小的进程先运行，使 CPU 时间与优先级成正比。非抢占策略与时间片轮转分别适用于不同的任务场景。

### 6.2 AI 协作开发的经验

本次使用 Codex 阅读调度框架并实现 RR、SJF 与 Stride。Stride 使用斜堆和带符号 stride 差值处理溢出；Challenge 1 用同一组到达时间和突发长度比较 FIFO、RR、SJF、Stride。代码阅读与实现过程加深了对队列组织、时间片、优先级步长和预计运行时间的理解。

### 6.3 Stride 实现中的注意点

斜堆的比较结果 `-1` 表示第一个参数更小，应成为堆顶。`pick_next` 更新 stride 后并不立即调整堆，因为随后的 `dequeue`/`enqueue` 会按新值重新插入。比较时必须用带符号差值，直接用无符号 `<` 会在溢出后把顺序弄反。
