#include <stdint.h>
#include "browser_scroll.h"

static int clamp(int value, int low, int high) {
    if (value < low) return low;
    if (value > high) return high;
    return value;
}

int browser_scroll_first_visible(int first, int selected, int entries, int rows, bool edge) {
    if (entries <= 0 || rows <= 0 || entries <= rows) return 0;
    selected = clamp(selected, 0, entries - 1);
    int last_first = entries - rows;
    if (!edge) return clamp(selected - rows / 2, 0, last_first);

    first = clamp(first, 0, last_first);
    if (selected < first) first = selected;
    else if (selected - first >= rows) first = selected - rows + 1;
    return first;
}

browser_scroll_t browser_scroll_move(browser_scroll_t state, int entries, int rows,
                                     int direction, bool fast, bool edge, bool wrap) {
    if (entries <= 0 || rows <= 0) return (browser_scroll_t) { -1, 0 };
    state.selected = clamp(state.selected, 0, entries - 1);
    state.first_visible = browser_scroll_first_visible(
        state.first_visible, state.selected, entries, rows, edge);
    if (!direction) return state;
    direction = direction < 0 ? -1 : 1;

    // A short list has only one page. Fast scrolling jumps to its end/start
    // rather than moving by an arbitrary remainder when wrap is enabled.
    if (edge && fast && entries <= rows) {
        int end = direction > 0 ? entries - 1 : 0;
        state.selected = wrap && state.selected == end ? entries - 1 - end : end;
        return state;
    }

    int step = fast ? (edge ? rows : 10) : 1;
    int64_t target = (int64_t) state.selected + direction * (int64_t) step;
    bool crossed = target < 0 || target >= entries;
    if (wrap) {
        target = (target % entries + entries) % entries;
    } else {
        if (target < 0) target = 0;
        if (target >= entries) target = entries - 1;
    }
    state.selected = (int) target;

    if (edge && fast) {
        int last_first = entries - rows;
        if (wrap && crossed) {
            state.first_visible = direction > 0 ? 0 : last_first;
        } else {
            int64_t first = (int64_t) state.first_visible + direction * (int64_t) rows;
            if (first < 0) first = 0;
            if (first > last_first) first = last_first;
            state.first_visible = (int) first;
        }
    }
    state.first_visible = browser_scroll_first_visible(
        state.first_visible, state.selected, entries, rows, edge);
    return state;
}
