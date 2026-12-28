#ifndef BROWSER_SCROLL_H__
#define BROWSER_SCROLL_H__

#include <stdbool.h>

typedef struct {
    int selected;
    int first_visible;
} browser_scroll_t;

/** Return a valid viewport start, keeping the selected entry visible.
 * Centered mode ignores the previous viewport; edge mode moves it only
 * when necessary. Invalid/empty lists start at zero.
 */
int browser_scroll_first_visible(int first, int selected, int entries, int rows, bool edge);

/** Move the selection up (-1) or down (+1). Fast edge scrolling moves a
 * full viewport; centered mode retains the original ten-entry jump.
 * Wrapping is independent of the scrolling mode.
 */
browser_scroll_t browser_scroll_move(browser_scroll_t state, int entries, int rows,
                                     int direction, bool fast, bool edge, bool wrap);

#endif
