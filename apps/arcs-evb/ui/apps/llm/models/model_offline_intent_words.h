#ifndef __MODEL_OFFLINE_INTENT_WORDS_H__
#define __MODEL_OFFLINE_INTENT_WORDS_H__

#include <stdbool.h>

#include "model_voice.h"

bool model_offline_intent_words_match(const char *command, model_voice_offline_intent_t *intent, int *tone_id);

#endif
