#include <defs.h>
#include <list.h>
#include <proc.h>
#include <sched.h>
#include <assert.h>

/*
 * FIFO scheduling algorithm:
 * Processes are selected in the order they enter the ready queue.
 */

static void
fifo_init(struct run_queue *rq)
{
    list_init(&rq->run_list);
    rq->proc_num = 0;
    rq->max_time_slice = MAX_TIME_SLICE;
    rq->lab6_run_pool = NULL;
}

static void
fifo_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc != NULL);
    assert(proc->rq == NULL);

    // Insert the new process at the tail of the ready queue.
    list_add_before(&rq->run_list, &proc->run_link);

    proc->rq = rq;
    proc->time_slice = 0;
    rq->proc_num++;
}

static void
fifo_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc != NULL);

    // Only remove a process that belongs to this ready queue.
    if (proc->rq == rq)
    {
        list_del(&proc->run_link);
        proc->rq = NULL;
        proc->time_slice = 0;
        assert(rq->proc_num > 0);
        rq->proc_num--;
    }
}

static struct proc_struct *
fifo_pick_next(struct run_queue *rq)
{
    // An empty ready queue has no process to schedule.
    if (list_empty(&rq->run_list))
    {
        return NULL;
    }

    // Always select the process that entered the queue first.
    list_entry_t *le = list_next(&rq->run_list);
    return le2proc(le, run_link);
}

static void
fifo_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    // FIFO does not preempt a running process when a timer tick occurs.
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
