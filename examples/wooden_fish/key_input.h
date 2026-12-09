#ifndef KEY_INPUT_H
#define KEY_INPUT_H

#include <stdbool.h>

bool key_input_open(void);
void key_input_close(void);
void key_input_poll(void);

#endif
