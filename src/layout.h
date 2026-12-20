#ifndef XCLOCK_TINY_LAYOUT_H
#define XCLOCK_TINY_LAYOUT_H

#include <stddef.h>
#include <sys/types.h>

void init_keyboard_layout(char *buf, size_t len);
int start_layout_monitor(pid_t *out_pid);
void stop_layout_monitor(int *fd, pid_t *pid);
int read_layout_monitor(int fd, char *line_buf, size_t *line_len,
                        size_t line_cap, char *layout_out, size_t layout_cap);

#endif
