// Minimal runtime localisation table (zh-Hans / en / ja) with English fallback.
#pragma once

namespace ipsnd {

enum Lang { LANG_ZH = 0, LANG_EN = 1, LANG_JA = 2 };

enum StrId {
    S_OPEN,
    S_PLAY,
    S_STOP,
    S_EXPORT,
    S_REPLACE,
    S_SAVEAS,
    S_LOG,
    S_ALLOW,
    S_COL_ORD,
    S_COL_SEG,
    S_COL_IDX,
    S_COL_RATE,
    S_COL_BYTES,
    S_COL_DUR,
    S_FILTER_ALL,
    S_FILTER_PSPSND,
    S_FILTER_WAV,
    S_FILTER_BIN,
    S_TITLE_OPENFAIL,
    S_LABEL_LOG,
    S_TITLE_EXPORTFAIL,
    S_TITLE_REPLACEFAIL,
    S_TITLE_REBUILDFAIL,
    S_ERR_WRITE_OUT,
    S_TITLE_SAVEFAIL,
    S_TIP,
    S_SELECT_FIRST,
    S_ST_HINT,
    S_ST_HINT_RAW,
    S_ST_MAIN,
    S_ST_PLAYING,
    S_ST_EXPORTED,
    S_ST_REPL_SAME,
    S_ST_REPL_REBUILT,
    S_ST_SAVED,
    S_NOFILE,
    S_LANG_NAME,
    // v0.5.0: deferred editing (stage several replacements, rebuild the index once)
    S_APPLY,
    S_REVERT,
    S_COL_STATE,
    S_ST_MARK,
    S_TITLE_APPLYFAIL,
    S_ERR_NOPENDING,
    S_ST_STAGED_ONE,
    S_ST_STAGED,
    S_ST_APPLIED,
    S_TITLE_CONFIRM,
    S_CONFIRM_DISCARD,
    S_ST_DISCARDED,
    S_ST_READY,
    S_COUNT
};

const wchar_t* T(StrId id);

Lang get_lang();
void set_lang(Lang lang);
Lang detect_lang();                       // from the Windows UI language
void load_pref(const char* exePath);      // IndexPSPSNDEditor.ini next to the exe
void save_pref(const char* exePath);

}  // namespace ipsnd
