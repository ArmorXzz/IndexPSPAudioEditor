// Minimal runtime localisation table (zh-Hans / en / ja) with English fallback.
#pragma once

#include <string>

namespace ipsaudio {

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
    // v0.6.0: notes, PSPBGM tracks, loop editing
    S_NOTE,
    S_NOTE_SAVE,
    S_NOTE_HINT,
    S_COL_NOTE,
    S_COL_TRACK,
    S_COL_SAMPLES,
    S_COL_LOOP_START,
    S_COL_LOOP_BODY,
    S_LOOP_START,
    S_LOOP_END,
    S_LOOP_SAVE,
    S_EXPORT_AT3,
    S_EXPORT_WAV,
    S_PAGE_SND,
    S_PAGE_BGM,
    S_KIND_PSPSND,
    S_KIND_PSPBGM,
    S_ST_TRACKS,
    S_ST_LOOP_SAVED,
    S_ST_LOOP_BAD,
    S_ST_NOTE_SAVED,
    S_ST_BGM_STAGED,
    S_TITLE_LOOPFAIL,
    S_TITLE_BGMFAIL,
    S_ERR_NOFFMPEG,
    S_ST_BGM_PLAYING,
    S_ERR_PICK_BGM,
    S_FILTER_AT3,
    S_NOTE_HINT_BGM,
    S_REPLACE_AT3,
    S_TITLE_DECODER,
    S_PICK_DECODER,
    S_DECODER_SAVED,
    S_ST_PLAYFAIL,
    S_COL_INTRO,
    S_COL_LOOP_END,
    S_LOOP_HINT,
    S_ST_LOOP_TIME,
    S_LOOP_INFO,  // intro/body summary
    S_LOOP_PLAY,        // BGM: follow the track's loop points while previewing
    S_LOOP_PLAY_SND,    // PSPSND: repeat between the sample's loop markers
    S_LOOP_INFO_SND,    // PSPSND: "no loop points" info line
    S_ST_LOOP_CLEARED,  // PSPSND: loop markers removed
    S_PAUSE,
    S_RESUME,
    S_LOOP_MODE,
    S_ST_LOOP_A,
    S_ST_LOOP_B,
    S_ST_BGM_ENCODED,
    S_TAB_SND,
    S_TAB_BGM,
    S_COL_OP,
    S_OP_REVERT,
    S_SAVE_EXPORT,
    S_ST_APPLY_PENDING,
    S_ST_SAVED_FILE,
    S_ST_REVERTED,
    S_MARK_MENU,
    S_MARK_NONE,
    S_MARK_TODO,
    S_MARK_CHECK,
    S_MARK_IDEA,
    S_APPEND,
    S_RATE,
    S_ST_APPENDED,
    S_TITLE_APPENDFAIL,
    S_TAB_OTHER,
    S_COL_NAME,
    S_COL_FORMAT,
    S_COL_CH,
    S_COL_BITS,
    S_ST_SCANNED,
    S_NOTE_HINT_OTHER,
    S_OPEN_FOLDER,
    S_EXPORT_LOOP_TITLE,
    S_EXPORT_LOOP_ASK,
    S_EXPORT_LOOP_TIMES,
    S_ASK_EXPORT_AT3,   // BGM WAV export: ask whether to keep the AT3 too
    S_ST_EXPORTED_AT3,  // status line when both WAV and AT3 were written
    S_EXPORT_DONE_TITLE,    // message box title after a successful export
    S_EXPORT_DONE_WAV,      // "WAV exported:\n%ls"
    S_EXPORT_DONE_AT3,      // "AT3 exported:\n%ls"
    S_EXPORT_DONE_WAV_AT3,  // "WAV exported:\n%ls\nAT3 also written:\n%ls"
    S_EXPORT_DONE_BIN,      // "Saved and exported:\n%ls (%zu bytes)"
    S_RATE_ORIG,            // rate dropdown: keep the sample's original rate
    S_RATE_CUSTOM,          // rate dropdown: custom sample rate
    S_RATE_BAD,             // error: custom sample rate out of range
    // --- v0.15.0: A-B loop editor window (modal) and loading overlay ---
    S_AB_EDIT,              // button that opens the A-B loop editor window
    S_AB_TITLE,             // A-B loop editor window title
    S_AB_A,                 // label: loop start (A)
    S_AB_B,                 // label: loop end (B)
    S_AB_HINT,              // usage hint inside the A-B window
    S_AB_PREVIEW,           // button: preview the A-B loop
    S_AB_STOP,              // button: stop preview
    S_AB_SET_A,             // button: set A to the preview position
    S_AB_SET_B,             // button: set B to the preview position
    S_AB_RESET,             // button: reset A/B to the stored loop
    S_AB_CLEAR,             // button: remove the loop (play once)
    S_AB_NO_LOOP,           // info: this item has no loop yet (one-shot)
    S_AB_NO_LOOP_SND,       // info: SND sample without loop (%u samples)
    S_AB_BAD_ORDER,         // error: A must come before B
    S_AB_BAD_RANGE,         // error: outside the audio (%u samples)
    S_AB_APPLIED,           // status: loop staged (%ls - %ls)
    S_AB_CLEARED,           // status: loop removed
    S_AB_NOWAVE,            // note: waveform unavailable (no decoder)
    S_AB_INFO,              // window subtitle: rate %u Hz, %u samples (%ls)
    S_AB_OK,                // button: apply the loop points
    S_AB_CANCEL,            // button: close without applying
    S_LOAD_TITLE,           // loading overlay heading
    S_LOAD_READ,            // loading stage: reading / decoding source audio
    S_LOAD_RESAMPLE,        // loading stage: resampling
    S_LOAD_ENCODE,          // loading stage: PS-ADPCM encoding
    S_LOAD_ENCODE_AT3,      // loading stage: ATRAC3+ encoding (at3tool)
    S_LOAD_WRITE,           // loading stage: writing the output
    S_LOAD_OTHER,           // loading stage: generic
    S_LOAD_WAV,             // loading stage: decoding audio for the waveform
    // --- v0.16.0: loudness matching, level meter, snapshots ---
    S_LOUD_BTN,
    S_LOUD_TITLE,
    S_LOUD_ENABLE,
    S_LOUD_METRIC,
    S_LOUD_RMS,
    S_LOUD_PEAK,
    S_LOUD_TARGET,
    S_LOUD_TOL,
    S_LOUD_BOOST,
    S_LOUD_CUT,
    S_LOUD_CEIL_ON,
    S_LOUD_CEIL,
    S_LOUD_SCOPE,
    S_LOUD_SND_REP,
    S_LOUD_SND_APP,
    S_LOUD_BGM_REP,
    S_LOUD_BGM_APP,
    S_LOUD_LAST,
    S_LOUD_LAST_NONE,
    S_LOUD_RES_NONE,
    S_LOUD_RES_RANGE,
    S_LOUD_RES_ADJ,
    S_LOUD_RES_CEIL,
    S_LOUD_LAST_FMT,
    S_LOUD_HINT,
    S_LOUD_BAD,
    S_LOUD_RESET,
    S_LOUD_ST_ADJ,
    S_LOUD_ST_RANGE,
    S_LOUD_ST_CEIL,
    S_METER_TITLE,
    S_METER_PEAK,
    S_METER_RMS,
    S_METER_IDLE,
    S_METER_PLAY,
    S_SNAP_BTN,
    S_SNAP_TITLE,
    S_SNAP_SAVE,
    S_SNAP_RESTORE,
    S_SNAP_DELETE,
    S_SNAP_OPEN_DIR,
    S_SNAP_CLOSE,
    S_SNAP_NAME,
    S_SNAP_HINT,
    S_SNAP_EMPTY,
    S_SNAP_SAVED_MSG,
    S_SNAP_RESTORED,
    S_SNAP_BADFILE,
    S_SNAP_NEED_ORIG,
    S_SNAP_CONFIRM_RESTORE,
    S_SNAP_CONFIRM_DELETE,
    S_SNAP_OVERWRITE,
    S_SNAP_DELETED,
    S_SNAP_ERR,
    S_SNAP_INFO_FMT,
    S_SNAP_DEFAULT,
    S_LOUD_MANUAL,
    S_LOUD_MANUAL_DB,
    S_LOUD_RES_MANUAL,
    S_LOUD_ST_MANUAL,
    S_SWITCH_ASK,
    S_PSPBGM_FOUND,
    S_PSPBGM_PICK,
    S_PSPBGM_COL_IDX,
    S_PSPBGM_COL_NAME,
    S_PSPBGM_COL_RATE,
    S_PSPBGM_COL_DUR,
    S_PSPBGM_COL_LOOP,
    S_PSPBGM_ERR,
    S_PSPBGM_SRC,
    S_PSPBGM_LOCAL,
    S_IMPORT_DECODEFAIL,
    S_OTHER_PLAYFAIL,
    S_FILTER_AUDIO,
    S_COUNT
};

const wchar_t* T(StrId id);

Lang get_lang();
void set_lang(Lang lang);
Lang detect_lang();                       // from the Windows UI language
void load_pref(const char* exePath);      // IndexPSPAudioEditor.ini next to the exe
void save_pref(const char* exePath);
// Extra keys in the same ini file (for example "decoder").
std::string pref_get(const char* exePath, const char* key);
void pref_set(const char* exePath, const char* key, const std::string& value);

}  // namespace ipsaudio
