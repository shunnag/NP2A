/*
 * NP2A port layer: trace macros. Tracing is compiled out unless TRACE is
 * defined.
 */

#ifndef NP2A_TRACE_H
#define NP2A_TRACE_H

#ifndef TRACE

#define TRACEINIT()
#define TRACETERM()
#define TRACEOUT(a)
#define VERBOSE(a)

#else

#ifdef __cplusplus
extern "C" {
#endif

void trace_init(void);
void trace_term(void);
void trace_fmt(const char *str, ...);

#ifdef __cplusplus
}
#endif

#define TRACEINIT()	trace_init()
#define TRACETERM()	trace_term()
#define TRACEOUT(arg)	trace_fmt arg
#define VERBOSE(arg)	trace_fmt arg

#endif

#endif /* NP2A_TRACE_H */
