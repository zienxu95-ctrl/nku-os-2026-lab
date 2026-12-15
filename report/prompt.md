# Lab6 提示词

本文件面向 RISC-V 64 位、Sv39 的 uCore Lab6。程浩轩负责模块一和 FIFO，徐子恩负责 RR 和 SJF，胡家华负责 Stride 以及 Challenge 1 的对比与集成。每项任务按实验手册的四段式书写。提示词依据当前源码和指导书整理。代码片段只列出真实接口，不给出完整函数体。

| 编号 | 练习位置 | 提示词作用 | 主要文件 |
|---|---|---|---|
| 任务 1 | 功能模块一 · 2411102-程浩轩 | 初始化 PCB 调度字段，时钟节拍交给调度类 | `code/kern/process/proc.c`、`code/kern/trap/trap.c` |
| 任务 2 | 功能模块二 · 2411112-徐子恩 | Round Robin | `code/kern/schedule/default_sched.c` |
| 任务 3 | 功能模块三 · 2410935-胡家华 | Stride Scheduling | `code/kern/schedule/default_sched_stride.c`、`code/kern/schedule/sched.c` |
| 任务 4 | Challenge 1 · 2411102 / 2411112 / 2410935 | FIFO、SJF，以及四种算法对比 | `fifo_sched.c`、`sjf_sched.c`、`tools/test_sched.c` |

源码现状：`struct sched_class` 有 `init`、`enqueue`、`dequeue`、`pick_next`、`proc_tick`。`run_queue` 含链表 `run_list` 和斜堆 `lab6_run_pool`。`MAX_TIME_SLICE` 为 5。斜堆比较返回 `-1` 表示第一个参数更小。

---

# 任务 1：PCB 调度字段与时钟节拍

### [PROMPT]

**任务**：在 `alloc_proc` 的 Lab6 标记处初始化 `rq`、`run_link`、`time_slice`、`lab6_run_pool`、`lab6_stride`、`lab6_priority`。在 `interrupt_handler` 的 `IRQ_S_TIMER` 分支调用 `clock_set_next_event`、更新 `ticks`，并在 `current != NULL` 时调用 `sched_class_proc_tick(current)`。不要在中断里写死某一种算法。

### [RELY]

`struct proc_struct` 含上述调度字段。`IRQ_S_TIMER` 为 5。`sched_class_proc_tick` 已在 `sched.c` 中定义。

### [GUARANTEE]

```c
static struct proc_struct *alloc_proc(void);
static void interrupt_handler(struct trapframe *tf);
```

### [SPECIFICATION]

**alloc_proc Case 1**：分配成功则清零 PCB，保留前序字段初始化，再置 `rq = NULL`，初始化 `run_link` 和斜堆节点，`time_slice = 0`，`lab6_stride = 0`，`lab6_priority = 1`。不要在此入队。

**interrupt_handler Case 1**：`irq` 为时钟。设置下一次事件，`ticks++`，必要时打印，再把节拍交给当前调度类。

**Case 2**：其他中断打印 unexpected，不 panic。

---

# 任务 2：Round Robin

### [PROMPT]

**任务**：仅在 `default_sched.c` 的 Lab6 标记处实现 `RR_init`、`RR_enqueue`、`RR_dequeue`、`RR_pick_next`、`RR_proc_tick`，注册 `default_sched_class`，名字为 `RR_scheduler`。

### [RELY]

使用 `list_init`、`list_add_before`、`list_del_init`、`list_next`、`list_empty`、`le2proc`、`assert`。`MAX_TIME_SLICE` 为 5。

### [GUARANTEE]

```c
struct sched_class default_sched_class;
```

### [SPECIFICATION]

**enqueue**：队尾插入；时间片无效或过大则补满；`proc->rq = rq`；`proc_num++`。拒绝重复入队。

**dequeue**：`list_del_init`；`rq` 必须匹配；`proc_num--`。

**pick_next**：空队列返回 `NULL`，否则返回队首。

**proc_tick**：`time_slice--`；到 0 时 `need_resched = 1`。

---

# 任务 3：Stride Scheduling

### [PROMPT]

**任务**：在 `code/kern/schedule/default_sched_stride.c` 的 `//lab6 function3 YOUR CODE` 处实现完整 Stride 调度，导出名为 `stride_scheduler` 的 `stride_sched_class`。在 `sched.c` 的 `sched_init` 中默认选择该类。补全 `schedule()`，只通过调度类五个接口完成入队、选择、出队和切换。

**操作要求**：必须修改工程中的实际文件。不要改写 RR、FIFO、SJF 的函数体。斜堆接口使用已有的 `skew_heap_insert`、`skew_heap_remove`、`skew_heap_init`。

**输出要求**：直接改文件。`pick_next` 必须选择当前 stride 最小的进程，并更新其 stride。

### [RELY]

```c
struct sched_class {
    const char *name;
    void (*init)(struct run_queue *rq);
    void (*enqueue)(struct run_queue *rq, struct proc_struct *proc);
    void (*dequeue)(struct run_queue *rq, struct proc_struct *proc);
    struct proc_struct *(*pick_next)(struct run_queue *rq);
    void (*proc_tick)(struct run_queue *rq, struct proc_struct *proc);
};
struct run_queue {
    list_entry_t run_list;
    unsigned int proc_num;
    int max_time_slice;
    skew_heap_entry_t *lab6_run_pool;
};
uint32_t lab6_stride;
uint32_t lab6_priority;
skew_heap_entry_t lab6_run_pool;
skew_heap_entry_t *skew_heap_insert(skew_heap_entry_t *a, skew_heap_entry_t *b, compare_f comp);
skew_heap_entry_t *skew_heap_remove(skew_heap_entry_t *a, skew_heap_entry_t *b, compare_f comp);
#define le2proc(le, member) to_struct((le), struct proc_struct, member)
```

`BIG_STRIDE` 取 `0x7FFFFFFF`。比较 stride 使用 `(int32_t)(p->lab6_stride - q->lab6_stride)`。优先级为 0 时按 1 处理。

### [GUARANTEE]

```c
static int proc_stride_comp_f(void *a, void *b);
static void stride_init(struct run_queue *rq);
static void stride_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void stride_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *stride_pick_next(struct run_queue *rq);
static void stride_proc_tick(struct run_queue *rq, struct proc_struct *proc);
struct sched_class stride_sched_class;
void schedule(void);
```

`stride_sched_class.name` 必须是 `"stride_scheduler"`，以便 `test_lab6_stride_scheduler` 通过。

### [SPECIFICATION]

#### proc_stride_comp_f

**Pre-Condition**：`a`、`b` 指向进程的 `lab6_run_pool` 节点。

**Post-Condition**：stride 较小的一方对应返回值 `-1`。

**Case 1**：带符号差值大于 0，返回 1。

**Case 2**：带符号差值小于 0，返回 -1。

**Case 3**：相等返回 0。

#### stride_init

**Post-Condition**：`lab6_run_pool == NULL`，`proc_num == 0`，`max_time_slice == MAX_TIME_SLICE`。

#### stride_enqueue

**Pre-Condition**：`proc->rq == NULL`。

**Post-Condition**：进程位于斜堆中，`proc_num` 加一，无效时间片被补成 `max_time_slice`。

#### stride_dequeue

**Pre-Condition**：进程属于该 `rq`。

**Post-Condition**：进程不在斜堆中，`proc->rq == NULL`，`proc_num` 减一；队列空时 `lab6_run_pool == NULL`。

#### stride_pick_next

**Case 1**：斜堆为空，返回 `NULL`。

**Case 2**：返回堆顶进程，并将其 `lab6_stride` 加上 `BIG_STRIDE / priority`（结果为 0 时改为 1）。不在此函数中出队。

#### stride_proc_tick

**Post-Condition**：`time_slice` 减一；减到 0 时 `need_resched = 1`。

#### sched_init / schedule

**Post-Condition**：无 `SCHED_RR`、`SCHED_FIFO`、`SCHED_SJF` 时使用 `stride_sched_class`。`schedule` 将仍可运行的 `current` 入队，`pick_next` 后 `dequeue`，空则选择 `idleproc`，`next != current` 时 `proc_run`。

---

# 任务 4：Challenge 1 对比与集成

### [PROMPT]

**任务**：保持 FIFO、SJF、RR、Stride 为独立调度类。扩展 `tools/test_sched.c` 与 `tools/test_sched.sh`，在相同到达时间和突发长度下输出平均等待、周转、响应时间和调度次数，并调用 `test_lab6_stride_scheduler`。

**操作要求**：不要删除已有 FIFO/SJF/RR 断言。Stride 加入对比表。

### [RELY]

已有 `fifo_sched_class`、`default_sched_class`、`sjf_sched_class`、`stride_sched_class`。主机测试用 gcc 链接这些 `.c` 文件，不启动 QEMU。

### [GUARANTEE]

```c
extern struct sched_class stride_sched_class;
void test_lab6_stride_scheduler(void);
```

`sh tools/test_sched.sh` 结束时应打印 `[Test Stride Scheduler] PASS` 和 `[Test Scheduler Comparison] PASS`。

### [SPECIFICATION]

**Case 1**：`--stride` 只运行 Stride 单元测试。

**Case 2**：无参数时运行 RR、Stride、SJF 单元测试，再对 FIFO/RR/SJF/Stride 做 same-arrival、late-short、equal-bursts 仿真。

**Case 3**：同优先级下 SJF 的总等待时间不大于 Stride。
