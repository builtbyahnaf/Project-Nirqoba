// Typed channels and asynchronous streams.
//
// A channel is a queue of packed 64-bit messages with a bounded capacity: 0 is
// a rendezvous (a send completes only when a receive is waiting), a positive
// value bounds the buffer, and a negative value leaves it unbounded. Values are
// carried as their 64-bit representation, which is why the type parameter is
// restricted to scalar element types.
//
// Every asynchronous operation returns a pending completion token, the task
// handle a coroutine suspends on. The token's packed result is 1 when the
// operation happened and 0 when the channel was closed first, so `await
// channel.send(...)` and `await channel.receive(...)` are ordinary bool awaits
// and need no suspension machinery of their own.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct nrq_channel nrq_channel;
typedef struct nrq_stream nrq_stream;

// Capacity: 0 = rendezvous, >0 = bounded buffer, <0 = unbounded.
nrq_channel* nrq_channel_create(int64_t capacity);
// Resolves every operation still waiting on the channel as cancelled, then frees
// it. Closing is the graceful path and leaves waiting senders failed instead.
void nrq_channel_release(nrq_channel* channel);

// Asynchronous send/receive. Both return a pending token (a task handle) whose
// result is 1 when performed and 0 when the channel was closed. `out` receives
// `out_size` bytes of the message and must stay valid until the receive
// completes, which is why the compiler passes the address of a local that the
// coroutine frame keeps alive across the suspension.
void* nrq_channel_send(nrq_channel* channel, int64_t value);
void* nrq_channel_receive(nrq_channel* channel, void* out, int64_t out_size);

// Immediate forms, for code that is not suspending: 1 when the operation was
// performed, 0 when the channel is closed, -1 when it would have to wait.
int32_t nrq_channel_try_send(nrq_channel* channel, int64_t value);
int32_t nrq_channel_try_receive(nrq_channel* channel, void* out, int64_t out_size);

// Closing wakes every waiting receiver with "closed" and fails the senders that
// no longer have a peer. Buffered messages are still delivered to receivers that
// ask before the buffer drains.
void nrq_channel_close(nrq_channel* channel);
int64_t nrq_channel_length(nrq_channel* channel);
int32_t nrq_channel_is_closed(nrq_channel* channel);

// A stream is a channel with a one-element hand-off slot, so `ready` can wait
// for a value without consuming it and `take` is the non-suspending pop. It also
// carries the producer's terminal error code.
nrq_stream* nrq_stream_create(int64_t capacity);
void nrq_stream_release(nrq_stream* stream);

void* nrq_stream_push(nrq_stream* stream, int64_t value);
// Resolves to 1 when an element is ready for `take` and to 0 once the stream is
// closed and drained.
void* nrq_stream_ready(nrq_stream* stream);
int32_t nrq_stream_take(nrq_stream* stream, void* out, int64_t out_size);

void nrq_stream_close(nrq_stream* stream);
void nrq_stream_fail(nrq_stream* stream, int64_t error_code);
int64_t nrq_stream_error(nrq_stream* stream);
int64_t nrq_stream_length(nrq_stream* stream);
int32_t nrq_stream_is_closed(nrq_stream* stream);

#ifdef __cplusplus
}
#endif
