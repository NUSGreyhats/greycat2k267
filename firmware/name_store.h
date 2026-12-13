#pragma once
#include <stdbool.h>
#define BADGE_NAME_MAX 16
const char *badge_name_get(void);
void badge_name_init(void);
typedef enum { NAME_INVALID, NAME_VOLATILE, NAME_SAVED } NameResult;
typedef enum { FONT_AUTO, FONT_SMALL, FONT_LARGE } NameFont;
NameFont badge_font_get(void);
NameResult badge_font_set(NameFont font);
NameResult badge_name_set(const char *name);
