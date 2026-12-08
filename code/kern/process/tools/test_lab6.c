#include <defs.h>
#include <assert.h>
#include <proc.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include <default_sched.h>

static void lab6_pass(const char *name)
{
    cprintf("[Test %s] PASS\n", name);
}

// Test RR Scheduler (Function 2)
void test_lab6_rr_scheduler(void)
{
    extern struct sched_class default_sched_class;
    
    // Verify scheduler structure
    assert(default_sched_class.name != NULL);
    assert(strcmp(default_sched_class.name, "RR_scheduler") == 0);
    assert(default_sched_class.init != NULL);
    assert(default_sched_class.enqueue != NULL);
    assert(default_sched_class.dequeue != NULL);
    assert(default_sched_class.pick_next != NULL);
    assert(default_sched_class.proc_tick != NULL);
    
    // Test basic functionality with a mock run queue
    struct run_queue test_rq;
    memset(&test_rq, 0, sizeof(test_rq));
    default_sched_class.init(&test_rq);
    assert(test_rq.proc_num == 0);
    assert(test_rq.max_time_slice == MAX_TIME_SLICE);
    
    // Test with a mock process
    struct proc_struct mock_proc;
    memset(&mock_proc, 0, sizeof(mock_proc));
    list_init(&(mock_proc.run_link));
    mock_proc.time_slice = 0;
    mock_proc.pid = 100;
    
    default_sched_class.enqueue(&test_rq, &mock_proc);
    assert(test_rq.proc_num == 1);
    assert(mock_proc.time_slice == MAX_TIME_SLICE);
    
    struct proc_struct *p = default_sched_class.pick_next(&test_rq);
    assert(p != NULL && p->pid == 100);
    
    mock_proc.time_slice = 1;
    mock_proc.need_resched = 0;
    default_sched_class.proc_tick(&test_rq, &mock_proc);
    assert(mock_proc.time_slice == 0);
    assert(mock_proc.need_resched == 1);
    
    default_sched_class.dequeue(&test_rq, &mock_proc);
    assert(test_rq.proc_num == 0);
    
    lab6_pass("RR Scheduler");
}

// Test Stride Scheduler (Function 3)
void test_lab6_stride_scheduler(void)
{
    extern struct sched_class stride_sched_class;
    
    // Verify scheduler structure
    assert(stride_sched_class.name != NULL);
    assert(strcmp(stride_sched_class.name, "stride_scheduler") == 0);
    assert(stride_sched_class.init != NULL);
    assert(stride_sched_class.enqueue != NULL);
    assert(stride_sched_class.dequeue != NULL);
    assert(stride_sched_class.pick_next != NULL);
    assert(stride_sched_class.proc_tick != NULL);
    
    // Test basic functionality with a mock run queue
    struct run_queue test_rq;
    memset(&test_rq, 0, sizeof(test_rq));
    stride_sched_class.init(&test_rq);
    assert(test_rq.proc_num == 0);
    assert(test_rq.lab6_run_pool == NULL);
    
    // Test with mock processes
    struct proc_struct mock_proc1, mock_proc2;
    
    memset(&mock_proc1, 0, sizeof(mock_proc1));
    skew_heap_init(&(mock_proc1.lab6_run_pool));
    mock_proc1.pid = 101;
    mock_proc1.lab6_priority = 1;
    mock_proc1.lab6_stride = 0;
    
    memset(&mock_proc2, 0, sizeof(mock_proc2));
    skew_heap_init(&(mock_proc2.lab6_run_pool));
    mock_proc2.pid = 102;
    mock_proc2.lab6_priority = 2;
    mock_proc2.lab6_stride = 100;
    
    stride_sched_class.enqueue(&test_rq, &mock_proc1);
    assert(test_rq.proc_num == 1);
    assert(test_rq.lab6_run_pool != NULL);
    
    stride_sched_class.enqueue(&test_rq, &mock_proc2);
    assert(test_rq.proc_num == 2);
    
    // Test pick_next selects process with smallest stride
    struct proc_struct *p = stride_sched_class.pick_next(&test_rq);
    assert(p != NULL && p->pid == 101);
    assert(mock_proc1.lab6_stride > 0);
    
    // Test proc_tick
    mock_proc1.time_slice = 1;
    mock_proc1.need_resched = 0;
    stride_sched_class.proc_tick(&test_rq, &mock_proc1);
    assert(mock_proc1.time_slice == 0);
    assert(mock_proc1.need_resched == 1);
    
    // Test dequeue
    stride_sched_class.dequeue(&test_rq, &mock_proc1);
    assert(test_rq.proc_num == 1);
    
    stride_sched_class.dequeue(&test_rq, &mock_proc2);
    assert(test_rq.proc_num == 0);
    assert(test_rq.lab6_run_pool == NULL);
    
    lab6_pass("Stride Scheduler");
}



// Test FIFO Scheduler (Challenge 1)
void test_lab6_fifo_scheduler(void)
{
    extern struct sched_class fifo_sched_class;

    // Verify the FIFO scheduler interface.
    assert(fifo_sched_class.name != NULL);
    assert(strcmp(fifo_sched_class.name, "FIFO_scheduler") == 0);
    assert(fifo_sched_class.init != NULL);
    assert(fifo_sched_class.enqueue != NULL);
    assert(fifo_sched_class.dequeue != NULL);
    assert(fifo_sched_class.pick_next != NULL);
    assert(fifo_sched_class.proc_tick != NULL);

    // Initialize an independent FIFO run queue.
    struct run_queue test_rq;
    memset(&test_rq, 0, sizeof(test_rq));
    fifo_sched_class.init(&test_rq);

    assert(test_rq.proc_num == 0);
    assert(list_empty(&test_rq.run_list));

    // Prepare three mock processes.
    struct proc_struct p1, p2, p3;
    memset(&p1, 0, sizeof(p1));
    memset(&p2, 0, sizeof(p2));
    memset(&p3, 0, sizeof(p3));

    list_init(&p1.run_link);
    list_init(&p2.run_link);
    list_init(&p3.run_link);

    p1.pid = 101;
    p2.pid = 102;
    p3.pid = 103;

    // Enqueue processes in FIFO order.
    fifo_sched_class.enqueue(&test_rq, &p1);
    fifo_sched_class.enqueue(&test_rq, &p2);
    fifo_sched_class.enqueue(&test_rq, &p3);

    assert(test_rq.proc_num == 3);

    // The first process must be selected first.
    struct proc_struct *next =
        fifo_sched_class.pick_next(&test_rq);
    assert(next == &p1);

    // Removing the first process exposes the second process.
    fifo_sched_class.dequeue(&test_rq, &p1);
    assert(test_rq.proc_num == 2);
    assert(p1.rq == NULL);

    next = fifo_sched_class.pick_next(&test_rq);
    assert(next == &p2);

    // Removing a process from the middle must preserve the remaining order.
    fifo_sched_class.dequeue(&test_rq, &p3);
    assert(test_rq.proc_num == 1);

    next = fifo_sched_class.pick_next(&test_rq);
    assert(next == &p2);

    // Remove the last process and verify the empty queue.
    fifo_sched_class.dequeue(&test_rq, &p2);
    assert(test_rq.proc_num == 0);
    assert(fifo_sched_class.pick_next(&test_rq) == NULL);

    // A timer tick must not trigger time-slice preemption.
    p2.need_resched = 0;
    fifo_sched_class.proc_tick(&test_rq, &p2);
    assert(p2.need_resched == 0);

    lab6_pass("FIFO Scheduler");
}
