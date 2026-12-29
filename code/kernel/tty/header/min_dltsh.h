#ifndef MIN_DLTSH_H
#define MIN_DLTSH_H

#define DLTSH_HISTORY_SIZE 16
#define MCL 255
#define MAX_ARGS 10

typedef struct {
    const char * user_name;
    const char * os_title;
    const char * host_name;
    const char * cpu;
    const char * gpu;
} UserInfo;


void min_dltsh(void);

#endif
