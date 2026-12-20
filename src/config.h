#ifndef XCLOCK_TINY_CONFIG_H
#define XCLOCK_TINY_CONFIG_H

#include "app.h"
#include <stddef.h>

int get_state_dir(char *buf, size_t len);
int get_config_dir(char *buf, size_t len);
int mkdir_p(const char *dir);

int stop_running_instance(void);
int acquire_instance_lock(char *out_path, size_t path_len);
void release_instance_lock(int *fd, const char *path);

void detect_default_font_family(char *out, size_t len);
char **list_system_fonts(int *out_count);
void free_font_list(char ***list, int *count);

void set_default_config(AppConfig *cfg);
void load_config(AppConfig *cfg);
void save_config(const AppConfig *cfg);

int load_window_position(int *x, int *y);
void save_window_position(int x, int y);

void init_default_timer_presets(TimerPresetList *list, const AppConfig *clock_cfg);
void load_timer_presets(TimerPresetList *list, const AppConfig *clock_cfg);
void save_timer_presets(const TimerPresetList *list);
TimerPreset *preset_list_find_by_id(TimerPresetList *list, int id);

#endif
