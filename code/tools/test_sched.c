#include <defs.h>
#include <list.h>
#include <proc.h>
#include <sched.h>
#include <assert.h>
#include <string.h>
#include <default_sched.h>

/* Host-side tests use the real PCB, list helpers, and scheduler modules. */
extern int printf(const char *fmt, ...);
extern int vprintf(const char *fmt, __builtin_va_list args);
extern void exit(int code) __attribute__((noreturn));
extern void test_lab6_rr_scheduler(void);
extern void test_lab6_fifo_scheduler(void);
extern void test_lab6_stride_scheduler(void);

int cprintf(const char *fmt, ...)
{
    __builtin_va_list args;
    __builtin_va_start(args, fmt);
    int result = vprintf(fmt, args);
    __builtin_va_end(args);
    return result;
}

void __panic(const char *file, int line, const char *fmt, ...)
{
    printf("FAIL %s:%d: ", file, line);
    __builtin_va_list args;
    __builtin_va_start(args, fmt);
    vprintf(fmt, args);
    __builtin_va_end(args);
    printf("\n");
    exit(1);
}

static void
init_proc(struct proc_struct *proc, int pid, uint32_t burst)
{
    memset(proc, 0, sizeof(*proc));
    list_init(&proc->run_link);
    skew_heap_init(&proc->lab6_run_pool);
    proc->state = PROC_RUNNABLE;
    proc->pid = pid;
    proc->sjf_burst = burst;
    proc->lab6_priority = 1;
    proc->lab6_stride = 0;
}

static void
check_queue(struct run_queue *rq, unsigned int expected)
{
    unsigned int count = 0;
    for (list_entry_t *le = list_next(&rq->run_list);
         le != &rq->run_list; le = list_next(le))
    {
        assert(++count <= expected);
        assert(list_prev(list_next(le)) == le);
        assert(list_next(list_prev(le)) == le);
        assert(le2proc(le, run_link)->rq == rq);
        assert(le2proc(le, run_link)->state == PROC_RUNNABLE);
    }
    assert(count == expected && rq->proc_num == expected);
    assert(list_next(list_prev(&rq->run_list)) == &rq->run_list);
    assert(list_prev(list_next(&rq->run_list)) == &rq->run_list);
}

static void
test_sjf(void)
{
    struct sched_class *sjf = &sjf_sched_class;
    struct run_queue rq;
    struct proc_struct procs[5];
    const uint32_t bursts[] = {8, 2, 2, 1, 0};
    const int order[] = {3, 1, 2, 4, 0};
    sjf->init(&rq);
    check_queue(&rq, 0);
    assert(sjf->pick_next(&rq) == NULL);
    assert(rq.max_time_slice == MAX_TIME_SLICE && rq.lab6_run_pool == NULL);
    for (int i = 0; i < 5; i++)
    {
        init_proc(&procs[i], i, bursts[i]);
        sjf->enqueue(&rq, &procs[i]);
        check_queue(&rq, i + 1);
    }
    assert(procs[4].sjf_burst == MAX_TIME_SLICE);
    assert(sjf->pick_next(&rq) == &procs[3]);
    assert(sjf->pick_next(&rq) == &procs[3]);
    check_queue(&rq, 5);

    // Remove and reinsert a middle node, preserving FIFO order among ties.
    sjf->dequeue(&rq, &procs[2]);
    assert(procs[2].rq == NULL && list_empty(&procs[2].run_link));
    check_queue(&rq, 4);
    sjf->enqueue(&rq, &procs[2]);
    for (int i = 0; i < 5; i++)
    {
        struct proc_struct *proc = sjf->pick_next(&rq);
        assert(proc == &procs[order[i]]);
        sjf->dequeue(&rq, proc);
        assert(proc->rq == NULL && list_empty(&proc->run_link));
        check_queue(&rq, 4 - i);
        sjf->proc_tick(&rq, proc);
        assert(proc->need_resched == 0);
        proc->need_resched = 1;
        sjf->proc_tick(&rq, proc);
        assert(proc->need_resched == 1);
    }
    assert(sjf->pick_next(&rq) == NULL);

    // Compare unsigned estimates directly to avoid subtraction overflow.
    init_proc(&procs[0], 0, 0xffffffffU);
    init_proc(&procs[1], 1, 1);
    sjf->enqueue(&rq, &procs[0]);
    sjf->enqueue(&rq, &procs[1]);
    assert(sjf->pick_next(&rq) == &procs[1]);
    sjf->dequeue(&rq, &procs[0]);
    sjf->dequeue(&rq, &procs[1]);
    check_queue(&rq, 0);
    printf("[Test SJF Scheduler] PASS\n");
}

struct metrics
{
    int waiting, turnaround, response, dispatches;
};

static struct metrics
simulate(const char *name, struct sched_class *sc,
         const int arrivals[3], const int bursts[3])
{
    struct run_queue rq;
    struct proc_struct procs[3];
    int remaining[3], first[3] = {-1, -1, -1};
    int completion[3] = {0}, arrived[3] = {0};
    int now = 0, finished = 0;
    struct proc_struct *running = NULL;
    struct metrics result = {0};
    sc->init(&rq);
    for (int i = 0; i < 3; i++)
    {
        init_proc(&procs[i], i, bursts[i]);
        remaining[i] = bursts[i];
    }
    while (finished < 3)
    {
        assert(now < 1000);
        for (int i = 0; i < 3; i++)
        {
            if (!arrived[i] && arrivals[i] <= now)
            {
                sc->enqueue(&rq, &procs[i]);
                arrived[i] = 1;
            }
        }
        if (running == NULL)
        {
            running = sc->pick_next(&rq);
            if (running == NULL)
            {
                now++;
                continue;
            }
            sc->dequeue(&rq, running);
            running->need_resched = 0;
            result.dispatches++;
            if (first[running->pid] < 0)
            {
                first[running->pid] = now;
            }
        }
        remaining[running->pid]--;
        now++;
        sc->proc_tick(&rq, running);
        // Arrivals at this boundary precede a preempted job's requeue.
        for (int i = 0; i < 3; i++)
        {
            if (!arrived[i] && arrivals[i] <= now)
            {
                sc->enqueue(&rq, &procs[i]);
                arrived[i] = 1;
            }
        }
        if (remaining[running->pid] == 0)
        {
            completion[running->pid] = now;
            running->state = PROC_ZOMBIE;
            running = NULL;
            finished++;
        }
        else if (running->need_resched)
        {
            sc->enqueue(&rq, running);
            running = NULL;
        }
    }
    check_queue(&rq, 0);
    for (int i = 0; i < 3; i++)
    {
        int turnaround = completion[i] - arrivals[i];
        assert(turnaround >= bursts[i] && first[i] >= arrivals[i]);
        result.turnaround += turnaround;
        result.waiting += turnaround - bursts[i];
        result.response += first[i] - arrivals[i];
    }
    printf("%-13s %-14s %8.2f %10.2f %8.2f %10d\n", name, sc->name,
           result.waiting / 3.0, result.turnaround / 3.0,
           result.response / 3.0, result.dispatches);
    return result;
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--fifo") == 0)
    {
        test_lab6_fifo_scheduler();
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "--stride") == 0)
    {
        test_lab6_stride_scheduler();
        return 0;
    }
    if (argc != 1)
    {
        printf("Usage: sh tools/test_sched.sh [--fifo|--stride]\n");
        return 1;
    }
    test_lab6_rr_scheduler();
    test_lab6_stride_scheduler();
    test_sjf();
    const int arrivals[] = {0, 0, 0};
    const int bursts[] = {8, 4, 1};
    printf("Case          Scheduler       AvgWait    AvgTurn AvgResp Dispatches\n");
    struct metrics fifo = simulate("same-arrival", &fifo_sched_class, arrivals, bursts);
    struct metrics rr = simulate("same-arrival", &default_sched_class, arrivals, bursts);
    struct metrics sjf = simulate("same-arrival", &sjf_sched_class, arrivals, bursts);
    struct metrics stride = simulate("same-arrival", &stride_sched_class, arrivals, bursts);
    assert(fifo.waiting == 20 && fifo.turnaround == 33 && fifo.response == 20);
    assert(rr.waiting == 19 && rr.turnaround == 32 && rr.response == 14);
    assert(sjf.waiting == 6 && sjf.turnaround == 19 && sjf.response == 6);
    assert(fifo.dispatches == 3 && rr.dispatches == 4 && sjf.dispatches == 3);
    assert(sjf.waiting <= stride.waiting && stride.dispatches >= 3);

    const int staggered[] = {0, 1, 2};
    fifo = simulate("late-short", &fifo_sched_class, staggered, bursts);
    rr = simulate("late-short", &default_sched_class, staggered, bursts);
    sjf = simulate("late-short", &sjf_sched_class, staggered, bursts);
    stride = simulate("late-short", &stride_sched_class, staggered, bursts);
    assert(fifo.waiting == 17 && rr.waiting == 16 && sjf.waiting == 14);
    assert(sjf.response == 14 && sjf.dispatches == 3);
    assert(stride.dispatches >= 3);

    const int equal_bursts[] = {3, 3, 3};
    struct sched_class *classes[] = {&fifo_sched_class, &default_sched_class, &sjf_sched_class, &stride_sched_class};
    for (int i = 0; i < 4; i++)
    {
        struct metrics equal = simulate("equal-bursts", classes[i], arrivals, equal_bursts);
        assert(equal.waiting == 9 && equal.turnaround == 18 && equal.response == 9);
        assert(equal.dispatches == 3);
    }
    printf("[Test Scheduler Comparison] PASS\n");
    return 0;
}
