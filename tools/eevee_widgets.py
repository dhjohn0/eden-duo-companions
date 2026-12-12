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
    if selected not in [tab["page"] for tab in tabs]:
        raise ValueError(f"{page_id}: navigation can't select unknown tab {selected}")

    top = 950
    widgets = [{"type": "rect", "rect": [0, top + 2, canvas_width, canvas_height - top - 2],
                "bg": "#1D191C", "frame": 0}]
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
        widgets.extend([
            {"type": "image", "rect": [0 if front else left, top, canvas_width if front else tab_width, height],
             "src": f"module:eevee-folder:{tab_width},{height},{target},{anchor}"},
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
             "src": f"module:eevee-folder:150,106,{parent}.light,1"},
            {"type": "image", "rect": [close_x + (close_w - icon_size) // 2,
                                       close_y + (close_h - icon_size) // 2, icon_size, icon_size],
             "src": "module:eevee-folder-close", "tint": TAB_TEXT},
            tap_rect([close_x, close_y, close_w, close_h],
                     id=f"close_{page_id}", on_tap=tab_actions[parent]),
        ])
    return widgets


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
                            "id": f"{menu_id}_{index}_{row}", "text": item["text"],
                            "on_tap": item["action"], "need_bind": visible, **MENU_ROW, **offset})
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


def move_details(component):
    """Render the details body, with an optional header and full-card action."""
    left, top, width, height = component["rect"]
    columns = component.get("columns", 1)
    gap = component.get("gap", 0)
    show_header = component.get("show_header", False)
    widgets = []

    for index in range(component.get("slots", 1)):
        x = left + (index % columns) * (width + gap)
        y = top + (index // columns) * (height + gap)
        prefix = component["bind"]
        suffix = f"_{index}" if "slots" in component else ""

        def bind(field):
            return f"{prefix}_{field}{suffix}"

        visible = component.get("visible", bind("present"))
        dark = "#24342D"

        def label(rect, scale, **fields):
            return {"type": "label", "rect": rect, "align": "left", "text_scale": scale,
                    "color": dark, "wrap_width": rect[2], "max_lines": 1,
                    "fit_text": True, "text_min_scale": 2, "need_bind": visible, **fields}

        if show_header:
            rect = [x, y, width, height]
            usable = bind("usable")
            widgets.extend([
                {"type": "image", "rect": rect, "src": "module:eevee-details:move-card:empty",
                 "hide_bind": visible},
                {"type": "image", "rect": rect, "src_bind": bind("card"), "src_hold": False,
                 "need_bind": visible},
                *move_type_icons([x + 13, y + 13, 50, 50], bind("type_icon_{type}")),
                label([x + 70, y + 22, width - 238, 0], 6, bind_text=bind("name")),
                {**label([x + width - 58, y + 27, 100, 0], 4, bind_text=bind("pp")),
                 "align": "center", "color": "#F3F8EE"},
            ])
            body_x, body_y, body_width = x + 20, y + 91, width - 40
            animation = {}
        else:
            body_x, body_y, body_width = x, y, width
            animation = {"anim": {"bind": visible, "from": "fade", "ms": 280,
                                  "easing": "ease_out"}}

        for offset, heading in zip((0, 185, 362), ("Category", "Power", "Accuracy")):
            widgets.append(label([body_x + offset, body_y, 156, 0], 4, text=heading))
        for category in range(3):
            widgets.append({"type": "image", "rect": [body_x + 9, body_y + 41, 44, 44],
                            "src": f"module:eevee-category:{category}",
                            "need_bind": bind(f"category_{category}"), **animation})
        for offset, field in ((185, "power"), (362, "accuracy")):
            widgets.append(label([body_x + offset, body_y + 43, 156, 0], 6,
                                 bind_text=bind(field), **animation))
        widgets.append({"type": "rect", "rect": [body_x, body_y + 104, body_width, 2],
                        "bg": "#758A79", "color": "#758A79", "frame": 0,
                        "need_bind": visible, **animation})
        description = label([body_x, body_y + 127, body_width - 6, 0],
                            4 if show_header else 5, bind_text=bind("description"), **animation)
        description.update(max_lines=5 if show_header else 6, fit_text=False)
        widgets.append(description)

        if "action" in component:
            widgets.append(tap_rect(rect, id=f"{component['action']}{suffix}",
                                    on_tap=f"{component['action']}{suffix}", need_bind=usable))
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


def battle_button(component):
    rect = component["rect"]
    x, y, size, _ = rect
    archive = "romfs:/bin/app/battle/bin/battle_command_00"
    image = f"{archive}.arc#timg/__Combined.bntx#battle_command_{component['icon']}_off_00^q"
    text = f"{archive}_eng.arc#timg/__Combined.bntx#grpfont_battle_{component['icon']}Button_text_01^s"
    text_width = round(size * 0.82)
    text_height = round(text_width * 0.8)
    text_left = x + (size - text_width) // 2
    text_top = y + (size - text_height) // 2
    edge = size // 100
    widgets = [{"type": "image", "rect": rect, "src": image}]
    for dx, dy in ((-edge, 0), (edge, 0), (0, -edge), (0, edge)):
        widgets.append({"type": "image", "rect": [text_left + dx, text_top + dy, text_width, text_height],
                        "src": text, "tint": component["outline"]})
    widgets.append({"type": "image", "rect": [text_left, text_top, text_width, text_height], "src": text})
    widgets.append(tap_rect(rect, id=f"battle_main_{component['icon']}", on_tap=component["action"]))
    return widgets


def bag_inventory(actions, canvas_width, canvas_height):
    pockets = (
        (122, "Medicine Pocket"), (123, "TM Case"), (125, "Power-Up Pocket"),
        (124, "Candy Jar"), (127, "Catching Pocket"), (128, "Battle Pocket"),
    )
    icons = "module:eevee-ball:"
    move_row = "module:eevee-details:move-row:"
    widgets = []

    def label(rect, scale, color="#203B31", align="left", **fields):
        return {"type": "label", "rect": rect, "align": align, "text_scale": scale,
                "color": color, "wrap_width": rect[2], "max_lines": 1,
                "fit_text": True, "text_min_scale": 2, **fields}

    surfaces, wells, controls = [], [], []
    for index, (icon, name) in enumerate(pockets):
        action = f"bag_select_{index}"
        selected = f"bag_selected_{index}"
        anchor = f"bag_pocket_row_{index}"
        actions[action] = {"kind": "module", "action": "bag_select", "argument": index}
        y = 82 + index * 112
        rect = [32, y, 433, 91]
        surfaces.append({"type": "image", "id": anchor, "rect": rect,
                         "src": "module:eevee-bag-pocket", "hide_bind": selected})
        wells.append({
            "type": "image", "rect": [32, 58, 1176, 845],
            "src": f"module:eevee-bag-well:{index}", "need_bind": selected,
            "anim": {"bind": selected, "from": f"widget:{anchor}", "ms": 250,
                     "easing": "ease_out", "box": True},
        })
        controls.extend([
            {"type": "image", "rect": [49, y + 18, 55, 55],
             "src": f"{icons}item_{icon:04d}^j"},
            label([111, y + 32, 337, 0], 4, text=name),
            tap_rect(rect, id=action, on_tap=action),
        ])

    widgets.extend(surfaces + wells + controls)
    row = {"repeat": 200, "repeat_bind": "bag_count", "repeat_dy": 94, "scroll": "bag_items"}
    for index in range(row["repeat"]):
        actions[f"bag_item_{index}"] = {"kind": "module", "action": "bag_item", "argument": index}
    for name in ("bag_close", "bag_use", "bag_swap"):
        actions[name] = {"kind": "module", "action": name}
    widgets.extend([
        {"type": "rect", "rect": [1174, 84, 9, 793], "frame": 0, "bg": "#647178"},
        {"type": "image", "rect": [508, 84, 649, 80], "src": move_row + "11", **row},
        {"type": "image", "rect": [525, 96, 56, 56], "src_bind": "bag_icon_{i}",
         "src_hold": False, **row},
        label([597, 111, 390, 0], 5, bind_text="bag_name_{i}", **row),
        label([1078, 112, 130, 0], 4, color="#F3F8EE", align="center",
              bind_text="bag_quantity_{i}", **row),
        label([522, 111, 624, 0], 4, text="This pocket is empty.", need_bind="bag_empty"),
        label([522, 111, 624, 0], 4, text="Waiting for the game's inventory…",
              need_bind="bag_unavailable"),
    ])
    widgets.append(tap_rect([508, 84, 649, 80], on_tap="bag_item_{i}", **row))
    widgets.append(label([510, 907, 673, 0], 3, color="#FFF2E3", bind_text="bag_notice",
                         need_bind="bag_notice_visible"))

    use = {"text": "Use", "action": "bag_use"}
    swap = {"text": "Swap", "action": "bag_swap"}
    anchor = {"rect": [640, 0, 0, 80], "y_bind": "bag_menu_y"}
    for name, items in (("use", [use]), ("swap", [swap]), ("both", [use, swap])):
        widgets.extend(context_menu({"id": f"bag_menu_{name}", "items": items,
                                     "dismiss": "bag_close"}, anchor, canvas_width, canvas_height))

    def panel(rect, bind):
        return {"type": "image", "rect": rect, "src": "module:eevee-details:panel-info",
                "tint": "#253F35", "need_bind": bind}

    widgets.extend([
        {"type": "rect", "rect": [0, 0, 1240, 950], "bg": "#240D1711",
         "color": TRANSPARENT, "frame": 0, "on_tap": "bag_close", "input_block": True,
         "need_bind": "bag_choose_target"},
    ])
    widgets.extend([
        panel([600, 140, 500, 604], "bag_choose_target"),
        tap_rect([600, 140, 500, 604], tap_block=True, need_bind="bag_choose_target"),
        label([625, 162, 450, 0], 5, color="#F3F8EE", bind_text="bag_action_item",
              need_bind="bag_choose_target"),
        label([625, 208, 450, 0], 4, color="#F3F8EE", text="Choose a Pokémon",
              need_bind="bag_choose_target"),
    ])
    for index in range(6):
        key = f"bag_target_{index}"
        actions[key] = {"kind": "module", "action": "bag_target", "argument": index}
        fields = {"need_bind": key, "y_bind": f"bag_target_y_{index}"}
        widgets.extend([
            {"type": "button", "rect": [621, 257, 458, 64], "on_tap": key,
             "border": 0, "pill": True, "color": "#F3F8EE", "bg": "#F3F8EE", **fields},
            label([850, 276, 410, 0], 5, align="center", bind_text=f"bag_target_name_{index}", **fields),
        ])
    return widgets


def expand_widgets(source):
    """Keep the packaged manifest compatible with the original runtime."""
    manifest = deepcopy(source)
    groups = {"field": manifest.pop("navigation_tabs"),
              "battle": manifest.pop("battle_navigation_tabs", [])}
    canvas = manifest["canvas_w"], manifest["canvas_h"]
    actions, page_binds = manifest["actions"], manifest["page_binds"]
    for tab in groups["field"] + groups["battle"]:
        page_id = tab["page"]
        actions[f"open_{page_id}"] = {"kind": "page", "page": page_id}
    party = manifest.pop("party_widgets", {})
    for page in manifest["pages"]:
        widgets = []
        source_widgets = []
        for widget in page["widgets"]:
            component = widget.get("component")
            if component == "party_cards":
                source_widgets.extend(deepcopy(party["cards"]))
            elif component == "party_details":
                for detail in deepcopy(party["details"]):
                    if not detail.pop("field_only", False) or not widget.get("battle"):
                        source_widgets.append(detail)
            else:
                source_widgets.append(widget)
        for widget in source_widgets:
            component = widget.get("component")
            if component == "navigation":
                widgets.extend(navigation(page["id"], widget, groups[widget.get("group", "field")],
                                          *canvas, actions, page_binds))
            elif component == "bag_inventory":
                widgets.extend(bag_inventory(actions, *canvas))
            elif component == "battle_button":
                widgets.extend(battle_button(widget))
            elif component == "party_status_pills":
                widgets.extend(party_status_pills(widget))
            elif component == "move_type_icons":
                widgets.extend(move_type_icons(widget["rect"], widget["bind"],
                                               repeat=widget["repeat"], repeat_dy=widget["repeat_dy"]))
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
        page["widgets"] = widgets
    return manifest
