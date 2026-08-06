#ifndef STARTUP_TRACE_H
#define STARTUP_TRACE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Emit one boot-stage timing record. The first call establishes the trace origin. */
void startup_trace_mark(const char *stage);

#ifdef __cplusplus
}
#endif

#endif /* STARTUP_TRACE_H */
