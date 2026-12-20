#define _DEFAULT_SOURCE

#include "layout.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

static int parse_keyboard_layout(const char *str, char *buf, size_t len) {
    if (!str || len < 3) {
        return 0;
    }

    const char *p = strstr(str, "'xkb'");
    if (!p) {
        return 0;
    }

    p = strchr(p + 5, '\'');
    if (!p || !p[1] || p[1] == '\'') {
        return 0;
    }

    buf[0] = (char)tolower((unsigned char)p[1]);
    if (p[2] && p[2] != '\'' && p[2] != '+') {
        buf[1] = (char)tolower((unsigned char)p[2]);
        buf[2] = '\0';
    } else {
        buf[1] = '\0';
    }

    if (strcmp(buf, "us") == 0) {
        strcpy(buf, "en");
    }
    return 1;
}

static int read_gsettings_key(const char *key, char *out, size_t out_len) {
    char cmd[128];
    snprintf(cmd, sizeof(cmd),
             "gsettings get org.gnome.desktop.input-sources %s 2>/dev/null", key);
    FILE *fp = popen(cmd, "r");
    if (!fp) {
        return 0;
    }
    int ok = (fgets(out, (int)out_len, fp) != NULL);
    pclose(fp);
    return ok;
}

void init_keyboard_layout(char *buf, size_t len) {
    char out[512];
    if (read_gsettings_key("mru-sources", out, sizeof(out)) &&
        parse_keyboard_layout(out, buf, len)) {
        return;
    }
    if (read_gsettings_key("sources", out, sizeof(out)) &&
        parse_keyboard_layout(out, buf, len)) {
        return;
    }
    snprintf(buf, len, "en");
}

int start_layout_monitor(pid_t *out_pid) {
    int pipefd[2];
    if (pipe(pipefd) < 0) {
        return -1;
    }

    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return -1;
    }

    if (pid == 0) {
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (getppid() == 1) {
            _exit(0);
        }

        close(pipefd[0]);
        if (dup2(pipefd[1], STDOUT_FILENO) < 0) {
            _exit(1);
        }
        close(pipefd[1]);

        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDERR_FILENO);
            if (devnull > STDERR_FILENO) {
                close(devnull);
            }
        }

        char *const argv[] = {
            "gsettings",
            "monitor",
            "org.gnome.desktop.input-sources",
            "mru-sources",
            NULL
        };
        execvp(argv[0], argv);
        _exit(1);
    }

    close(pipefd[1]);
    int flags = fcntl(pipefd[0], F_GETFL, 0);
    if (flags >= 0) {
        fcntl(pipefd[0], F_SETFL, flags | O_NONBLOCK);
    }

    *out_pid = pid;
    return pipefd[0];
}

void stop_layout_monitor(int *fd, pid_t *pid) {
    if (*fd >= 0) {
        close(*fd);
        *fd = -1;
    }
    if (*pid > 0) {
        kill(*pid, SIGTERM);
        waitpid(*pid, NULL, 0);
        *pid = -1;
    }
}

int read_layout_monitor(int fd, char *line_buf, size_t *line_len,
                        size_t line_cap, char *layout_out, size_t layout_cap) {
    char tmp[256];
    for (;;) {
        ssize_t n = read(fd, tmp, sizeof(tmp));
        if (n > 0) {
            for (ssize_t i = 0; i < n; i++) {
                if (tmp[i] == '\n') {
                    line_buf[*line_len] = '\0';
                    parse_keyboard_layout(line_buf, layout_out, layout_cap);
                    *line_len = 0;
                } else if (*line_len + 1 < line_cap) {
                    line_buf[(*line_len)++] = tmp[i];
                }
            }
        } else if (n == 0) {
            return 0;
        } else {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                return 1;
            }
            return 0;
        }
    }
}
