// Every library call Lites knows. X(lites name, C function, argument types, result type)
// Types: n number, b bool, s text, i image, p color/pixel, l list, m map, v nothing
#define BUILTINS(X) \
 X("", rt_error_div, "", 'v') X("", rt_error_depth, "", 'v') X("", rt_mod, "nn", 'n') \
 X("", rt_num_text, "n", 's') X("", rt_bool_text, "b", 's') X("", rt_pixel_text, "p", 's') X("", rt_image_text, "i", 's') X("", rt_list_text, "l", 's') X("", rt_map_text, "m", 's') \
 X("", rt_concat, "ss", 's') X("", rt_text_eq, "ss", 'b') X("", rt_print, "s", 'v') \
 X("", rt_game_running, "", 'b') X("", rt_field, "pn", 'n') X("", rt_set_field, "pnn", 'p') \
 X("", rt_dbg_start, "s", 'v') X("", rt_dbg_line, "nn", 'v') \
 X("color.rgb", rt_rgb, "nnn", 'p') X("color.rgba", rt_rgba, "nnnn", 'p') \
 X("image.load", rt_image_load, "s", 'i') X("image.save", rt_image_save, "is", 'v') \
 X("image.create", rt_image_create, "nn", 'i') X("canvas.create", rt_image_create, "nn", 'i') \
 X("image.free", rt_image_free, "i", 'v') X("image.copy", rt_image_copy, "i", 'i') \
 X("image.width", rt_image_width, "i", 'n') X("image.height", rt_image_height, "i", 'n') \
 X("image.pixel.get", rt_pixel_get, "inn", 'p') X("image.pixel.set", rt_pixel_set, "innp", 'v') \
 X("image.channel.get", rt_channel_get, "inns", 'n') X("image.channel.set", rt_channel_set, "innsn", 'v') \
 X("image.crop", rt_crop, "innnn", 'i') X("image.resize", rt_resize, "inn", 'i') \
 X("image.rotate", rt_rotate, "in", 'i') X("image.flip", rt_flip, "is", 'i') \
 X("image.filter.grayscale", rt_gray, "i", 'i') X("image.filter.invert", rt_invert, "i", 'i') \
 X("image.filter.sepia", rt_sepia, "i", 'i') X("image.filter.blur", rt_blur, "in", 'i') \
 X("image.filter.edge", rt_edge, "i", 'i') X("image.filter.brightness", rt_brightness, "in", 'i') \
 X("image.filter.apply", rt_apply, "is", 'v') \
 X("image.compare", rt_compare, "ii", 'n') X("image.difference", rt_difference, "ii", 'i') \
 X("canvas.clear", rt_clear, "ip", 'v') X("canvas.present", rt_present, "i", 'v') \
 X("draw.rect", rt_rect, "innnnp", 'v') X("draw.circle", rt_circle, "innnp", 'v') \
 X("draw.line", rt_line, "innnnp", 'v') X("draw.image", rt_draw_image, "iinn", 'v') \
 X("draw.text", rt_text, "isnn", 'v') X("draw.text", rt_text_color, "isnnp", 'v') \
 X("game.create", rt_game_create, "s", 'v') X("game.quit", rt_quit, "", 'v') X("game.delta", rt_delta, "", 'n') \
 X("window.create", rt_window_create, "snn", 'v') X("window.update", rt_window_update, "", 'v') \
 X("input.update", rt_input_update, "", 'v') X("input.key", rt_key, "s", 'b') \
 X("input.mouse.x", rt_mouse_x, "", 'n') X("input.mouse.y", rt_mouse_y, "", 'n') X("input.mouse.down", rt_mouse_down, "", 'b') \
 X("input.read", rt_read, "s", 's') \
 X("math.sqrt", rt_sqrt, "n", 'n') X("math.abs", rt_abs, "n", 'n') X("math.floor", rt_floor, "n", 'n') \
 X("math.sin", rt_sin, "n", 'n') X("math.cos", rt_cos, "n", 'n') X("math.min", rt_min, "nn", 'n') X("math.max", rt_max, "nn", 'n') \
 X("math.random", rt_random, "nn", 'n') X("math.seed", rt_seed, "n", 'v') \
 X("math.round", rt_roundn, "n", 'n') X("math.ceil", rt_ceil, "n", 'n') X("math.clamp", rt_clamp, "nnn", 'n') \
 X("math.sign", rt_sign, "n", 'n') X("math.lerp", rt_lerp, "nnn", 'n') X("math.log", rt_log, "n", 'n') \
 X("math.tan", rt_tan, "n", 'n') X("math.atan2", rt_atan2, "nn", 'n') X("math.pi", rt_pi, "", 'n') \
 X("text.length", rt_length, "s", 'n') X("text.number", rt_to_number, "s", 'n') \
 X("text.upper", rt_upper, "s", 's') X("text.lower", rt_lower, "s", 's') X("text.trim", rt_trim, "s", 's') \
 X("text.contains", rt_contains, "ss", 'b') X("text.starts", rt_starts, "ss", 'b') X("text.ends", rt_ends, "ss", 'b') \
 X("text.replace", rt_replace, "sss", 's') X("text.at", rt_text_at, "sn", 's') X("text.index", rt_index, "ss", 'n') \
 X("text.repeat", rt_repeat, "sn", 's') X("text.from", rt_num_text, "n", 's') X("text.bool", rt_bool_text, "b", 's') \
 X("text.split", rt_text_split, "ss", 'l') X("text.join", rt_text_join, "ls", 's') \
 X("time.now", rt_now, "", 'n') X("time.sleep", rt_sleep, "n", 'v') X("time.millis", rt_millis, "", 'n') \
 X("folder", rt_folder, "s", 's') X("file.read", rt_file_read, "s", 's') X("file.write", rt_file_write, "ss", 'v') X("file.exists", rt_file_exists, "s", 'b') \
 X("file.copy", rt_file_copy, "ss", 'b') X("file.move", rt_file_move, "ss", 'b') \
 X("folder.create", rt_folder_create, "s", 'b') X("folder.exists", rt_folder_exists, "s", 'b') X("folder.remove", rt_folder_remove, "s", 'b') \
 X("file.append", rt_file_append, "ss", 'v') X("file.delete", rt_file_delete, "s", 'v') X("file.size", rt_file_size, "s", 'n') \
 X("system.env", rt_env, "s", 's') \
 X("sound.tone", rt_sound_tone, "nn", 'v') X("sound.play", rt_sound_play, "s", 'v') \
 X("draw.round_rect", rt_round, "innnnnp", 'v') X("draw.text", rt_text_big, "isnnpn", 'v') \
 X("input.pressed", rt_pressed, "s", 'b') X("input.mouse.clicked", rt_clicked, "", 'b') X("window.fullscreen", rt_fullscreen, "", 'v') \
 X("math.pow", rt_pow, "nn", 'n') X("text.slice", rt_slice, "snn", 's') \
 X("list.create", rt_list_create, "", 'l') \
 X("list.length", rt_list_length, "l", 'n') \
 X("list.push.number", rt_list_push_number, "ln", 'v') \
 X("list.push.text", rt_list_push_text, "ls", 'v') \
 X("list.get.number", rt_list_get_number, "ln", 'n') \
 X("list.get.text", rt_list_get_text, "ln", 's') \
 X("list.set.number", rt_list_set_number, "lnn", 'v') \
 X("list.set.text", rt_list_set_text, "lns", 'v') \
 X("list.insert.number", rt_list_insert_number, "lnn", 'v') \
 X("list.insert.text", rt_list_insert_text, "lns", 'v') \
 X("list.pop.number", rt_list_pop_number, "l", 'n') \
 X("list.pop.text", rt_list_pop_text, "l", 's') \
 X("list.remove", rt_list_remove, "ln", 'v') \
 X("list.clear", rt_list_clear, "l", 'v') \
 X("list.free", rt_list_free, "l", 'v') \
 X("list.clone", rt_list_clone, "l", 'l') \
 X("list.reverse", rt_list_reverse, "l", 'v') \
 X("list.contains.number", rt_list_contains_number, "ln", 'b') \
 X("list.contains.text", rt_list_contains_text, "ls", 'b') \
 X("list.contains.bool", rt_list_contains_bool, "lb", 'b') \
 X("list.index.number", rt_list_index_number, "ln", 'n') \
 X("list.index.text", rt_list_index_text, "ls", 'n') \
 X("list.sort.number", rt_list_sort_number, "l", 'v') \
 X("list.sort.text", rt_list_sort_text, "l", 'v') \
 X("list.push.bool", rt_list_push_bool, "lb", 'v') \
 X("list.get.bool", rt_list_get_bool, "ln", 'b') \
 X("list.set.bool", rt_list_set_bool, "lnb", 'v') \
 X("list.pop.bool", rt_list_pop_bool, "l", 'b') \
 X("array.push.bool", rt_list_push_bool, "lb", 'v') \
 X("array.get.bool", rt_list_get_bool, "ln", 'b') \
 X("array.set.bool", rt_list_set_bool, "lnb", 'v') \
 X("array.pop.bool", rt_list_pop_bool, "l", 'b') \
 X("list.reserve", rt_list_reserve, "ln", 'v') \
 X("list.capacity", rt_list_capacity, "l", 'n') \
 X("map.create", rt_map_create, "", 'm') \
 X("map.length", rt_map_length, "m", 'n') \
 X("map.has", rt_map_has, "ms", 'b') \
 X("map.set.number", rt_map_set_number, "msn", 'v') \
 X("map.set.text", rt_map_set_text, "mss", 'v') \
 X("map.set.bool", rt_map_set_bool, "msb", 'v') \
 X("map.get.number", rt_map_get_number, "ms", 'n') \
 X("map.get.text", rt_map_get_text, "ms", 's') \
 X("map.get.bool", rt_map_get_bool, "ms", 'b') \
 X("map.keys", rt_map_keys, "m", 'l') \
 X("map.values.number", rt_map_values_number, "m", 'l') \
 X("map.values.text", rt_map_values_text, "m", 'l') \
 X("map.values.bool", rt_map_values_bool, "m", 'l') \
 X("map.remove", rt_map_remove, "ms", 'b') \
 X("map.clear", rt_map_clear, "m", 'v') \
 X("map.free", rt_map_free, "m", 'v') \
 X("array.create", rt_list_create, "", 'l') \
 X("array.length", rt_list_length, "l", 'n') \
 X("array.push.number", rt_list_push_number, "ln", 'v') \
 X("array.push.text", rt_list_push_text, "ls", 'v') \
 X("array.get.number", rt_list_get_number, "ln", 'n') \
 X("array.get.text", rt_list_get_text, "ln", 's') \
 X("array.set.number", rt_list_set_number, "lnn", 'v') \
 X("array.set.text", rt_list_set_text, "lns", 'v') \
 X("array.insert.number", rt_list_insert_number, "lnn", 'v') \
 X("array.insert.text", rt_list_insert_text, "lns", 'v') \
 X("array.pop.number", rt_list_pop_number, "l", 'n') \
 X("array.pop.text", rt_list_pop_text, "l", 's') \
 X("array.remove", rt_list_remove, "ln", 'v') \
 X("array.clear", rt_list_clear, "l", 'v') \
 X("bit.and", rt_bit_and, "nn", 'n') \
 X("bit.or", rt_bit_or, "nn", 'n') \
 X("bit.xor", rt_bit_xor, "nn", 'n') \
 X("bit.not", rt_bit_not, "n", 'n') \
 X("bit.shift_left", rt_bit_shift_left, "nn", 'n') \
 X("bit.shift_right", rt_bit_shift_right, "nn", 'n') \
 X("bit.test", rt_bit_test, "nn", 'b') \
 X("test.expect", rt_expect, "bs", 'v')
