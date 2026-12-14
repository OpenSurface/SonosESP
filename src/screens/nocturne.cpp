#include "nocturne.h"

void nocMakeInert(lv_obj_t* root) {
    if (!root) return;
    lv_obj_set_clickable(root, false);
    lv_obj_set_scrollable(root, false);
    uint32_t n = lv_obj_get_child_count(root);
    for (uint32_t i = 0; i < n; i++) nocMakeInert(lv_obj_get_child(root, i));
}
