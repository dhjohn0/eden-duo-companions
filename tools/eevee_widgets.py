# SPDX-License-Identifier: GPL-3.0-or-later
"""Expand the Eevee package's authoring components into runtime widgets."""

from copy import deepcopy


TRANSPARENT = "#00000000"
TAB_TEXT = "#FFF8EF"
TAB_LABEL = {
    "align": "center", "text_scale": 4, "color": TAB_TEXT,
    "max_lines": 1, "fit_text": True, "text_min_scale": 3,
}
MENU_ROW = {
    "align": "center", "text_scale": 5, "bg": "#FFFFFF",
    "color": "#253F35", "border": 0,
}


def tap_rect(rect, **fields):
    return dict(type="rect", rect=rect, bg=TRANSPARENT, color=TRANSPARENT, frame=0, **fields)


def navigation(page_id, component, tabs, canvas_width, canvas_height, actions, page_binds):
    parent = component.get("parent")
    selected = parent or page_id
    leave = component.get("leave")
    tab_actions = {}
    selected_tab = next((tab for tab in tabs if tab["page"] == selected), None)
    if selected_tab is None:
        raise ValueError(f"{page_id}: navigation can't select unknown tab {selected}")
    theme = selected_tab.get("style", selected)
    if parent:
        theme += ".light"

    top = 950
    background = {"type": "image", "rect": [0, 0, canvas_width, top + 2],
                  "src": f"module:eevee-page:{theme}"}
    widgets = [{"type": "image", "rect": [0, top + 2, canvas_width, canvas_height - top - 2],
                "src": "module:eevee-environment:343735,454946,303534", "src_bind": "eevee.environment"}]
    first_center, last_center = 212, canvas_width - 118
    intervals = max(len(tabs) - 1, 1)
    available_pitch = (last_center - first_center) // intervals
    pitch = min(available_pitch, 182)
    if pitch < available_pitch:
        first_center = (canvas_width - (len(tabs) - 1) * pitch) // 2
    tab_width = min(237, pitch + 55)
    hit_width = min(156, pitch - 26)
    if tab_width < 100 or hit_width <= 0:
        raise ValueError("Too many navigation tabs for the Eevee footer")

    for index, tab in sorted(enumerate(tabs, 1), key=lambda entry: entry[1]["page"] == selected):
        target = tab["page"]
        action = f"open_{target}"
        if leave:
            action = f"{page_id}_to_{target}"
            actions[action] = {"kind": "module", "action": leave["action"], "argument": index}
        tab_actions[target] = action
        center = first_center + (index - 1) * pitch
        left = max(0, min(center - tab_width // 2, canvas_width - tab_width))
        front = target == selected and not parent
        height = 106 if front else 99 if target == parent else 92
        anchor = left + 1 if front else 0
        style = tab.get("style", target)
        widgets.extend([
            {"type": "image", "rect": [0 if front else left, top, canvas_width if front else tab_width, height],
             "src": f"module:eevee-folder:{tab_width},{height},{style},{anchor}"},
            {"type": "label", "rect": [center, top + 36, hit_width, 0], "text": tab["label"],
             "wrap_width": hit_width, **TAB_LABEL},
            tap_rect([center - hit_width // 2, top + 16, hit_width, 84],
                     id=f"open_{target}", on_tap=action),
        ])

    if leave:
        page_binds.extend(
            {"point": leave["destination_bind"], "equals": index, "when_equal": {"page": tab["page"]}}
            for index, tab in enumerate(tabs, 1)
        )
    if parent:
        close_x, close_y, close_w, close_h = 34, top + 27, 82, 84
        icon_size = 38
        widgets.extend([
            {"type": "image", "rect": [0, top, canvas_width, 106],
             "src": f"module:eevee-folder:150,106,{theme},1"},
            {"type": "image", "rect": [close_x + (close_w - icon_size) // 2,
                                       close_y + (close_h - icon_size) // 2, icon_size, icon_size],
             "src": "module:eevee-folder-close", "tint": TAB_TEXT},
            tap_rect([close_x, close_y, close_w, close_h],
                     id=f"close_{page_id}", on_tap=component.get("close_action", tab_actions[parent])),
        ])
    return background, widgets


def context_menu(component, anchor, canvas_width, canvas_height):
    menu_id = component["id"]
    items = component["items"]
    if not items:
        raise ValueError(f"{menu_id}: a context menu needs at least one item")
    body_width, pointer, gap = 368, 22, 12
    inset_y, row_height, row_gap = 10, 87, 10
    body_height = 2 * inset_y + len(items) * row_height + (len(items) - 1) * row_gap
    width = body_width + pointer
    if width > canvas_width or body_height > canvas_height:
        raise ValueError(f"{menu_id}: context menu is larger than the canvas")

    widgets = [{"type": "rect", "rect": [0, 0, canvas_width, canvas_height],
                "bg": "#240D1711", "color": TRANSPARENT, "frame": 0,
                "need_bind": f"{menu_id}_open", "on_tap": component["dismiss"]}]
    if component.get("shared_backdrop"):
        widgets = []
    offset = {"y_bind": anchor["y_bind"]} if "y_bind" in anchor else {}
    left, top, anchor_width, anchor_height = anchor["rect"]
    cols = anchor.get("repeat_cols", 1)
    for index in range(anchor.get("repeat", 1)):
        trigger_x = left + (index % cols) * anchor.get("repeat_dx", 0)
        trigger_y = top + (index // cols) * anchor.get("repeat_row_dy", anchor.get("repeat_dy", 0))
        points_right = trigger_x > canvas_width // 2
        x = trigger_x - width - gap if points_right else trigger_x + anchor_width + gap
        x = max(0, min(canvas_width - width, x))
        y = trigger_y + anchor_height // 2 - body_height // 2
        y = max(0, min(canvas_height - body_height, y))
        body_x = x if points_right else x + pointer
        visible = f"{menu_id}_anchor_{index}"
        direction = "right" if points_right else "left"
        widgets.extend([
            {"type": "image", "rect": [x, y, width, body_height], "need_bind": visible,
             "src": f"module:eevee-popup:{body_width},{body_height},{pointer},{direction}", **offset},
            tap_rect([body_x, y, body_width, body_height], tap_block=True, need_bind=visible, **offset),
        ])
        row_y = y + inset_y
        for row, item in enumerate(items):
            if row:
                widgets.append({"type": "rect", "rect": [body_x + 20, row_y - row_gap // 2 - 1, body_width - 40, 2],
                                "bg": "#CBD9D2", "color": "#CBD9D2", "frame": 0, "need_bind": visible, **offset})
            widgets.append({"type": "button", "rect": [body_x + 12, row_y, body_width - 24, row_height],
                            "id": f"{menu_id}_{index}_{row}", "text": item.get("text", ""),
                            "on_tap": item["action"], "need_bind": visible, **MENU_ROW, **offset})
            if "bind_text" in item:
                widgets.append({"type": "label", "rect": [body_x + body_width // 2, row_y + 21,
                                                            body_width - 28, 0],
                                "bind_text": item["bind_text"], "need_bind": visible,
                                "align": "center", "text_scale": MENU_ROW["text_scale"],
                                "color": MENU_ROW["color"], **offset})
            row_y += row_height + row_gap
    return widgets


MOVE_TYPE_ICON_PREFIX = "romfs:/bin/app/status/bin/status_info_01.arc#timg/__Combined.bntx#typeIcon_"
MOVE_TYPE_ICON_SUFFIXES = (
    "00_normal_00^q", "01_kakutou_00^t", "02_hikou_00^t",
    "03_doku_00^t", "04_jimen_00^t", "05_iwa_00^t",
    "06_mushi_00^t", "07_ghost_00^t", "08_hagane_00^t",
    "09_honoo_00^t", "10_mizu_00^t", "11_kusa_00^t",
    "12_denki_00^t", "13_esper_00^t", "14_koori_00^t",
    "15_dragon_00^t", "16_aku_00^t", "17_yousei_00^t",
)


def move_type_icons(rect, binding, **fields):
    return [
        {"type": "image", "rect": rect, "src": MOVE_TYPE_ICON_PREFIX + suffix,
          "need_bind": binding.replace("{type}", str(move_type)), **fields}
        for move_type, suffix in enumerate(MOVE_TYPE_ICON_SUFFIXES)
    ]


def info_box_title(rect, bind, *, color, inset=40, top=35, text_scale=8,
                   text_min_scale=5, **visibility):
    x, y, width, _ = rect
    return {"type": "label", "rect": [x + inset, y + top, width, 0],
            "bind_text": bind, "color": color, "text_scale": text_scale,
            "text_min_scale": text_min_scale, "fit_text": True, "max_lines": 1,
            "wrap_width": width, **visibility}


def move_details(component):
    """Render the details body, with an optional header and full-card action."""
    left, top, width, height = component["rect"]
    columns = component.get("columns", 1)
    gap = component.get("gap", 0)
    show_header = component.get("show_header", False)
    widgets = []
    compact = show_header and width < 500

    for index in range(component.get("slots", 1)):
        first_widget = len(widgets)
        x = left + (index % columns) * (width + gap)
        y = top + (index // columns) * (height + gap)
        prefix = component["bind"]
        suffix = f"_{index}" if "slots" in component else ""

        def bind(field):
            return f"{prefix}_{field}{suffix}"

        visible = component.get("visible", bind("present"))
        dark = "#24342D"
        header_name_x = 54 if compact else 70
        pp_width = 82 if compact else 100
        pp_left = width - (39 if compact else 58)
        stat_width = (width - 40) // 3 if compact else 156
        stat_offsets = (0, stat_width, stat_width * 2) if compact else (0, 185, 362)

        def label(rect, scale, **fields):
            return {"type": "label", "rect": rect, "align": "left", "text_scale": scale,
                    "color": dark, "wrap_width": rect[2], "max_lines": 1,
                    "fit_text": True, "text_min_scale": 2, "need_bind": visible, **fields}

        if show_header:
            rect = [x, y, width, height]
            usable = bind("usable")
            widgets.extend([
                *([{"type": "image", "rect": rect, "src": "module:eevee-details:move-card:empty",
                    "hide_bind": visible}] if component.get("show_empty", True) else []),
                {"type": "image", "rect": rect, "src_bind": bind("card"), "src_hold": False,
                 "need_bind": visible},
                *move_type_icons([x + 10, y + 15, 38, 38] if compact else [x + 13, y + 13, 50, 50],
                                 bind("type_icon_{type}")),
                info_box_title([x, y, width - (152 if compact else 238), 0], bind("name"),
                               color=dark, inset=header_name_x, top=22, align="left",
                               text_scale=5 if compact else 6, text_min_scale=2, need_bind=visible),
                {**label([x + pp_left, y + 27, pp_width, 0], 3 if compact else 4, bind_text=bind("pp")),
                 "align": "center", "color": "#F3F8EE"},
            ])
            body_x, body_y, body_width = x + 20, y + 91, width - 40
            animation = {}
        else:
            body_x, body_y, body_width = x, y, width
            animation = {"anim": {"bind": visible, "from": "fade", "ms": 280,
                                  "easing": "ease_out"}}

        for offset, heading in zip(stat_offsets, ("Category", "Power", "Accuracy")):
            widgets.append(label([body_x + offset, body_y, stat_width, 0], 4, text=heading))
        for category in range(3):
            widgets.append({"type": "image", "rect": [body_x + 9, body_y + 41, 44, 44],
                            "src": f"module:eevee-category:{category}",
                            "need_bind": bind(f"category_{category}"), **animation})
        for offset, field in zip(stat_offsets[1:], ("power", "accuracy")):
            widgets.append(label([body_x + offset, body_y + 43, stat_width, 0], 6,
                                 bind_text=bind(field), **animation))
        widgets.append({"type": "rect", "rect": [body_x, body_y + 104, body_width, 2],
                        "bg": "#758A79", "color": "#758A79", "frame": 0,
                        "need_bind": visible, **animation})
        description = label([body_x, body_y + 127, body_width - 6, 0],
                            3 if compact else 4 if show_header else 5,
                            bind_text=bind("description"), **animation)
        description.update(max_lines=6 if compact or not show_header else 5, fit_text=False)
        widgets.append(description)

        if "action" in component:
            widgets.append(tap_rect(rect, id=f"{component.get('id_prefix', component['action'])}{suffix}",
                                    on_tap=f"{component['action']}{suffix}", need_bind=usable))
        for widget in widgets[first_widget:]:
            if "anim" in component:
                widget["anim"] = component["anim"]
    return widgets


def party_status_pills(component):
    x, y, width, height = component["rect"]
    repeat = {key: value for key, value in component.items() if key.startswith("repeat")}
    statuses = (
        ("Paralyzed", "#7D5311", "#E4B54A"),
        ("Asleep", "#535C79", "#A9B5DB"),
        ("Frozen", "#255C76", "#82C8E9"),
        ("Burned", "#9F3E2D", "#F39A7D"),
        ("Poisoned", "#70428D", "#C69BDA"),
        ("Fainted", "#694048", "#BE8B95"),
    )
    widgets = []
    for status, (label, color, outline) in enumerate(statuses, 1):
        binding = component.get("bind", "party_status_{status}_{i}").replace("{status}", str(status))
        widgets.extend([
            {"type": "button", "rect": component["rect"], "pill": True, "border": 0,
             "bg": outline, "color": outline, "need_bind": binding, **repeat},
            {"type": "button", "rect": [x + 2, y + 2, width - 4, height - 4],
             "pill": True, "border": 0, "bg": color, "color": color, "need_bind": binding, **repeat},
            {"type": "label", "rect": [x + width // 2, y + 5, width - 12, height],
             "text": label, "align": "center", "text_scale": 3, "color": "#FFF8EF",
             "need_bind": binding, **repeat},
        ])
    return widgets


# Pokémon card parts are relative to the first card's top-left corner.
POKEMON_CARD_LAYOUTS = {
    "horizontal": {
        "size": (530, 232), "columns": 2, "pitch": (556, 264),
        "sprite": (15, 21, 208, 168), "status": (43, 183, 152, 29),
        "name": (222, 46, 237, 0), "level": (222, 111, 148, 0),
        "divider": (222, 93, 270, 2), "gender": (468, 110, 24, 29),
        "hp_bar": (222, 162, 169, 22), "hp_text": (492, 159, 93, 0),
        "empty_name": (265, 93, 430, 0), "name_scale": 6, "level_scale": 5,
        "name_align": "left", "hp_align": "right", "art_suffix": "",
    },
    "vertical": {
        "size": (184, 274), "columns": 6, "pitch": (198, 0),
        "sprite": (22, 13, 140, 114), "status": (23, 186, 138, 27),
        "name": (92, 129, 159, 0), "level": (21, 158, 106, 0),
        "divider": (18, 152, 148, 2), "gender": (143, 159, 16, 19),
        "hp_bar": (18, 224, 148, 16), "hp_text": (92, 245, 146, 0),
        "empty_name": (92, 118, 160, 0), "name_scale": 4, "level_scale": 4,
        "name_align": "center", "hp_align": "center", "art_suffix": "-vertical",
    },
}


def pokemon_cards(component):
    layout = POKEMON_CARD_LAYOUTS[component.get("layout", "horizontal")]
    left, top = component["origin"]
    width, height = layout["size"]
    pitch_x, pitch_y = layout["pitch"]
    repeat = {"repeat": component.get("slots", 6), "repeat_cols": layout["columns"],
              "repeat_dx": component.get("pitch_x", pitch_x),
              "repeat_row_dy": pitch_y}
    art = "module:eevee-party:"
    suffix = layout["art_suffix"]
    bindings = component.get("bind", "party")
    gender_src = "romfs:/bin/app/status/bin/status_info_00.arc#timg/__Combined.bntx#"
    dark = "#24372B"

    def bind(field):
        return f"{bindings}_{field}_{{i}}"

    def rect(part):
        x, y, w, h = layout[part]
        return [left + x, top + y, w, h]

    present = bind("max_hp")
    empty = bind("empty")
    bounds = [left, top, width, height]

    def label(part, field, scale, color, align="left", visible=present):
        return {"type": "label", "rect": rect(part), "text_scale": scale, "color": color,
                "align": align, "wrap_width": layout[part][2], "max_lines": 1,
                "fit_text": True, "text_min_scale": 2, "bind_text": bind(field),
                "need_bind": visible, **repeat}

    widgets = [
        {"type": "image", "rect": bounds, "src": art + "card" + suffix,
         "need_bind": present, **repeat},
        {"type": "image", "rect": bounds, "src": art + "card-fainted" + suffix,
         "need_bind": bind("status_6"), **repeat},
        {"type": "image", "rect": bounds, "src": art + "empty" + suffix,
         "tint": "#514D41", "need_bind": empty, **repeat},
        label("empty_name", "name", 5, "#D2CABB", "center", empty),
        {"type": "image", "rect": rect("sprite"), "src_bind": bind("icon"),
         "need_bind": present, "src_hold": False,
         "tint_bind": bind("status_6"), "tint_colors": ["#FFFFFFFF", "#FF777777"], **repeat},
        *party_status_pills({"rect": rect("status"), "bind": bind("status_{status}"), **repeat}),
        label("name", "name", layout["name_scale"], dark, layout["name_align"]),
        {"type": "rect", "rect": rect("divider"), "bg": "#5BA9A2", "color": "#5BA9A2",
         "frame": 0, "need_bind": present, **repeat},
        label("level", "level", layout["level_scale"], "#236477"),
        {"type": "image", "rect": rect("gender"), "src": gender_src + "icon_osu_00^u",
         "need_bind": bind("gender_male"), **repeat},
        {"type": "image", "rect": rect("gender"), "src": gender_src + "icon_mesu_00^u",
         "need_bind": bind("gender_female"), **repeat},
        {"type": "image", "rect": rect("hp_bar"), "src_bind": bind("hp_bar"),
         "src_hold": False, "need_bind": present, **repeat},
        label("hp_text", "hp_text", 4, dark, layout["hp_align"]),
    ]
    if component.get("follower"):
        widgets.append({"type": "image", "rect": [left + 462, top + 41, 36, 36],
                        "src": art + "follower-star", "need_bind": bind("follower"), **repeat})
    if "disabled_bind" in component:
        widgets.append({"type": "image", "rect": bounds, "src": art + "empty" + suffix,
                        "tint": "#90515E56", "need_bind": component["disabled_bind"], **repeat})
    if "on_tap" in component:
        widgets.append(tap_rect(bounds, id=component["id"], on_tap=component["on_tap"],
                                need_bind=component.get("enabled_bind", present), **repeat))
    for widget in widgets:
        for field in ("anim", "hide_bind"):
            if field in component:
                widget[field] = component[field]
    return widgets


def battle_button(component):
    rect = component["rect"]
    x, y, size, _ = rect
    archive = "romfs:/bin/app/battle/bin/battle_command_00"
    image = f"{archive}.arc#timg/__Combined.bntx#battle_command_{component['icon']}_off_00^q"
    if component.get("smooth"):
        image = "module:eevee-battle:fight"
    text = f"{archive}_eng.arc#timg/__Combined.bntx#grpfont_battle_{component['icon']}Button_text_01^s"
    text_width = round(size * 0.82)
    text_height = round(text_width * 0.8)
    text_left = x + (size - text_width) // 2
    text_top = y + (size - text_height) // 2
    edge = size // 100
    widgets = [{"type": "image", "rect": rect, "src": image}]
    if label := component.get("label"):
        text_scale = size // 35
        lines = label.splitlines()
        top = y + size // 2 - size // 12 - (len(lines) - 1) * text_scale * 4
        for index, line in enumerate(lines):
            for dx, dy in ((-edge, 0), (edge, 0), (0, -edge), (0, edge), (0, 0)):
                widgets.append({"type": "label",
                                "rect": [x + size // 2 + dx, top + index * text_scale * 8 + dy, size, 0],
                                "text": line, "align": "center", "text_scale": text_scale,
                                "color": component["outline"] if dx or dy else "#FFFFFF"})
    else:
        for dx, dy in ((-edge, 0), (edge, 0), (0, -edge), (0, edge)):
            widgets.append({"type": "image", "rect": [text_left + dx, text_top + dy, text_width, text_height],
                            "src": text, "tint": component["outline"]})
        widgets.append({"type": "image", "rect": [text_left, text_top, text_width, text_height], "src": text})
    widgets.append(tap_rect(rect, id=f"battle_main_{component['icon']}", on_tap=component["action"]))
    if "need_bind" in component:
        for widget in widgets:
            widget["need_bind"] = component["need_bind"]
    return widgets


def battle_main(component):
    catch = component.get("catch", False)
    buttons = [
        dict(rect=[420, 276, 400, 400], icon="battle", outline="#81304C", smooth=not catch,
             action="open_wild_catch_throw" if catch else "open_battle_fight"),
        dict(rect=[219, 613, 200, 200], icon="run" if catch else "poke",
             outline="#225669" if catch else "#245522",
             action="catch_run" if catch else "open_battle_pokemon"),
        dict(rect=[821, 613, 200, 200], icon="bag", outline="#795010",
             action="open_wild_catch_bag" if catch else "open_battle_item"),
    ]
    if catch:
        buttons[0]["label"] = "Get\nReady"
    else:
        buttons.append(dict(rect=[94, 397, 160, 160], icon="back", outline="#613B79",
                            action="battle_command_back", need_bind="battle_second_choice"))
    widgets = [
        {"type": "label", "rect": [52, 45, 700, 0], "text": "Main Menu", "text_scale": 6,
         "color": "#FFF2E3"},
        *(widget for button in buttons for widget in battle_button(button)),
    ]
    if not catch:
        widgets.append({"type": "image", "rect": [488, 285, 264, 212],
                        "src_bind": "battle_active_icon", "src_hold": False,
                        "need_bind": "battle_active_visible", "y_bind": "battle_active_bounce"})
    return widgets


def map_encounter_list():
    widgets, scrolls = [], []
    for side, x in (("left", 67), ("right", 687)):
        scroll_id = f"map_encounters_{side}"
        visible = f"map.encounters.{side}"
        row_height = 76
        top = 272
        scrolls.append({
            "id": scroll_id, "rect": [x, top, 486, 805 - top], "row_h": row_height,
            "show_bind": visible, "count_bind": visible,
            "reset_bind": "map.encounters.place", "bar_w": 7,
            "bar": "#526652", "bar_track": "#253B2920",
        })
        row = {"repeat": 200, "repeat_bind": visible,
               "repeat_dy": row_height, "scroll": scroll_id}
        dim = "map.encounters.dim.{i}"
        label = {"type": "label", "rect": [x + 94, top + 23, 374, 0],
                 "text_scale": 4, "max_lines": 1, "align": "left",
                 "bind_text": "map.encounters.name.{i}", **row}
        widgets.extend([
            {"type": "rect", "rect": [x, top + row_height - 2, 468, 1],
             "bg": "#28495940", "frame": 0, **row},
            {"type": "image", "rect": [x, top - 6, 88, 88],
             "src_bind": "map.encounters.icon.{i}", "src_hold": False,
             "tint_bind": dim, "tint_colors": ["#FFFFFFFF", "#80FFFFFF"], **row},
            {**label, "color": "#263820", "hide_bind": dim},
            {**label, "color": "#657363", "need_bind": dim},
        ])
    return widgets, scrolls


def bag_scroll():
    return {"id": "bag_items", "rect": [508, 84, 675, 793], "count_bind": "bag_count",
            "row_h": 94, "reset_bind": "bag_pocket", "bar": "#F3F8EE",
            "bar_track": "#647178", "bar_w": 9}


def bag_inventory(actions, canvas_width, canvas_height, battle=False, catch=False):
    pockets = (
        (122, "Medicine Pocket"), (123, "TM Case"), (125, "Power-Up Pocket"),
        (124, "Candy Jar"), (127, "Catching Pocket"), (128, "Battle Pocket"),
        (79, "General"),
    )
    icons = "module:eevee-ball:"
    move_row = "module:eevee-details:move-row:"
    widgets = []

    def label(rect, scale, color="#203B31", align="left", **fields):
        return {"type": "label", "rect": rect, "align": align, "text_scale": scale,
                "color": color, "wrap_width": rect[2], "max_lines": 1,
                "fit_text": True, "text_min_scale": 2, **fields}

    surfaces, wells, controls = [], [], []
    chooser = "battle_bag_select" if battle else "bag_select"
    displayed_pockets = (4,) if catch else (0, 5) if battle else range(len(pockets))
    for row_index, pocket in enumerate(displayed_pockets):
        icon, name = pockets[pocket]
        action = f"{chooser}_{pocket}"
        selected = f"bag_selected_{pocket}"
        anchor = f"bag_pocket_row_{pocket}"
        actions[action] = {"kind": "module", "action": chooser, "argument": pocket}
        y = 82 + row_index * 112
        rect = [32, y, 433, 91]
        surfaces.append({"type": "image", "id": anchor, "rect": rect,
                         "src": "module:eevee-bag-pocket", "hide_bind": selected})
        wells.append({
            "type": "image", "rect": [32, 58, 1176, 845],
            "src": f"module:eevee-bag-well:{row_index}", "need_bind": selected,
            "anim": {"bind": selected, "from": f"widget:{anchor}", "ms": 250,
                     "easing": "ease_out", "box": True},
        })
        controls.extend([
            {"type": "image", "rect": [49, y + 18, 55, 55],
             "src": f"{icons}item_{icon:04d}^j"},
            label([111, y + 32, 337, 0], 4, text=name),
        ])
        if not catch:
            controls.append(tap_rect(rect, id=action, on_tap=action))

    widgets.extend(surfaces + wells + controls)
    row = {"repeat": 200, "repeat_bind": "bag_count", "repeat_dy": 94, "scroll": "bag_items"}
    widgets.extend([
        {"type": "rect", "rect": [1174, 84, 9, 793], "frame": 0, "bg": "#647178"},
        label([522, 111, 624, 0], 4, text="This pocket is empty.", need_bind="bag_empty"),
        label([522, 111, 624, 0], 4, text="Waiting for the game's inventory…",
              need_bind="bag_unavailable"),
    ])
    item_rect = [508, 84, 649, 80]
    widgets.extend([
        {"type": "image", "rect": item_rect, "src": move_row + "11", **row},
        {"type": "image", "rect": [525, 96, 56, 56], "src_bind": "bag_icon_{i}",
         "src_hold": False, **row},
        label([597, 111, 390, 0], 5, bind_text="bag_name_{i}", **row),
        label([1078, 112, 130, 0], 4, color="#F3F8EE", align="center",
              bind_text="bag_quantity_{i}", **row),
        {"type": "image", "rect": item_rect, "src": move_row + "shade",
         "need_bind": "bag_dimmed_{i}", **row},
    ])
    item_action = "catch_bag_item" if catch else "bag_item"
    for index in range(row["repeat"]):
        actions[f"{item_action}_{index}"] = {"kind": "module", "action": item_action, "argument": index}
    for name in ("bag_close", "bag_use", "bag_swap"):
        actions[name] = {"kind": "module", "action": name}
    widgets.append(tap_rect(item_rect, on_tap=f"{item_action}_{{i}}", **row))

    use = {"bind_text": "bag_menu_use_text", "action": "bag_use"}
    swap = {"text": "Swap", "action": "bag_swap"}
    anchor = {"rect": [640, 0, 0, 80], "y_bind": "bag_menu_y"}
    parent = "wild_catch_bag" if catch else "battle_item" if battle else "bag"
    detail_action = f"open_{parent}_details"
    actions[detail_action] = {"kind": "page", "page": f"{parent}_details"}
    details = {"text": "Details", "action": detail_action}
    menus = [("use", [use, details]), ("details", [details])]
    if catch:
        actions["catch_bag_apply"] = {"kind": "module", "action": "catch_bag_apply"}
        menus = [
            ("catch_switch", [{"text": "Switch", "action": "catch_bag_apply"}, details]),
            ("catch_use", [{"text": "Use", "action": "catch_bag_apply"}, details]),
            ("catch_details", [details]),
        ]
    elif not battle:
        menus.extend([("swap", [details, swap]), ("both", [use, details, swap])])
    for name, items in menus:
        widgets.extend(context_menu({"id": f"bag_menu_{name}", "items": items,
                                     "dismiss": "bag_close"}, anchor, canvas_width, canvas_height))

    return widgets


def bag_item_details(actions):
    visible = {"need_bind": "bag_detail_item"}
    widgets = [
        {"type": "image", "rect": [86, 116, 1068, 582],
         "src": "module:eevee-info-box:item", **visible},
        info_box_title([86, 116, 862, 0], "bag_detail_name", color="#382F20", **visible),
        {"type": "label", "rect": [1101, 159, 96, 0], "bind_text": "bag_detail_quantity",
         "align": "center", "color": "#F3F8EE", "text_scale": 5,
         "fit_text": True, "max_lines": 1, "wrap_width": 96, **visible},
        {"type": "image", "rect": [135, 347, 228, 228], "src_bind": "bag_detail_icon",
         "src_hold": False, **visible},
        {"type": "label", "rect": [420, 318, 670, 0], "bind_text": "bag_detail_description",
         "color": "#382F20", "text_scale": 6, "text_min_scale": 4, "fit_text": True,
         "max_lines": 7, "wrap_width": 670, **visible},
    ]
    widgets.append({"type": "image", "rect": [86, 116, 1068, 582],
                    "src_bind": "bag_detail_move_card", "src_hold": False, "need_bind": "bag_detail_tm"})
    move_widgets = move_details({"rect": [420, 318, 670, 340], "bind": "bag_detail_move", "visible": "bag_detail_tm"})
    for widget in move_widgets:
        widget.pop("anim", None)
    widgets.extend(move_widgets)
    widgets.extend(move_type_icons([110, 137, 72, 72], "bag_detail_move_type_icon_{type}"))
    widgets.extend([
        info_box_title([86, 116, 812, 0], "bag_detail_move_name", color="#382F20", inset=105,
                       text_scale=8, need_bind="bag_detail_tm"),
        {"type": "label", "rect": [1063, 151, 172, 0], "bind_text": "bag_detail_move_pp",
         "align": "center", "color": "#F3F8EE", "text_scale": 6,
         "fit_text": True, "max_lines": 1, "wrap_width": 172, "need_bind": "bag_detail_tm"},
        {"type": "image", "rect": [135, 347, 228, 228], "src_bind": "bag_detail_icon",
         "src_hold": False, "need_bind": "bag_detail_tm"},
    ])
    actions["bag_detail_apply"] = {"kind": "module", "action": "bag_detail_apply",
                                   "enabled_bind": "bag_detail_use"}
    widgets.extend([
        {"type": "button", "rect": [430, 817, 380, 90], "pill": True, "border": 0,
         "bg": "#6E4B1D", "color": "#6E4B1D", "on_tap": "bag_detail_apply", "need_bind": "bag_detail_use"},
        {"type": "label", "rect": [620, 843, 350, 0], "align": "center", "text_scale": 6,
         "color": "#FFF3C8", "bind_text": "bag_detail_use_text", "need_bind": "bag_detail_use"},
    ])
    return widgets


def bag_target_selector(actions, canvas_width, canvas_height, *, battle=False):
    for index in range(6):
        actions[f"bag_target_{index}"] = {"kind": "module", "action": "bag_target", "argument": index}

    active = []
    if battle:
        for index in range(2):
            actions[f"bag_active_target_{index}"] = {"kind": "module", "action": "bag_active_target",
                                                       "argument": index}
        active = pokemon_selector(
            canvas_width, canvas_height, visible="bag_choose_active", close="bag_close",
            title="Choose an active Pokémon", subtitle="bag_action_item", left=409,
            cards={"bind": "bag_active", "slots": 2, "pitch_x": 238, "id": "bag_active_pokemon_{i}",
                   "on_tap": "bag_active_target_{i}", "enabled_bind": "bag_active_enabled_{i}",
                   "disabled_bind": "bag_active_disabled_{i}"})

    actions["bag_move_back"] = {"kind": "module", "action": "bag_move_back"}
    for index in range(4):
        actions[f"bag_move_{index}"] = {"kind": "module", "action": "bag_move", "argument": index}
    move_sheet = "bag_choose_move"
    move_anim = {"bind": move_sheet, "group": "bag_move_sheet", "from": "bottom",
                 "ms": 280, "easing": "ease_out"}
    move_show = {"need_bind": move_sheet, "anim": move_anim}
    move_top = 168
    move_height = canvas_height - move_top + 2
    move_panel = [0, move_top, canvas_width, move_height]
    card_top, card_height, tm_gap = 254, 375, 20
    cards = {"columns": 2, "slots": 4, "bind": "bag_move", "show_header": True,
             "action": "bag_move", "show_empty": False, "anim": move_anim}
    return [
        {"type": "rect", "rect": [0, 0, canvas_width, canvas_height], "bg": "#560C1511",
         "color": TRANSPARENT, "frame": 0, "on_tap": "bag_move_back", "input_block": True,
         "need_bind": move_sheet, "anim": {"bind": move_sheet, "from": "fade", "ms": 230}},
        {"type": "image", "rect": move_panel, "src": "module:eevee-details:panel-selector",
         "tint": "#91AC9C", **move_show},
        {"type": "image", "rect": [3, move_top + 3, canvas_width - 6, move_height - 3],
         "src": "module:eevee-details:panel-selector", "tint": "#263D34", **move_show},
        tap_rect(move_panel, tap_block=True, **move_show),
        {"type": "label", "rect": [36, 198, 925, 0], "text_scale": 5, "color": TAB_TEXT,
         "max_lines": 1, "fit_text": True, "wrap_width": 925,
         "bind_text": "bag_move_prompt", **move_show},
        {"type": "button", "rect": [1143, 180, 60, 56], "pill": True, "border": 0,
         "bg": "#425F50", "color": "#425F50", "on_tap": "bag_move_back", **move_show},
        {"type": "image", "rect": [1160, 195, 26, 26], "src": "module:eevee-folder-close",
         "tint": TAB_TEXT, **move_show},
        {"type": "button", "rect": [978, 180, 154, 56], "pill": True, "border": 0,
         "text": "Skip move", "text_scale": 3, "bg": "#425F50", "color": TAB_TEXT,
         "on_tap": "bag_move_back", "need_bind": "bag_choose_level_move", "anim": move_anim},
        *move_details({**cards, "rect": [32, card_top, 576, card_height], "gap": 24}),
        *move_details({**cards, "rect": [32, card_top, 376, card_height], "gap": tm_gap,
                       "bind": "bag_tm_current", "id_prefix": "bag_tm_replace"}),
        *move_details({"rect": [824, card_top, 384, 2 * card_height + tm_gap], "bind": "bag_new_move",
                       "show_header": True, "show_empty": False, "anim": move_anim}),
        {"type": "label", "rect": [844, card_top + 2 * card_height + tm_gap - 52, 344, 0],
         "text": "New Move", "text_scale": 4, "color": "#24342D",
         "need_bind": "bag_new_move_present", "anim": move_anim},
        *pokemon_selector(
            canvas_width, canvas_height, visible="bag_choose_target", close="bag_close",
            title="Choose a Pokémon", subtitle="bag_action_item", candy_costs=not battle,
            cards={"id": "bag_pokemon_{i}", "on_tap": "bag_target_{i}",
                   "enabled_bind": "bag_target_{i}", "disabled_bind": "bag_target_disabled_{i}",
                   "hide_bind": "bag_target_sheet_hidden"}),
        *active,
    ]


def slide_up_sheet(canvas_width, canvas_height, *, visible, close, top):
    animation = {"bind": visible, "group": visible, "from": "bottom",
                 "ms": 280, "easing": "ease_out"}
    show = {"need_bind": visible, "anim": animation}
    height = canvas_height - top + 2
    sheet = [0, top, canvas_width, height]
    return show, [
        {"type": "rect", "rect": [0, 0, canvas_width, canvas_height], "bg": "#560C1511",
         "color": TRANSPARENT, "frame": 0, "on_tap": close, "input_block": True,
         "need_bind": visible, "anim": {"bind": visible, "from": "fade", "ms": 230}},
        {"type": "image", "rect": sheet, "src": "module:eevee-details:panel-selector",
         "tint": "#91AC9C", **show},
        {"type": "image", "rect": [3, top + 3, canvas_width - 6, height - 3], "src": "module:eevee-details:panel-selector",
         "tint": "#263D34", **show},
        tap_rect(sheet, tap_block=True, **show),
        {"type": "button", "rect": [1143, top + 10, 60, 56], "pill": True, "border": 0,
         "bg": "#425F50", "color": "#425F50", "on_tap": close, **show},
        {"type": "image", "rect": [1160, top + 25, 26, 26], "src": "module:eevee-folder-close",
         "tint": TAB_TEXT, **show},
    ]


def pokemon_selector(canvas_width, canvas_height, *, visible, close, title, cards,
                     subtitle=None, left=32, candy_costs=False):
    top = 654
    show, frame = slide_up_sheet(canvas_width, canvas_height, visible=visible, close=close, top=top)
    costs = []
    if candy_costs:
        repeat = {"repeat": 6, "repeat_dx": 198, "need_bind": "bag_candy_cost_visible_{i}",
                  "anim": show["anim"]}
        costs = [
            {"type": "button", "rect": [left + 18, top + 367, 148, 39], "pill": True,
             "border": 0, "bg": "#425F50", "color": "#425F50", **repeat},
            {"type": "label", "rect": [left + 92, top + 375, 137, 0], "align": "center",
             "text_scale": 3, "color": TAB_TEXT, "wrap_width": 137, "max_lines": 1,
             "fit_text": True, "text_min_scale": 2, "bind_text": "bag_candy_cost_{i}", **repeat},
        ]
    return [
        *frame,
        {"type": "label", "rect": [35, top + 24, 485, 0], "text_scale": 5, "color": TAB_TEXT,
         "text": title, **show},
        *([{"type": "label", "rect": [1120, top + 28, 500, 0], "text_scale": 4,
            "color": "#C1DAC8", "align": "right", "fit_text": True, "max_lines": 1,
            "wrap_width": 500, "text_min_scale": 2, "bind_text": subtitle, **show}]
          if subtitle else []),
        *pokemon_cards({**cards, "origin": [left, top + 85], "layout": "vertical",
                        "anim": show["anim"]}),
        *costs,
    ]


def bag_candy_result(actions, canvas_width, canvas_height):
    close = "bag_candy_result_close"
    actions[close] = {"kind": "module", "action": close}
    show, frame = slide_up_sheet(canvas_width, canvas_height, visible="bag_candy_result",
                                 close=close, top=512)

    def label(rect, scale, color=TAB_TEXT, *, text_min_scale=3, **fields):
        return {"type": "label", "rect": rect, "text_scale": scale, "color": color,
                "max_lines": 1, "wrap_width": rect[2], "fit_text": True, "text_min_scale": text_min_scale,
                **show, **fields}

    widgets = [
        *frame,
        label([38, 538, 1040, 0], 5, bind_text="bag_candy_item"),
        {"type": "image", "rect": [38, 602, 1164, 442],
         "src": "module:eevee-details:panel-candy-result", "tint": "#355848", **show},
        {"type": "image", "rect": [67, 610, 130, 130],
         "src_bind": "bag_candy_icon", "src_hold": False, **show},
        label([220, 640, 547, 0], 8, "#F3F8EE", text_min_scale=2, bind_text="bag_candy_name"),
        label([807, 652, 190, 0], 5, "#C1DAC8", text="Evolved",
              need_bind="bag_candy_evolved"),
        label([1106, 652, 137, 0], 5, "#F3F8EE", text_min_scale=2,
              align="center", bind_text="bag_candy_level"),
        {"type": "rect", "rect": [70, 738, 1100, 2], "bg": "#698A76",
         "color": TRANSPARENT, "frame": 0, **show},
    ]
    for i, stat in enumerate(("HP", "Attack", "Defense", "Sp. Atk", "Sp. Def", "Speed")):
        x, y = 72 + 375 * (i % 3), 762 + 124 * (i // 3)
        widgets.extend([
            label([x, y, 250, 0], 4, "#C1DAC8", text=stat),
            label([x, y + 40, 120, 0], 6, bind_text=f"bag_candy_stat_{i}"),
            label([x + 148, y + 42, 130, 0], 5, "#CBF1AD", bind_text=f"bag_candy_gain_{i}"),
        ])
    return widgets


def battle_target_selector(actions, canvas_width, canvas_height):
    for index, slot in enumerate((3, 1, 0, 2)):
        actions[f"battle_target_{index}"] = {"kind": "module", "action": "battle_choose_target",
                                            "argument": slot,
                                            "enabled_bind": f"battle_target_enabled_{index}"}
    cards = {"bind": "battle_target", "slots": 4, "pitch_x": 270,
             "id": "battle_target_card_{i}", "on_tap": "battle_target_{i}",
             "enabled_bind": "battle_target_enabled_{i}", "disabled_bind": "battle_target_disabled_{i}"}
    actions["battle_draft_back"] = {"kind": "module", "action": "battle_draft_back"}
    return [
        *pokemon_selector(canvas_width, canvas_height, visible="battle_target_native",
                          close="battle_target_back", title="Choose a target", left=123, cards=cards),
        *pokemon_selector(canvas_width, canvas_height, visible="battle_target_draft",
                          close="battle_draft_back", title="Choose a target", left=123,
                          cards={**cards, "id": "battle_draft_card_{i}"}),
    ]



def toast_widgets(width):
    widgets = []
    text_width = width - 112
    panel_tints = [f"#{round(255 * level / 32):02X}FFFFFF" for level in range(33)]
    for slot in range(6):
        alpha = f"toast_{slot}_alpha"
        placement = {"need_bind": alpha, "y_bind": f"toast_{slot}_y"}
        widgets.extend([
            {"type": "image", "rect": [32, 24, width - 64, 76],
             "src": "module:eevee-toast:panel", "tint_bind": alpha,
             "tint_colors": panel_tints, **placement},
            {"type": "label", "rect": [56, 24, text_width, 0],
             "bind_text": f"toast_{slot}_text", "color_markup": True,
             "text_scale": 5, "text_center_h": 76, "wrap_width": text_width,
             "max_lines": 2, **placement},
        ])
    return widgets


def align_map_tiles(widgets):
    for widget in widgets:
        sources = widget.get("src_names", [])
        if sources and any(f"#town_map_grid_{index:02}" in sources[0] for index in range(6)):
            x, y, w, h = widget["rect"]
            if w != h:
                continue
            # Even pixel edges also keep the center integral for quarter turns.
            left, top = 2 * round(x / 2), 2 * round(y / 2)
            right, bottom = 2 * round((x + w) / 2), 2 * round((y + h) / 2)
            width, height = right - left, bottom - top
            if widget.get("rotate", 0) % 180:
                left += (width - height) // 2
                top += (height - width) // 2
                width, height = height, width
            widget["rect"] = [left, top, width, height]


def expand_map_tap_targets(widgets):
    padding = 14
    targets = []
    for index, widget in enumerate(widgets):
        if widget.get("on_tap") != "map_show_info":
            continue
        x, y, width, height = widget["rect"]
        center_x, center_y = round(x + width / 2), round(y + height / 2)
        widget["payload"] = (widget["payload"] << 22) | (center_x << 11) | center_y

        left, top = max(10, x - padding), max(10, y - padding)
        right = min(1230, x + width + padding)
        bottom = min(942, y + height + padding)
        targets.append((index, {**widget, "rect": [left, top, right - left, bottom - top]}))

    if targets:
        # Precise targets take priority over the margins of neighboring locations.
        first = targets[0][0]
        widgets[first:first] = [widget for _, widget in targets]


def map_selection_cursor(source):
    return [
        {"type": "image", "rect": [x, y, 40, 40], "src": source,
         "x_bind": "map.info.cursor.x", "y_bind": "map.info.cursor.y",
         "need_bind": "map.info.open", "flip_x": x > 0, "flip_y": y > 0}
        for y in (-48, 8) for x in (-48, 8)
    ]


def expand_widgets(source):
    """Keep the packaged manifest compatible with the original runtime."""
    manifest = deepcopy(source)
    groups = {"field": manifest.pop("navigation_tabs"),
              "battle": manifest.pop("battle_navigation_tabs", []),
              "catch": manifest.pop("catch_navigation_tabs", [])}
    canvas = manifest["canvas_w"], manifest["canvas_h"]
    actions, page_binds = manifest["actions"], manifest["page_binds"]
    for tab in (tab for tabs in groups.values() for tab in tabs):
        page_id = tab["page"]
        actions[f"open_{page_id}"] = {"kind": "page", "page": page_id}
    actions["advance_message"] = {"kind": "module", "action": "advance_message"}
    party = manifest.pop("party_widgets", {})
    for page in manifest["pages"]:
        widgets = []
        source_widgets = []
        if page["id"] == "map":
            align_map_tiles(page["widgets"])
            expand_map_tap_targets(page["widgets"])
        for widget in page["widgets"]:
            component = widget.get("component")
            if component == "party_details":
                for detail in deepcopy(party["details"]):
                    if not detail.pop("field_only", False) or not widget.get("battle"):
                        source_widgets.append(detail)
            else:
                source_widgets.append(widget)
        for widget in source_widgets:
            component = widget.get("component")
            if component == "navigation":
                background, footer = navigation(page["id"], widget, groups[widget.get("group", "field")],
                                                *canvas, actions, page_binds)
                widgets.insert(0, background)
                widgets.extend(footer)
            elif component == "map_selection_cursor":
                widgets.extend(map_selection_cursor(widget["src"]))
            elif component == "map_encounters":
                encounter_widgets, encounter_scrolls = map_encounter_list()
                widgets.extend(encounter_widgets)
                page.setdefault("scrolls", []).extend(encounter_scrolls)
            elif component == "bag_inventory":
                page.setdefault("scrolls", []).append(bag_scroll())
                widgets.extend(bag_inventory(actions, *canvas, battle=widget.get("battle", False),
                                             catch=widget.get("catch", False)))
            elif component == "bag_item_details":
                widgets.extend(bag_item_details(actions))
            elif component == "bag_target_selector":
                widgets.extend(bag_target_selector(actions, *canvas, battle=page["id"] in ("battle_item", "battle_item_details")))
            elif component == "bag_candy_result":
                widgets.extend(bag_candy_result(actions, *canvas))
            elif component == "pokemon_cards":
                widgets.extend(pokemon_cards(widget))
            elif component == "battle_main":
                widgets.extend(battle_main(widget))
            elif component == "battle_button":
                widgets.extend(battle_button(widget))
            elif component == "party_status_pills":
                widgets.extend(party_status_pills(widget))
            elif component == "move_type_icons":
                widgets.extend(move_type_icons(widget["rect"], widget["bind"],
                                               repeat=widget["repeat"], repeat_dy=widget["repeat_dy"]))
            elif component == "info_box_title":
                fields = {k: v for k, v in widget.items() if k != "component"}
                widgets.append(info_box_title(**fields))
            elif component == "move_details":
                widgets.extend(move_details(widget))
            elif component == "context_menu":
                anchor = next((w for w in widgets if w.get("id") == widget["anchor"]), None)
                if anchor is None:
                    raise ValueError(f"{page['id']}: unknown context menu anchor {widget['anchor']}")
                widgets.extend(context_menu(widget, anchor, *canvas))
            elif component is None:
                widgets.append(widget)
            else:
                raise ValueError(f"{page['id']}: unknown Eevee component {component}")
        if page["id"] == "battle_fight":
            widgets.append({"type": "button", "rect": [962, 40, 226, 58], "text": "Back",
                            "need_bind": "battle_can_revert", "on_tap": "battle_command_back",
                            "bg": "#65455E", "color": TAB_TEXT, "text_scale": 4, "pill": True})
        if page["id"] == "battle_pokemon":
            widgets.append(tap_rect([0, canvas[1] - 130, canvas[0], 130],
                                    tap_block=True, need_bind="battle_forced_switch", input_block=True))
        if page["id"] == "battle" or page["id"].startswith("battle_"):
            widgets.extend(battle_target_selector(actions, *canvas))
        widgets.append(tap_rect([0, 0, *canvas], tap_block=True,
                                need_bind="scene_tap_block", input_block=True))
        widgets.append(tap_rect([0, 0, *canvas], on_tap="advance_message",
                                need_bind="message_waiting", input_block=True))
        widgets.extend(toast_widgets(canvas[0]))
        page["widgets"] = widgets
    return manifest
