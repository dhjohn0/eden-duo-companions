#!/usr/bin/env python3
"""Build Eevee's touch-battle command plans from the player's two main NSOs."""
import argparse
import json
import re
from pathlib import Path
import struct
import subprocess
from tempfile import TemporaryDirectory

import lz4.block


TITLE = "0100187003A36000"
# Each entry identifies its replaced ARM64 instruction and both neighboring
# instructions where those bytes agree across supported versions.
HOOKS = {
    "eevee_catch_ball_resolved": (0x919E7C, 0x919D4C, "688e44f8010d40f9fd7b44a9", 0),
    "eevee_catch_ball_accepted": (0x919570, 0x919440, "60b641b9217960b83f300071", 0),
    "eevee_trace_fade_clear": (0x11f0a0, 0x11f0a0, "f50f1df8f44f01a9fd7b02a9fd830091", 0),
    "eevee_trace_fade_black": (0x11f020, 0x11f020, "f657bda9f44f01a9fd7b02a9fd830091", 0),
    "eevee_trace_fade_color": (0x11f000, 0x11f000, "084c218be10302aa002940f9080040f9", 0),
    "eevee_trace_fade_transition": (0x11ee50, 0x11ee50, "ffc301d1f91300f9f85f03a9f65704a9", 0),
    "eevee_evolution_outer_phase": (0x83D5C8, 0x83D498, "686a40b9f40301aa1f15007128210054", 0),
    "eevee_evolution_inner_phase": (0x8415E0, 0x8414B0, "293a00b0298120912879a8b80801098b", 0),
    "eevee_evolution_field_return": (0x83D924, 0x83D7F4, "e00300324800001468e641f9", 0),
    "eevee_forced_close_list": (0x86935C, 0x86922C, "a87242b908140035b4a20991b6c20991", 0),
    "eevee_forced_close_alt": (0x867A08, 0x8678D8, "d73e40f968124339c8feff34", 0),
    "eevee_forced_switch_tick": (0xAA69D0, 0xAA6910, "68f2cc391f11007188020054892700d0", 0),
    "eevee_direct_target": (0xACDCAC, 0xACDBEC, "801a40f9200600b4e863009102030094", 0),
    "eevee_target_card": (0xACF370, 0xACF2B0, "e82300913352fc97e10740f9e00313aa", 0),
    "eevee_target_tick": (0xAD1054, 0xAD0F94, "68a24a391f0d0071000300541f090071c00300541f05007181080054", 0),
    "eevee_field_evolution_tick": (0x2F8DA0, 0x2F8C70, "88060837091d0013e908f837", 0),
    "eevee_dex_registration": (0x8DB084, 0x8DAF54, "c0050036e00313aa9dcfff97086040f9480200b4", 0),
    "eevee_evolution_message": (0x1FEEC4, 0x1FED94, "4007003688ce4d39c8020034", 0),
    "eevee_catch_summary": (0x82A634, 0x82A504, "40010036682a41f9080940f91f0d00b9", 0),
    "eevee_catch_result_text": (0x830074, 0x82FF44, "40140036883e40f9e00313aa151500b9", 0),
    "eevee_level_up_exp": (0x8B5F30, 0x8B5E00, "08130034e8070032680203b961a642b9", 0),
    "eevee_level_up_stats": (0x8B6168, 0x8B6038, "48010034a8008052680203b9683241f9", 0),
    "eevee_catch_dex": (0x8EBD38, 0x8EBC08, "400000367f4e02b9684e42b91f050031", 0),
    "eevee_catch_bag_tick": (0x9194D0, 0x9193A0, "f30f1ef8fd7b01a9fd430091f30300aa68824639a802003460ca40f9", 0),
    "eevee_catch_bag": (0x9195D0, 0x9194A0, "ff4302d1f85f05a9f65706a9f44f07a9fd7b08a9fd030291f40300aa88824639", 0),
    "eevee_catch_enter": (0x7D1590, 0x7D1460, "f30f1ef8fd7b01a9fd430091132841f9681240f9000540f901810091", 0),
    "eevee_encounter_update": (0x31C1D0, 0x31C0A0, "ff0303d1fc6f06a9fa6707a9f85f08a9f65709a9f44f0aa9", 0),
    "eevee_catch_exit": (0x7D15D0, 0x7D14A0, "f30f1ef8fd7b01a9fd430091082841f9002140f9080040f9", 0),
    "eevee_catch_menu": (0x82BB54, 0x82BA24, "684640b9080500511f0d0071e8060054", 0),
    "eevee_battle_item_setup": (0xAA7438, 0xAA7378, "600e40f9e00700f9800000b4088c44f8", 0),
    "eevee_save_frame_tick": (0x97A120, 0x97A060, "f30f1ef8fd7b01a9fd430091f30300aa680240f9084940f900013fd6689e40b91f050031", 0),
    "eevee_field_event_tick": (0x17B6C0, 0x17B650, "ff0301d1f65701a9f44f02a9fd7b03a9fdc30091f30300aa686a40b91f0d0071", 0),
    "eevee_pokecenter_heal_tick": (0x295330, 0x295200, "ffc303d1f6570ca9f44f0da9fd7b0ea9fd830391f30300aa686a40b9f40301aa1f110071", 0),
    "eevee_field_message_close": (0x1ACA0C, 0x1AC99C, "a0000036fd7b41a9e0030032f30742f8c0035fd6", 0),
    "eevee_field_message_update": (0x2C5314, 0x2C51E4, "603640f98e950294a89900b0", 0),
    "eevee_battle_message_update": (0xABAD9C, 0xABACDC, "68a2493988050034803240f9400100b4", 0),
    "eevee_message_page_input": (0x1B16F8, 0x1B1688, "20fe073688ee4539e8fdff34", 0),
    "eevee_message_end_input": (0x1B1858, 0x1B17E8, "00fe073668ee4539e8feff35", 0),
    "eevee_escape_transfer_result": (0x343804, 0x3436D4, "e03340f9a00000b4088c44f8080d40f9", 0),
    "eevee_summary_stats_tick": (0x96ADD0, 0x96AD10, "082841f9094c42b9083140b93f01086b41000054c0035fd6", 0),
    "eevee_switch_setup": (0xAA5F3C, 0xAA5E7C, "e00313aa0d000094fd7b43a9f50b40f9", -4),
    "eevee_switch_commit": (0xAA6240, 0xAA6180, "601240f9b76a0094", 0),
    "eevee_skill_setup": (0xAA50C0, 0xAA5000, "ff8301d1f85f02a9f65703a9f44f04a9fd7b05a9fd430191", 0),
    "eevee_command_moves": (0xAB3628, 0xAB3568, "163c40f9d30240f9b30000b4e00313aa", 0),
    "eevee_battle_enter": (0x28BC30, 0x28BB00, "ff8301d1f85f02a9f65703a9f44f04a9fd7b05a9", 0),
    "eevee_field_update": (0x2F8BB0, 0x2F8A80, "ff8301d1f85f02a9f65703a9f44f04a9fd7b05a9", 0),
    "eevee_summary_tick": (0x127104, 0x127104, "fdc30091f30300aa76de55a9df0217eb60030054", -4),
    "eevee_command_probe": (0xAB3DA4, 0xAB3CE4, "60030054687242b9c8000034", -4),
    "eevee_skill_snapshot": (0xACB530, 0xACB470, "f603002ae00317aa", -4),
    "eevee_trainer_mode": (0xAB2C90, 0xAB2BD0, "080800511f09007103020054", 0),
    "eevee_skill_close": (0xACB5A0, 0xACB4E0, "f50f1df8f44f01a9fd7b02a9fd830091e1031f2a", 0),
    "eevee_party_tick": (0x86EB74, 0x86EA44, "f30300aa605641f961fa42b9", 0),
    "eevee_skill_tick": (0xACB2E4, 0xACB224, "f30300aa689e42b9", -4),
}
BUILDS = (
    "0A3F0D21E67DAD80BB39BEEAEDBB0BAB00000000000000000000000000000000",
    "5831EC64D6B696FD69E69505821B97B100000000000000000000000000000000",
)
RELOCATIONS = {
    "R_AARCH64_ADR_PREL_PG_HI21": "aarch64_adrp",
    "R_AARCH64_ADD_ABS_LO12_NC": "aarch64_add_lo12",
    "R_AARCH64_JUMP26": "aarch64_branch26",
    "R_AARCH64_CALL26": "aarch64_branch26",
}
RESUME = {
    "eevee_catch_ball_resolved_resume": "eevee_catch_ball_resolved",
    "eevee_catch_ball_accepted_resume": "eevee_catch_ball_accepted",
    "eevee_trace_fade_clear_resume": "eevee_trace_fade_clear",
    "eevee_trace_fade_black_resume": "eevee_trace_fade_black",
    "eevee_trace_fade_color_resume": "eevee_trace_fade_color",
    "eevee_trace_fade_transition_resume": "eevee_trace_fade_transition",
    "eevee_evolution_outer_phase_resume": "eevee_evolution_outer_phase",
    "eevee_evolution_inner_phase_resume": "eevee_evolution_inner_phase",
    "eevee_evolution_return_resume": "eevee_evolution_field_return",
    "eevee_forced_close_list_resume": "eevee_forced_close_list",
    "eevee_forced_close_list_done": "eevee_forced_close_list",
    "eevee_forced_close_alt_resume": "eevee_forced_close_alt",
    "eevee_forced_close_alt_done": "eevee_forced_close_alt",
    "eevee_forced_switch_resume": "eevee_forced_switch_tick",
    "eevee_forced_switch_accept": "eevee_forced_switch_tick",
    "eevee_direct_target_resume": "eevee_direct_target",
    "eevee_direct_target_complete": "eevee_direct_target",
    "eevee_target_card_resume": "eevee_target_card",
    "eevee_target_tick_resume": "eevee_target_tick",
    "eevee_field_evolution_resume": "eevee_field_evolution_tick",
    "eevee_field_evolution_pressed": "eevee_field_evolution_tick",
    "eevee_field_evolution_handled": "eevee_field_evolution_tick",
    "eevee_catch_summary_confirm": "eevee_catch_summary",
    "eevee_catch_summary_wait": "eevee_catch_summary",
    "eevee_catch_result_text_confirm": "eevee_catch_result_text",
    "eevee_catch_result_text_wait": "eevee_catch_result_text",
    "eevee_level_up_exp_confirm": "eevee_level_up_exp",
    "eevee_level_up_exp_wait": "eevee_level_up_exp",
    "eevee_level_up_stats_confirm": "eevee_level_up_stats",
    "eevee_level_up_stats_wait": "eevee_level_up_stats",
    "eevee_catch_dex_confirm": "eevee_catch_dex",
    "eevee_catch_dex_wait": "eevee_catch_dex",
    "eevee_dex_registration_pressed": "eevee_dex_registration",
    "eevee_dex_registration_wait": "eevee_dex_registration",
    "eevee_evolution_message_pressed": "eevee_evolution_message",
    "eevee_evolution_message_wait": "eevee_evolution_message",
    "eevee_catch_bag_tick_resume": "eevee_catch_bag_tick",
    "eevee_catch_bag_resume": "eevee_catch_bag",
    "eevee_catch_enter_resume": "eevee_catch_enter",
    "eevee_encounter_update_resume": "eevee_encounter_update",
    "eevee_catch_exit_resume": "eevee_catch_exit",
    "eevee_catch_menu_resume": "eevee_catch_menu",
    "eevee_battle_item_setup_resume": "eevee_battle_item_setup",
    "eevee_save_frame_tick_resume": "eevee_save_frame_tick",
    "eevee_field_event_tick_resume": "eevee_field_event_tick",
    "eevee_pokecenter_heal_tick_resume": "eevee_pokecenter_heal_tick",
    "eevee_field_message_confirm": "eevee_field_message_close",
    "eevee_field_message_wait": "eevee_field_message_close",
    "eevee_field_message_update_resume": "eevee_field_message_update",
    "eevee_battle_message_update_resume": "eevee_battle_message_update",
    "eevee_message_page_confirm": "eevee_message_page_input",
    "eevee_message_page_wait": "eevee_message_page_input",
    "eevee_message_end_confirm": "eevee_message_end_input",
    "eevee_message_end_wait": "eevee_message_end_input",
    "eevee_escape_transfer_result_resume": "eevee_escape_transfer_result",
    "eevee_summary_stats_tick_resume": "eevee_summary_stats_tick",
    "eevee_switch_setup_resume": "eevee_switch_setup",
    "eevee_switch_commit_resume": "eevee_switch_commit",
    "eevee_skill_setup_resume": "eevee_skill_setup",
    "eevee_command_moves_resume": "eevee_command_moves",
    "eevee_battle_enter_resume": "eevee_battle_enter",
    "eevee_field_update_resume": "eevee_field_update",
    "eevee_summary_tick_resume": "eevee_summary_tick",
    "eevee_command_resume": "eevee_command_probe",
    "eevee_skill_snapshot_resume": "eevee_skill_snapshot",
    "eevee_party_tick_resume": "eevee_party_tick",
    "eevee_skill_tick_resume": "eevee_skill_tick",
    "eevee_trainer_mode_resume": "eevee_trainer_mode",
    "eevee_skill_close_resume": "eevee_skill_close",
}


ITEM_TARGETS = {
    "eevee_native_field_fade_color": ((0x11F000, 0x11F000), "084c218be10302aa002940f9080040f9032940f960001fd6"),
    "eevee_native_item_effect": ((0x71CDF0, 0x71CCC0), "e80300aa098141393f05007161020054"),
    "eevee_native_evolution_context": ((0xB0C510, 0xB0C450), "f657bda9f44f01a9fd7b02a9fd830091334c40f9"),
    "eevee_native_item_evolution": ((0x728370, 0x728240), "f85fbca9f65701a9f44f02a9fd7b03a9fdc30091"),
    "eevee_native_level_evolution": ((0x728300, 0x7281D0), "f85fbca9f65701a9f44f02a9fd7b03a9fdc30091"),
    "eevee_native_start_evolution": ((0x83CEF0, 0x83CDC0), "ff0301d1f65701a9f44f02a9fd7b03a9fdc30091"),
    "eevee_native_species": ((0x724950, 0x724820), "004c40f9"),
    "eevee_native_learn_level_move": ((0x727800, 0x7276D0), "fc6fbaa9fa6701a9f85f02a9f65703a9f44f04a9"),
    "eevee_native_level_refresh": ((0xB05470, 0xB053B0), "f44fbea9fd7b01a9fd430091f403012ae1031f32"),
    "eevee_native_level_stats": ((0x176450, 0x1763E0), "f70f1cf8f65701a9f44f02a9fd7b03a9fdc30091"),
    "eevee_native_close_party": ((0x127700, 0x127700), "088040b9090500513f09007103010054"),
    "eevee_native_catch_bag_accept": ((0x919544, 0x919414), "68b641b969a201916bea42792a7968b86802088b5f010b6b"),
    "eevee_native_catch_item_count": ((0x919EC0, 0x919D90), "f657bda9f44f01a9fd7b02a9fd830091"),
    "eevee_native_catch_choice": ((0x82C690, 0x82C560), "f44fbea9fd7b01a9fd430091130040f9010840b9680e40f9010d00b91f0900b901010034"),
    "eevee_battle_item_setup_done": ((0xAA74E8, 0xAA7428), "fd7b49a9f44f48a9f65747a9f85f46a9"),
    "eevee_native_battle_roster": ((0xABE300, 0xABE240), "002c40f9080040f9015d43f920001fd6"),
    "eevee_native_move_count": ((0x726E60, 0x726D30), "f44fbea9fd7b01a9fd430091f30300aa604e40f9"),
    "eevee_native_tm_learned": ((0x2BEC60, 0x2BEB30), "ff4302d1f65706a9f44f07a9fd7b08a9fd030291"),
    "eevee_native_move_at": ((0x72C5C0, 0x72C490), "f50f1df8f44f01a9fd7b02a9fd830091f403012a"),
    "eevee_native_tm_index": ((0x71D580, 0x71D450), "e803002ae0031faa294300d029b110912a796078"),
    "eevee_native_tm_move": ((0x71D630, 0x71D500), "e8031faa294300d029b110912a7968785f21206b"),
    "eevee_native_tm_compatible": ((0x727500, 0x7273D0), "f50f1df8f44f01a9fd7b02a9fd830091f40300aa"),
    "eevee_native_knows_move": ((0x726EE0, 0x726DB0), "f44fbea9fd7b01a9fd430091f40300aa804e40f9"),
    "eevee_native_clear_move": ((0x726F90, 0x726E60), "f44fbea9fd7b01a9fd430091f303012a681e0012"),
    "eevee_native_learn_move": ((0x727000, 0x726ED0), "f70f1cf8f65701a9f44f02a9fd7b03a9fdc30091"),
    "eevee_native_candy_cost": ((0xB03F00, 0xB03E40), "e803022a02bc40f9620100b4097041b929010034"),
    "eevee_native_candy_can_use": ((0xB03F40, 0xB03E80), "f70f1cf8f65701a9f44f02a9fd7b03a9fdc30091"),
    "eevee_native_candy_apply": ((0xB04080, 0xB03FC0), "f50f1df8f44f01a9fd7b02a9fd830091f50302aa"),
    "eevee_native_encounter_item_type": ((0x1C48E0, 0x1C4870), "08f4e3791f0500716b01005408f0e37909310151"),
    "eevee_native_encounter_item_apply": ((0x1C4870, 0x1C4800), "e8031f2a091980523f0c0e710c0100543f300171"),
    "eevee_native_escape_zone_type": ((0x24A670, 0x24A540), "ff4301d1f65702a9f44f03a9fd7b04a9fd030191"),
    "eevee_native_escape_destination": ((0x24A600, 0x24A4D0), "ff8300d1fd7b01a9fd430091e0230091e1030032"),
    "eevee_native_escape_transfer": ((0x3430B0, 0x342F80), "ff8307d1ef3b146ded33156deb2b166de923176d"),
    "eevee_native_exp_share_enabled": ((0x1C6FE0, 0x1C6F70), "085c40b900010012c0035fd600000000"),
    "eevee_native_exp_share_set": ((0x1C6FD0, 0x1C6F60), "085c40b928000033085c00b9c0035fd6"),
    "eevee_native_summary_stats_refresh": ((0x96ADF0, 0x96AD30), "ff8304d1fc7b00f9f44f10a9fd7b11a9fd430491f30300aa"),
    "eevee_native_profile_update": ((0x96DA70, 0x96D9B0), "f30f1ef8fd7b01a9fd430091f30300aa684e42b9"),
    "eevee_native_alt_profile_update": ((0x96EEC0, 0x96EE00), "f30f1ef8fd7b01a9fd430091f30300aa684e42b9"),
    "eevee_native_profile_refresh": ((0x96CD60, 0x96CCA0), "ff4306d1e89300fdfc6f13a9fa6714a9f85f15a9"),
    "eevee_native_alt_profile_refresh": ((0x96F160, 0x96F0A0), "ffc305d1e88b00fdfc8f00f9fa6712a9f85f13a9"),
    "eevee_native_summary_layout": ((0x126670, 0x126670), "f44fbea9fd7b01a9fd43009109a855a94a0109cb"),
    "eevee_native_summary_layout_activate": ((0x3623C0, 0x362290), "f30f1ef8fd7b01a9fd430091f30300aa688a4139"),

    "eevee_native_summary_update": ((0x87C700, 0x87C5D0), "f30f1ef8fd7b01a9fd430091f30300aa684e42b9"),

    "eevee_native_item_construct": ((0x71C660, 0x71C530), "f44fbea9fd7b01a9fd430091f40300aa9f1e00f9"),
    "eevee_native_item_can_use": ((0xB04230, 0xB04170), "fc6fbaa9fa6701a9f85f02a9f65703a9f44f04a9"),
    "eevee_native_item_apply": ((0xB04860, 0xB047A0), "ffc301d1fc6f01a9fa6702a9f85f03a9f65704a9"),
    "eevee_native_item_consume": ((0x1C9490, 0x1C9360), "f50f1df8f44f01a9fd7b02a9fd830091343c0012"),
    "eevee_native_party_bind_card": ((0x95BED0, 0x95BE10), "f44fbea9fd7b01a9fd430091340040f9f30300aa"),
    "eevee_native_summary_refresh": ((0x87E190, 0x87E060), "ff8305d1fc6f10a9fa6711a9f85f12a9f65713a9"),
}


NO_INPUT_BRANCH_BITS = {
    "eevee_field_evolution_pressed": 14,
    "eevee_field_message_wait": 14,
    "eevee_message_page_wait": 14,
    "eevee_message_end_wait": 14,
    "eevee_catch_summary_wait": 14,
    "eevee_catch_result_text_wait": 14,
    "eevee_catch_dex_wait": 14,
    "eevee_dex_registration_wait": 14,
    "eevee_evolution_message_wait": 14,
    "eevee_level_up_exp_wait": 19,
    "eevee_level_up_stats_wait": 19,
}


def make_plan(main, code, symbols, externals):
    data = main.read_bytes()
    build = data[0x40:0x60].hex().upper()
    variant = BUILDS.index(build)
    sites = {name: labels[variant] for name, labels in HOOKS.items()}
    segments = [struct.unpack_from("<III", data, offset) for offset in (0x10, 0x20, 0x30)]
    file_offset, location, size = segments[0]
    packed_size, = struct.unpack_from("<I", data, 0x60)
    text = lz4.block.decompress(data[file_offset:file_offset + packed_size],
                                uncompressed_size=size)
    patches = []
    for name, site in sites.items():
        _, _, signature, displacement = HOOKS[name]
        expected = bytes.fromhex(signature)
        start = site - location + displacement
        if text[start:start + len(expected)] != expected:
            raise ValueError(f"{build}: unexpected instructions for {name}")
        patches.append({
            "offset": site, "expected": text[site-location:site-location+4].hex(),
            "replacement": "00000014",
            "relocations": [{"offset": 0, "kind": "aarch64_branch26", "target": "code",
                             "addend": symbols[name]}],
        })
    relocations = []
    for offset, kind, symbol in externals:
        if symbol == "eevee_mailbox":
            target, addend = "mailbox", 0
        elif symbol in ("eevee_native_party_open", "eevee_native_party_eligibility"):
            targets = {
                "eevee_native_party_open": ((0xAA5F70, 0xAA5EB0), "ff0301d1f65701a9f44f02a9fd7b03a9"),
                "eevee_native_party_eligibility": ((0xAA6E30, 0xAA6D70), "f70f1cf8f65701a9f44f02a9fd7b03a9"),
            }
            offsets, signature = targets[symbol]
            target, addend = "main", offsets[variant]
            expected = bytes.fromhex(signature)
            if text[addend:addend + len(expected)] != expected:
                raise ValueError(f"{build}: unexpected instructions for {symbol}")
        elif symbol == "eevee_native_party_swap":
            target, addend = "main", (0x875090, 0x874F60)[variant]
            if text[addend:addend + 16] != bytes.fromhex("ff4301d1f70b00f9f65702a9f44f03a9"):
                raise ValueError(f"{build}: unexpected native Party swap handler")
        elif symbol == "eevee_native_move_swap":
            target, addend = "main", (0x881900, 0x8817D0)[variant]
            if text[addend:addend + 24] != bytes.fromhex("f50f1df8f44f01a9fd7b02a9fd830091340040b9550040b9"):
                raise ValueError(f"{build}: unexpected native move swap handler")
        elif symbol == "eevee_native_move_id":
            target, addend = "main", (0x72C5C0, 0x72C490)[variant]
            if text[addend + 52:addend + 68] != bytes.fromhex("600a40f9028440b8e10b1b3210340094"):
                raise ValueError(f"{build}: unexpected native move ID getter")
        elif symbol == "eevee_native_move_select":
            target, addend = "main", (0xACA930, 0xACA870)[variant]
            if text[addend:addend + 24] != bytes.fromhex("f50f1df8f44f01a9fd7b02a9fd830091f403012af30300aa"):
                raise ValueError(f"{build}: unexpected native move handler")
        elif symbol == "eevee_field_fade_manager_page":
            target, addend = "main", 0x15FA000
        elif symbol == "eevee_evolution_inner_table":
            target, addend = "main", 0xF86000
        elif symbol == "eevee_field_evolution_handled":
            target, addend = "main", (0x2F8E3C, 0x2F8D0C)[variant]
            if text[addend:addend + 8] != bytes.fromhex("e003172afd7b45a9"):
                raise ValueError(f"{build}: unexpected field update return")
        elif symbol in ITEM_TARGETS:
            offsets, signature = ITEM_TARGETS[symbol]
            target, addend = "main", offsets[variant]
            expected = bytes.fromhex(signature)
            start = addend - location
            if text[start:start + len(expected)] != expected:
                raise ValueError(f"{build}: unexpected instructions for {symbol}")
        else:
            target, addend = "main", sites[RESUME[symbol]] + 4
        if symbol == "eevee_forced_close_list_done":
            addend += 0x1dc
        if symbol == "eevee_forced_close_alt_done":
            addend += 0x370
        if symbol == "eevee_forced_switch_accept":
            addend += 0x210
        if symbol == "eevee_direct_target_complete":
            addend += 0x6c
        if symbol in NO_INPUT_BRANCH_BITS:
            # Preserve the original TBZ or CBZ destination for the no-input path.
            bits = NO_INPUT_BRANCH_BITS[symbol]
            sign = 1 << (bits - 1)
            branch = addend - 4
            word, = struct.unpack_from("<I", text, branch - location)
            displacement = (word >> 5) & ((1 << bits) - 1)
            addend = branch + 4 * ((displacement ^ sign) - sign)
        relocations.append({"offset": offset, "kind": kind, "target": target, "addend": addend})
    return {
        "title_id": TITLE, "build_id": build, "module": "main", "format": 2,
        "layout": {
            "segments": [{"location": loc, "size": length} for _, loc, length in segments],
            "bss_size": struct.unpack_from("<I", data, 0x3C)[0],
        },
        "mailbox_size": 8192, "mailbox_epoch_offset": 4092,
        "patches": patches,
        "guest_code": {"bytes": code.hex(), "relocations": relocations},
    }


def read_elf_metadata(readelf, obj):
    symbols = {}
    for line in subprocess.check_output([readelf, "-s", obj], text=True).splitlines():
        fields = line.split()
        if len(fields) >= 8 and fields[-1] in HOOKS:
            symbols[fields[-1]] = int(fields[1], 16)
    if symbols.keys() != HOOKS.keys():
        raise ValueError("Missing helper entry points")
    externals = []
    pattern = re.compile(r"([0-9a-f]+)\s+[0-9a-f]+\s+(R_AARCH64_\S+)\s+[0-9a-f]+\s+(\S+)\s+\+\s+0$")
    for line in subprocess.check_output([readelf, "-r", obj], text=True).splitlines():
        if "R_AARCH64_" not in line:
            continue
        match = pattern.fullmatch(line.strip())
        if not match:
            raise ValueError(f"Unexpected relocation: {line}")
        offset, kind, symbol = match.groups()
        externals.append((int(offset, 16), RELOCATIONS[kind], symbol))
    return symbols, externals



def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--llvm-bin", type=Path, required=True)
    parser.add_argument("main", type=Path, nargs=2)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    tool_suffix = ".exe" if (args.llvm_bin / "clang.exe").exists() else ""
    with TemporaryDirectory() as temp:
        obj, binary = Path(temp) / "probe.o", Path(temp) / "probe.bin"
        subprocess.run([args.llvm_bin / ("clang" + tool_suffix), "--target=aarch64-none-elf",
                        "-c", root / "native/modules/eevee_battle_guest.S", "-o", obj], check=True)
        subprocess.run([args.llvm_bin / ("llvm-objcopy" + tool_suffix), "--dump-section",
                        f".text={binary}", obj], check=True)
        code = binary.read_bytes()
        # Format 2 runs outside Eden Duo's native instruction rewriter.
        for offset, (word,) in enumerate(struct.iter_unpack("<I", code)):
            if word >> 24 in (0xD4, 0xD5) and word != 0xD503201F:
                raise ValueError(f"Unsupported guest instruction at offset {offset * 4:#x}: {word:#010x}")
        symbols, externals = read_elf_metadata(args.llvm_bin / ("llvm-readelf" + tool_suffix), obj)
    plans = [make_plan(path, code, symbols, externals) for path in args.main]
    if {plan["build_id"] for plan in plans} != set(BUILDS):
        raise ValueError("Supply the distinct Eevee 1.0.0 and 1.0.2 main binaries")
    for plan in plans:
        path = root / "packages/PokemonLetsGoEevee/dualscreen/guest" / plan["build_id"] / "load-plan.json"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(plan, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
