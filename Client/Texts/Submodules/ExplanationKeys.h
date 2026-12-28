#pragma once
#include <array>
#include <string_view>

// Captions, buttons, units and value formats default to English. These keys
// are explanatory copy; their selected-language translations remain independent.
// The pause menu's Resume and Rewind values follow the selected language by the user's decision, and so do the names of
// the ways of playing (DifficultyStyles), which are the Korean ones in every language file for now.
inline constexpr auto ExplanationTextKeys = std::to_array<std::string_view>({
    "Editor.selectionHelp",
    "Editor.offsetAudioHelp", "Editor.timingHelp", "Editor.metadataHelp",
    "Editor.audioHelp", "Editor.analyzingAudio", "Editor.delayCutFormat", "Editor.curveValid", "Editor.curveNameError",
    "Editor.curvePositionFormat", "Editor.audioSelectionHelp", "Editor.discardChanges", "Editor.saveFailedMessage",
    "Editor.pasteFailedMessage", "Editor.noteAtLongEndFormat", "Editor.longNoteTicksFormat",
    "TaikoEditor.effectsHelp",
    "MusicSelect.createDifficultyError", "MusicSelect.createDifficultyExists",
    "MusicSelect.createDifficultyNameError", "MusicSelect.importFailedMessage", "MusicSelect.importPartialMessage",
    "MusicSelect.noDifficulties", "MusicSelect.catalogErrorPrefix", "MusicSelect.unsupportedModePrefix",
    "MusicSelect.patternErrorPrefix", "MusicSelect.unknownChartError",
    "Result.pauseUsed", "Result.rewindUsed", "Result.noHpData", "Result.noTimingData",
    "Gameplay.audioInitializationFailed", "Pause.preparing",
    "Pause.resumeValueFormat", "Pause.rewindValueFormat",
    "Options.windowError", "Options.inputError", "Options.noDrivers",
    "Options.saveError", "Options.audioError", "Options.outputFallback", "Options.driverUnavailable",
    "Options.loadWarning", "Options.audioRestart",
    "Startup.decodeError", "Startup.logNote", "Startup.watchTitle",
    "Records.loading", "Records.saving", "Records.saved", "Records.saveError", "Records.saveFailedMessage",
    "Records.openFailedMessage", "Records.loadError",
    "SongFilter.invalidNotes", "SongFilter.invalidBpm", "SongFilter.invalidJudgeLevel",
    "SongFilter.invalidDifficulty", "SongFilter.invalidHp", "SongFilter.invalidLength", "SongFilter.reversedRange",
    "Favorites.noPattern", "Favorites.hint", "Favorites.empty", "Favorites.error", "Favorites.nameTooLong",
    "RecordFilter.error",
    "OsuImport.hint", "OsuImport.none", "OsuImport.exists", "OsuImport.failed",
    "SongMenu.deleteDifficultyMessage", "SongMenu.deleteSongMessage", "SongMenu.deleteFailedMessage",
    "SongMenu.openFolderFailedMessage",
    "PlayOptions.invalidValue",
    "VideoExport.leaveMessage", "VideoExport.savedMessage", "VideoExport.diskFullMessage",
    "VideoExport.accessDeniedMessage", "VideoExport.noEncoderMessage", "VideoExport.sizeMessage",
    "VideoExport.failedMessage",
    "Screenshot.savedMessage", "Screenshot.busyMessage", "Screenshot.diskFullMessage", "Screenshot.accessDeniedMessage",
    "Screenshot.unreadableMessage", "Screenshot.failedMessage",
    "DifficultyStyles.oneHand", "DifficultyStyles.bunupOneHand", "DifficultyStyles.rolling1",
    "DifficultyStyles.bunupRolling1", "DifficultyStyles.kkdd1", "DifficultyStyles.rolling2",
    "DifficultyStyles.bunupRolling2", "DifficultyStyles.kkdd2", "DifficultyStyles.hansonHoksa1",
    "DifficultyStyles.bunupHoksa1", "DifficultyStyles.ibokyeokdanHoksa1", "DifficultyStyles.hansonHoksa2",
    "DifficultyStyles.bunupHoksa2", "DifficultyStyles.ibokyeokdanHoksa2", "DifficultyStyles.bubunYangta",
    "DifficultyStyles.bunupBubunYangta", "DifficultyStyles.ibokyeokdanBubunYangta", "DifficultyStyles.wanjeonYangta",
    "DifficultyStyles.rollcheori", "DifficultyStyles.maibachiHansonHoksa1", "DifficultyStyles.maibachiBunupHoksa1",
    "DifficultyStyles.maibachiIbokyeokdanHoksa1", "DifficultyStyles.maibachiBubunYangta", "DifficultyStyles.maibachiBunupBubunYangta",
    "DifficultyStyles.maibachiIbokyeokdanBubunYangta", "DifficultyStyles.maibachiRollcheori"
});
