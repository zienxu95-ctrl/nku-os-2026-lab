#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <default_sched.h>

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
