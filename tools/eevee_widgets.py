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
    battle = component.get("group") == "battle"
    first_center, last_center = (154, canvas_width - 154) if battle else (212, canvas_width - 118)
    pitch = (last_center - first_center) // max(len(tabs) - 1, 1)
    tab_width = min(312 if battle else 237, pitch + 55)
    hit_width = pitch - 26 if battle else min(156, pitch - 26)
    if tab_width < 100 or hit_width <= 0:
        raise ValueError("Too many navigation tabs for the Eevee footer")

    for index, tab in sorted(enumerate(tabs, 1), key=lambda entry: entry[1]["page"] == selected):
        target = tab["page"]
        action = tab.get("action", f"open_{target}")
        if battle and target == "battle" and page_id in {"battle_fight", "battle_pokemon", "battle_item"}:
            action = "battle_back"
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
             "src": f"module:eevee-popup:{body_width},{body_height},{pointer},{direction}"},
            tap_rect([body_x, y, body_width, body_height], tap_block=True, need_bind=visible),
        ])
        row_y = y + inset_y
        for row, item in enumerate(items):
            if row:
                widgets.append({"type": "rect", "rect": [body_x + 20, row_y - row_gap // 2 - 1, body_width - 40, 2],
                                "bg": "#CBD9D2", "color": "#CBD9D2", "frame": 0, "need_bind": visible})
            widgets.append({"type": "button", "rect": [body_x + 12, row_y, body_width - 24, row_height],
                            "id": f"{menu_id}_{index}_{row}", "text": item["text"],
                            "on_tap": item["action"], "need_bind": visible, **MENU_ROW})
            row_y += row_height + row_gap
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
    for page in manifest["pages"]:
        widgets = []
        for widget in page["widgets"]:
            component = widget.get("component")
            if component == "navigation":
                widgets.extend(navigation(page["id"], widget, groups[widget.get("group", "field")],
                                          *canvas, actions, page_binds))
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
