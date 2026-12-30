#ifndef STCC_GAME_MENU_LIFECYCLE_H
#define STCC_GAME_MENU_LIFECYCLE_H
#include <stdint.h>

/* Dates on garage records and calendar notices use packed decimal, except
 * for the month which is a single binary digit (1..12). */
typedef struct StccMenuDate {
    uint8_t century, year, month, day, hour, minute;
} StccMenuDate;

StccMenuDate stcc_menu_date(void);
int stcc_update_menu(void);

#endif
