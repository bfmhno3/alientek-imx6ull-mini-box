/* SPDX-License-Identifier: GPL-2.0 */
/* The tracepoints of jobs.ko, under events/jobs in tracefs */
#undef TRACE_SYSTEM
#define TRACE_SYSTEM jobs

#if !defined(_JOBS_TRACE_H) || defined(TRACE_HEADER_MULTI_READ)
#define _JOBS_TRACE_H

#include <linux/tracepoint.h>

/* clang-format does not understand the macros that describe events. */
/* clang-format off */

DECLARE_EVENT_CLASS(job_class,
	TP_PROTO(u32 id, u32 len),
	TP_ARGS(id, len),
	TP_STRUCT__entry(
		__field(u32, id)
		__field(u32, len)
	),
	TP_fast_assign(
		__entry->id = id;
		__entry->len = len;
	),
	TP_printk("id=%u len=%u", __entry->id, __entry->len)
);

/* A job was handed to the workqueue, in the context of the writer */
DEFINE_EVENT(job_class, job_queue,
	TP_PROTO(u32 id, u32 len),
	TP_ARGS(id, len)
);

DEFINE_EVENT(job_class, job_start,
	TP_PROTO(u32 id, u32 len),
	TP_ARGS(id, len)
);

TRACE_EVENT(job_done,
	TP_PROTO(u32 id, u32 len, int ret),
	TP_ARGS(id, len, ret),
	TP_STRUCT__entry(
		__field(u32, id)
		__field(u32, len)
		__field(int, ret)
	),
	TP_fast_assign(
		__entry->id = id;
		__entry->len = len;
		__entry->ret = ret;
	),
	TP_printk("id=%u len=%u ret=%d", __entry->id, __entry->len,
		  __entry->ret)
);

/* clang-format on */

#endif /* _JOBS_TRACE_H */

/* This part must be outside the guard: the header is read several times. */
#undef TRACE_INCLUDE_PATH
#define TRACE_INCLUDE_PATH .
#undef TRACE_INCLUDE_FILE
#define TRACE_INCLUDE_FILE jobs_trace
#include <trace/define_trace.h>
