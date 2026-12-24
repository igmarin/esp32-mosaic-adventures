// SPDX-License-Identifier: Apache-2.0

#include "presence_model.h"

void presence_model_init(presence_model_t *model, uint32_t away_ms, uint32_t warmup_ms, uint32_t now_ms)
{
    *model = (presence_model_t){
        .away_ms = away_ms,
        .warmup_ms = warmup_ms,
        .mark_ms = now_ms,
        .warming_up = true,
        .state = PRESENCE_PRESENT,
    };
}

presence_update_t presence_model_update(presence_model_t *model, bool motion, uint32_t now_ms)
{
    /* Unsigned differences stay right when the counter wraps. The end of the warm-up and the away
     * state are latched, so a later wrap cannot bring either back. */
    if (model->warming_up) {
        if (now_ms - model->mark_ms < model->warmup_ms) {
            return (presence_update_t){.state = model->state};
        }
        model->warming_up = false;
        model->mark_ms += model->warmup_ms;
    }
    if (model->state == PRESENCE_PRESENT && now_ms - model->mark_ms >= model->away_ms) {
        model->state = PRESENCE_AWAY;
    }

    bool arrived = false;
    if (motion) {
        arrived = model->state == PRESENCE_AWAY;
        model->state = PRESENCE_PRESENT;
        model->mark_ms = now_ms;
    }
    return (presence_update_t){.state = model->state, .arrived = arrived};
}
