/* SPDX-License-Identifier: GPL-2.0 */

#undef TRACE_SYSTEM
#define TRACE_SYSTEM cros_net

#if !defined(_TRACE_CROS_NET_H) || defined(TRACE_HEADER_MULTI_READ)
#define _TRACE_CROS_NET_H

#include <linux/net.h>
#include <linux/tracepoint.h>

// @rv: return value of the socket listen.
// @dev_if: bound device index.
// @type: socket type (%SOCK_STREAM, etc.).
// @port: the bind port.


#define CROS_NET_FILL_ADDR_PORT(sk, entry)\
	do {							\
		entry->sport = sk->__sk_common.skc_num;		\
		entry->saddr4 = sk->__sk_common.skc_rcv_saddr;	\
		entry->dport = sk->__sk_common.skc_dport;	\
		entry->daddr4 = sk->__sk_common.skc_daddr;	\
		entry->protocol = sk->sk_protocol;		\
	} while (0)

TRACE_EVENT_CONDITION(cros_inet_accept_exit,
	/* The tracepoint signature matches the signature of inet_accept with
	 * addition of the return value. This is done to match the expected
	 * signature of an fexit bpf program.
	 * This is done so that a BPF application can use the same
	 * handler for kernels that don't support fexit for ARM64 and those
	 * that do.
	 */
	TP_PROTO(struct socket *sock, struct socket *newsock, int flags, bool kern, int rv),
	TP_ARGS(sock, newsock, flags, kern, rv),
	TP_CONDITION(newsock && newsock->sk),
	TP_STRUCT__entry(
	__field(__u32, saddr4)
	__field(__u32, daddr4)
	__field(__u16, sport)
	__field(__u16, dport)
	__field(__u8, protocol)
	),
	TP_fast_assign(
		struct sock *sk = newsock->sk;

		CROS_NET_FILL_ADDR_PORT(sk, __entry);
	),
	TP_printk(
		"informational_only_will_be_removed:%pi4:%d-%pi4:%d",
		&__entry->saddr4,
		__entry->sport,
		&__entry->daddr4,
		__entry->dport)
);

TRACE_EVENT_CONDITION(cros_inet_release_enter,
	TP_PROTO(struct socket *sock),
	TP_ARGS(sock),
	TP_CONDITION(sock && sock->sk),
	TP_STRUCT__entry(
		__field(__u32, saddr4)
		__field(__u32, daddr4)
		__field(__u16, sport)
		__field(__u16, dport)
		__field(__u8, protocol)
	),
	TP_fast_assign(
		struct sock *sk = sock->sk;

		CROS_NET_FILL_ADDR_PORT(sk, __entry);
	),
	TP_printk("informational_only_will_be_removed:%pI4:%d-%pI4:%d",
	&__entry->saddr4, __entry->sport, &__entry->daddr4, __entry->dport));
#endif // _TRACE_CROS_NET_H
/* This part must be outside protection */
#include <trace/define_trace.h>
