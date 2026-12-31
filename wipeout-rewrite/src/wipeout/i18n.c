#include "i18n.h"

language_t i18n_language = LANG_EN;

static const char *const i18n_strings[LANG_COUNT][STR_COUNT] = {
	[LANG_EN] = {
#define X(id, en, pl) [id] = en,
		I18N_STRINGS(X)
#undef X
	},
	[LANG_PL] = {
#define X(id, en, pl) [id] = pl,
		I18N_STRINGS(X)
#undef X
	},
};

void i18n_set_language(language_t language) {
	if (language < 0 || language >= LANG_COUNT) {
		language = LANG_EN;
	}
	i18n_language = language;
}

const char *i18n(str_id_t id) {
	if (id < 0 || id >= STR_COUNT) {
		return "";
	}
	return i18n_strings[i18n_language][id];
}
