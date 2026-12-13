// SPDX-License-Identifier: GPL-3.0-only
#include "third_party/xbrz/kayahr_xbrz.h"
#include "third_party/xbrz/wabt/wasm-rt-impl.h"

#include <stdlib.h>
#include <string.h>

bool EeveeScaleFightIcon(const uint8_t* source, uint8_t* target, unsigned scale) {
    if (scale < 2 || scale > 6)
        return false;
    w2c_kayahr__xbrz* instance = calloc(1, sizeof(*instance));
    if (!instance)
        return false;

    wasm_rt_init();
    bool ok = false;
    WASM_RT_SAVE_STACK_DEPTH();
    if (WASM_RT_SETJMP(g_wasm_rt_jmp_buf) == WASM_RT_TRAP_NONE) {
        wasm2c_kayahr__xbrz_instantiate(instance);
        w2c_kayahr__xbrz_init(instance, 100, 100, scale, 0);
        wasm_rt_memory_t* memory = w2c_kayahr__xbrz_memory(instance);
        memcpy(memory->data + w2c_kayahr__xbrz_getSourcePointer(instance), source, 100 * 100 * 4);
        w2c_kayahr__xbrz_scale(instance);
        memcpy(target, memory->data + w2c_kayahr__xbrz_getTargetPointer(instance), 100 * 100 * 4 * scale * scale);
        ok = true;
    }
    if (instance->w2c_memory.data)
        wasm2c_kayahr__xbrz_free(instance);
    wasm_rt_free();
    free(instance);
    return ok;
}
