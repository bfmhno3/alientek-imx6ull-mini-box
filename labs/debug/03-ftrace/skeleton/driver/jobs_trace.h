/* SPDX-License-Identifier: GPL-2.0 */
/*
 * TODO(lab): the tracepoints of jobs.ko, under events/jobs in tracefs. See
 * samples/trace_events/trace-events-sample.h in the kernel's source.
 *
 *   job_queue(u32 id, u32 len)          a job was handed to the workqueue
 *   job_start(u32 id, u32 len)          the worker begins with it
 *   job_done(u32 id, u32 len, int ret)  and has finished it
 */
