#include "../TestFailureReporting.h"
#include "Submodules/ContractCases.h"
#include "Submodules/TestCases.h"
#include <cstdlib>
#include <exception>
#include <functional>
#include <iostream>
#include <optional>
#include <string_view>
#include <vector>

using namespace tests;

int main(const int argumentCount, char *arguments[])
{
    ReportTestFailuresWithoutWindows();
    std::optional<std::filesystem::path> catalogRoot;
    std::optional<std::filesystem::path> traceDirectory;
    std::string_view filter;
    bool listOnly = false;
    constexpr std::string_view ContractOption = "--contract-test=";
    if (argumentCount == 2 && std::string_view(arguments[1]).starts_with(ContractOption))
    {
        // A second run for a contract test (ContractCases.h): the call ends the process, so returning is a failure.
        const auto name = std::string_view(arguments[1]).substr(ContractOption.size());
        const bool known = BreakContract(name);
        std::cerr << (known ? "The contract case returned: " : "Unknown contract case: ") << name << '\n';
        return EXIT_FAILURE;
    }
    for (int i = 1; i < argumentCount; ++i)
    {
        const std::string_view argument = arguments[i];
        if (argument == "--catalog-root" && i + 1 < argumentCount)
            catalogRoot = std::filesystem::path(arguments[++i]);
        else if (argument == "--trace-dir" && i + 1 < argumentCount)
            traceDirectory = std::filesystem::path(arguments[++i]);
        else if (argument == "--filter" && i + 1 < argumentCount)
            filter = arguments[++i];
        else if (argument == "--list")
            listOnly = true;
        else
        {
            std::cerr << "Usage: YOUMU.Rhythm.Tests [--catalog-root path] [--trace-dir path] [--filter substring] "
                         "[--list]\n";
            return EXIT_FAILURE;
        }
    }
    struct TestCase
    {
        std::string_view name;
        std::function<void()> run;
    };
    std::vector<TestCase> tests{
        {"TestSongSearchAndMetadata", TestSongSearchAndMetadata},
        {"TestSongSearchChartNames", TestSongSearchChartNames},
        {"TestSongBaseBpmSort", TestSongBaseBpmSort},
        {"TestSongFilters", TestSongFilters},
        {"TestSongFavoritesPersistence", TestSongFavoritesPersistence},
        {"TestSongFavoritesMigration", TestSongFavoritesMigration},
        {"TestContractReport", TestContractReport},
        {"TestJsonReader", TestJsonReader},
        {"TestSongFavoriteSelection", TestSongFavoriteSelection},
        {"TestSongDeletionPlan", TestSongDeletionPlan},
        {"TestPlayedNotes", TestPlayedNotes},
        {"TestChartBeats", TestChartBeats},
        {"TestTimedChart", TestTimedChart},
        {"TestOsuChartLoading", TestOsuChartLoading},
        {"TestOsuRecordReplay", TestOsuRecordReplay},
        {"TestOsuDifficulty", TestOsuDifficulty},
        {"TestOsuChartLoadingRepeats", TestOsuChartLoadingRepeats},
        {"TestDifficultyMeasure", TestDifficultyMeasure},
        {"TestDifficultyTable", TestDifficultyTable},
        {"TestDifficultyDetails", TestDifficultyDetails},
        {"TestDifficultyStore", TestDifficultyStore},
        {"TestDifficultyQueue", TestDifficultyQueue},
        {"TestDifficultyQueueChoice", TestDifficultyQueueChoice},
        {"TestDifficultyRemeasure", TestDifficultyRemeasure},
        {"TestDifficultySort", TestDifficultySort},
        {"TestSongDifficulties", TestSongDifficulties},
        {"TestDifficultyRates", TestDifficultyRates},
        {"TestRateConversion", TestRateConversion},
        {"TestDifficultyStoreRates", TestDifficultyStoreRates},
        {"TestDifficultyQueueRates", TestDifficultyQueueRates},
        {"TestSongDifficultiesRates", TestSongDifficultiesRates},
        {"TestDifficultyBasis", TestDifficultyBasis},
        {"TestDifficultyTypeOfTheEasiest", TestDifficultyTypeOfTheEasiest},
        {"TestDifficultyStoreBefore", TestDifficultyStoreBefore},
        {"TestDifficultyBasisManyCharts", TestDifficultyBasisManyCharts},
        {"TestDifficultyStoreHeld", TestDifficultyStoreHeld},
        {"TestDifficultyManyCharts", TestDifficultyManyCharts},
        {"TestHpFormat", TestHpFormat},
        {"TestHpTimingRecovery", TestHpTimingRecovery},
        {"TestHpCompositeSettlements", TestHpCompositeSettlements},
        {"TestHpGaugeRules", TestHpGaugeRules},
        {"TestHpFloating", TestHpFloating},
        {"TestHpShownWhateverIsMissed", TestHpShownWhateverIsMissed},
        {"TestHpShownAfterLastNote", TestHpShownAfterLastNote},
        {"TestOtherHpGaugeSet", TestOtherHpGaugeSet},
        {"TestHpRunOut", TestHpRunOut},
        {"TestHpRunOutStress", TestHpRunOutStress},
        {"TestHpSessionReplayAndClear", TestHpSessionReplayAndClear},
        {"TestHpLongRuntime", TestHpLongRuntime},
        {"TestEmptyHpEligibility", TestEmptyHpEligibility},
        {"TestHpDeactivationAndHistory", TestHpDeactivationAndHistory},

        {"TestAcceleratedClockAndWindows", TestAcceleratedClockAndWindows},
        {"TestTaikoPlayOptions", TestTaikoPlayOptions},
        {"TestOptionsForPlay", TestOptionsForPlay},
        {"TestDrawnSeedIsKept", TestDrawnSeedIsKept},
        {"TestPersistentRecordConditions", TestPersistentRecordConditions},
        {"TestStoredOptionsShowCurrentMarks", TestStoredOptionsShowCurrentMarks},
        {"TestOldRecordSchemaDeleted", TestOldRecordSchemaDeleted},
        {"TestRecordOldRulesDeleted", TestRecordOldRulesDeleted},
        {"TestRecordModeOptions", TestRecordModeOptions},
        {"TestRecordResultDetail", TestRecordResultDetail},
        {"TestRecordSchemaUpgrade", TestRecordSchemaUpgrade},
        {"TestRecordPageReads", TestRecordPageReads},
        {"TestRecordJudgementsKept", TestRecordJudgementsKept},
        {"TestRecordOrder", TestRecordOrder},
        {"TestRecordOrderPages", TestRecordOrderPages},
        {"TestRecordOrderManyRecords", TestRecordOrderManyRecords},
        {"TestRecordOptionText", TestRecordOptionText},
        {"TestLocalOffsetStore", TestLocalOffsetStore},
        {"TestLocalOffsetFollowsChart", TestLocalOffsetFollowsChart},
        {"TestReplaceWholeFile", TestReplaceWholeFile},
        {"TestReplaceFromManyThreads", TestReplaceFromManyThreads},
        {"TestLocalOffsetSetWhileRead", TestLocalOffsetSetWhileRead},
        {"TestLocalOffsetUnreadable", TestLocalOffsetUnreadable},
        {"TestChartSaveWhileRead", TestChartSaveWhileRead},
        {"TestDifficultyOfSavedFile", TestDifficultyOfSavedFile},
        {"TestTimerTimelineShift", TestTimerTimelineShift},
        {"TestRecordFilters", TestRecordFilters},
        {"TestCurrentOptionsCompared", TestCurrentOptionsCompared},
        {"TestCurrentOptionsWithoutSeed", TestCurrentOptionsWithoutSeed},
        {"TestCurrentOptionsAccelerateBpm", TestCurrentOptionsAccelerateBpm},
        {"TestCurrentOptionsExactNumbers", TestCurrentOptionsExactNumbers},
        {"TestCurrentOptionsDraft", TestCurrentOptionsDraft},
        {"TestSampleRestartGateMixerPeriods", TestSampleRestartGateMixerPeriods},
        {"TestSampleRestartGateDenseTicks", TestSampleRestartGateDenseTicks},
        {"TestTimelineCursorHorizon", TestTimelineCursorHorizon},
        {"TestTimelineCursorMoves", TestTimelineCursorMoves},
        {"TestScreenMarkThinning", TestScreenMarkThinning},
        {"TestScreenshotNames", TestScreenshotNames},
        {"TestVideoNames", TestVideoNames},
        {"TestExportPlan", TestExportPlan},
        {"TestScreenshotNotices", TestScreenshotNotices},
        {"TestScreenshotSteps", TestScreenshotSteps},
        {"TestToastMotion", TestToastMotion},
        {"TestNoticeFade", TestNoticeFade},
        {"TestIntervalRangeQueries", TestIntervalRangeQueries},
        {"TestLongViewportIndexEdits", TestLongViewportIndexEdits},
        {"TestUnusedChartSoundsAreNotPrepared", TestUnusedChartSoundsAreNotPrepared},
        {"TestAccuracySixDecimalPrecision", TestAccuracySixDecimalPrecision},
        {"TestPlayResultCollection", TestPlayResultCollection},
        {"TestLivePlayStatistics", TestLivePlayStatistics},
        {"TestComboEventOrder", TestComboEventOrder},
        {"TestBigNoteCountsOnce", TestBigNoteCountsOnce},
        {"TestPerfectScoresFull", TestPerfectScoresFull},
        {"TestLongResultCompletionAndReset", TestLongResultCompletionAndReset},
        {"TestPartialLongNotesCountAsOk", TestPartialLongNotesCountAsOk},
        {"TestLongNoteCompletionGrade", TestLongNoteCompletionGrade},
        {"TestRewindJudgementsAndTrace", TestRewindJudgementsAndTrace},
        {"TestLongNoteRewindState", TestLongNoteRewindState},
        {"TestRetireAndRetryEligibility", TestRetireAndRetryEligibility},
        {"TestLastHitLook", TestLastHitLook},
        {"TestLastHitLookFollowsState", TestLastHitLookFollowsState},
        {"TestLastHitLookOptions", TestLastHitLookOptions},
        {"TestLastHitOfOtherNotes", TestLastHitOfOtherNotes},
        {"TestReplayHeldKeysWithoutInput", TestReplayHeldKeysWithoutInput},
        {"TestRewindAfterLostKey", TestRewindAfterLostKey},
        {"TestReplayIdleFrames", TestReplayIdleFrames},
        {"TestReplayTransport", TestReplayTransport},
        {"TestRewindIntoCountIn", TestRewindIntoCountIn},
        {"TestRandomCountInsReplay", TestRandomCountInsReplay},
        {"TestReplayPlaybackStates", TestReplayPlaybackStates},
        {"TestReplayCues", TestReplayCues},
        {"TestRecordedHp", TestRecordedHp},
        {"TestReplayAttemptLifetime", TestReplayAttemptLifetime},
        {"TestReplayFormat", TestReplayFormat},
        {"TestReplayFormatDamage", TestReplayFormatDamage},
        {"TestReplayKeyColumns", TestReplayKeyColumns},
        {"TestReplayChangedBytes", TestReplayChangedBytes},
        {"TestReplayLongChart", TestReplayLongChart},
        {"TestRecordReplayCheck", TestRecordReplayCheck},
        {"TestChartVersionTransitions", TestChartVersionTransitions},
        {"TestChartVersionSources", TestChartVersionSources},
        {"TestPlayOfSavedChart", TestPlayOfSavedChart},
        {"TestChartVersionStress", TestChartVersionStress},
        {"TestRecordsFollowChart", TestRecordsFollowChart},
        {"TestReplayRecordStore", TestReplayRecordStore},
        {"TestYmeSyntax", TestYmeSyntax},
        {"TestOverallSpeed", TestOverallSpeed},
        {"TestShortestNumberText", TestShortestNumberText},
        {"TestRuntimeAutomationRecovery", TestRuntimeAutomationRecovery},
        {"TestEditorCompiledSpeedBounds", TestEditorCompiledSpeedBounds},
        {"TestEditorCurveFallback", TestEditorCurveFallback},
        {"TestNoteSpeedFaultDiagnostic", TestNoteSpeedFaultDiagnostic},
        {"TestEffectKinds", TestEffectKinds},
        {"TestEffectValidationConsistency", TestEffectValidationConsistency},
        {"TestUntimeableLinesAreIgnored", TestUntimeableLinesAreIgnored},
        {"TestEditorRefusesUntimeablePositions", TestEditorRefusesUntimeablePositions},
        {"TestTimelineTryQueries", TestTimelineTryQueries},
        {"TestYmeLineDiagnostics", TestYmeLineDiagnostics},
        {"TestScrollAutomationFailures", TestScrollAutomationFailures},
        {"TestInterpolationOperators", TestInterpolationOperators},
        {"TestSceneStateBoundaries", TestSceneStateBoundaries},
        {"TestMusicPlayerTransport", TestMusicPlayerTransport},
        {"TestMusicPlaylistSteps", TestMusicPlaylistSteps},
        {"TestJudgementScalingAndInterpolation", TestJudgementScalingAndInterpolation},
        {"TestRhythmTimerClockMapping", TestRhythmTimerClockMapping},
        {"TestLaneFocusRules", TestLaneFocusRules},
        {"TestExpiredInputOrdering", TestExpiredInputOrdering},
        {"TestAuthoritativeHeldInputs", TestAuthoritativeHeldInputs},
        {"TestMappedLaneInput", TestMappedLaneInput},
        {"TestInvalidLaneMapping", TestInvalidLaneMapping},
        {"TestPlayGameModeRegistry", TestPlayGameModeRegistry},
        {"TestLargeNoteSoundState", TestLargeNoteSoundState},
        {"TestHoldTicksAreExactlyOnce", TestHoldTicksAreExactlyOnce},
        {"TestInternedNameTables", TestInternedNameTables},
        {"TestLongNoteRemainsInScrollSnapshotUntilItsTail", TestLongNoteRemainsInScrollSnapshotUntilItsTail},
        {"TestOverlappingLongTrailIsNotHiddenByShorterNote", TestOverlappingLongTrailIsNotHiddenByShorterNote},
        {"TestTaikoRollAndTickRollRules", TestTaikoRollAndTickRollRules},
        {"TestCountOnlyRollHeadJudgements", TestCountOnlyRollHeadJudgements},
        {"TestDengDengEitherStart", TestDengDengEitherStart},
        {"TestMeasureLineScrollEffects", TestMeasureLineScrollEffects},
        {"TestBalloonDengDengAndBuzzRules", TestBalloonDengDengAndBuzzRules},
        {"TestTimingAccuracyAndSessionAggregation", TestTimingAccuracyAndSessionAggregation},
        {"TestBadRecovery", TestBadRecovery},
        {"TestReleaseIsNotEarlyBad", TestReleaseIsNotEarlyBad},
        {"TestWrongColourPoor", TestWrongColourPoor},
        {"TestTickRollLastTickWindow", TestTickRollLastTickWindow},
        {"TestPoorSettlesNote", TestPoorSettlesNote},
        {"TestLateBadSettlesNote", TestLateBadSettlesNote},
        {"TestBadPoorSequences", TestBadPoorSequences},
        {"TestRollHeadPressIsNotJudged", TestRollHeadPressIsNotJudged},
        {"TestTickRollFocusAgainstNextNote", TestTickRollFocusAgainstNextNote},
        {"TestFilledRollGivesNextNoteItsInput", TestFilledRollGivesNextNoteItsInput},
        {"TestUnfilledRollKeepsFocus", TestUnfilledRollKeepsFocus},
        {"TestRollFocusMovesWithTime", TestRollFocusMovesWithTime},
        {"TestRollFocusBeforeLongNote", TestRollFocusBeforeLongNote},
        {"TestRollFocusRewind", TestRollFocusRewind},
        {"TestOtherLongNotesKeepFocusRules", TestOtherLongNotesKeepFocusRules},
        {"TestNoteAtLongNoteEnd", TestNoteAtLongNoteEnd},
        {"TestRollFocusManyNotes", TestRollFocusManyNotes},
        {"TestAutoPlayIsPerfect", TestAutoPlayIsPerfect},
        {"TestAutoPlayCountedHits", TestAutoPlayCountedHits},
        {"TestAutoPlayAfterLongNotes", TestAutoPlayAfterLongNotes},
        {"TestAutoPlayHardCharts", TestAutoPlayHardCharts},
        {"TestAutoPlayImpossibleCharts", TestAutoPlayImpossibleCharts},
        {"TestAutoPlayKeys", TestAutoPlayKeys},
        {"TestAutoPlayModeWithoutPlan", TestAutoPlayModeWithoutPlan},
        {"TestAutoPlayEnd", TestAutoPlayEnd},
        {"TestAutoPlayLaunch", TestAutoPlayLaunch},
        {"TestAutoPlayLongChart", TestAutoPlayLongChart},
        {"TestPoorSingleNoteAccuracy", TestPoorSingleNoteAccuracy},
        {"TestPoorLargeNoteAccuracy", TestPoorLargeNoteAccuracy},
        {"TestBuzzTickColorFocus", TestBuzzTickColorFocus},
        {"TestPurpleNoteBothOrders", TestPurpleNoteBothOrders},
        {"TestCountedLongNoteAccuracyAndSyntax", TestCountedLongNoteAccuracyAndSyntax},
        {"TestTickAndHoldAccuracy", TestTickAndHoldAccuracy},
        {"TestDenseBuzzLateGoodHead", TestDenseBuzzLateGoodHead},
        {"TestMusicalSubdivisionTicksFollowTempo", TestMusicalSubdivisionTicksFollowTempo},
        {"TestTaikoClosedTailTicks", TestTaikoClosedTailTicks},
        {"TestLongNoteKeepsFirstHead", TestLongNoteKeepsFirstHead},
        {"TestLongNoteOverlapRule", TestLongNoteOverlapRule},
        {"TestUncomputableLongNotesAreRemoved", TestUncomputableLongNotesAreRemoved},
        {"TestTaikoUsesOneLaneForEveryNoteType", TestTaikoUsesOneLaneForEveryNoteType},
        {"TestTaikoInputBindings", TestTaikoInputBindings},
        {"TestModeInputOverrides", TestModeInputOverrides},
        {"TestRuntimeGlobalOffset", TestRuntimeGlobalOffset},
        {"TestIndexedHitSoundChanges", TestIndexedHitSoundChanges},
        {"TestSpecialNoteSoundOverridePriority", TestSpecialNoteSoundOverridePriority},
        {"TestBigNoteBothHitsSound", TestBigNoteBothHitsSound},
        {"TestOneStrokeBigNoteIsOrdinary", TestOneStrokeBigNoteIsOrdinary},
        {"TestOneStrokeOtherNotes", TestOneStrokeOtherNotes},
        {"TestOneStrokeRestore", TestOneStrokeRestore},
        {"TestEveryPressIsHeard", TestEveryPressIsHeard},
        {"TestChartEditingAndSave", TestChartEditingAndSave},
        {"TestSaveLeavesUnchangedFiles", TestSaveLeavesUnchangedFiles},
        {"TestSaveKeepsUnnamedEffectFile", TestSaveKeepsUnnamedEffectFile},
        {"TestChartEditCost", TestChartEditCost},
        {"TestMetadataHeaderEdits", TestMetadataHeaderEdits},
        {"TestMetadataHeaderEditCost", TestMetadataHeaderEditCost},
        {"TestEffectHistoryKeepsNotes", TestEffectHistoryKeepsNotes},
        {"TestChartEditorIndices", TestChartEditorIndices},
        {"TestRationalNumberUsesExactOrderingAndArithmetic", TestRationalNumberUsesExactOrderingAndArithmetic},
        {"TestTimingCommandWhitespaceGrammar", TestTimingCommandWhitespaceGrammar},
        {"TestAbsoluteMeasurePositionsAndTempoAnchors", TestAbsoluteMeasurePositionsAndTempoAnchors},
        {"TestScrollBeatCoordinatesAcrossTempoAndDelay", TestScrollBeatCoordinatesAcrossTempoAndDelay},
        {"TestDelayTimeAnchors", TestDelayTimeAnchors},
        {"TestNegativeDelayOverwritesEvents", TestNegativeDelayOverwritesEvents},
        {"TestDelayEffectTimeConsistency", TestDelayEffectTimeConsistency},
        {"TestNegativeDelayLongsAndAreas", TestNegativeDelayLongsAndAreas},
        {"TestYmpSystemBreaksAdvanceAndRemainAvailable", TestYmpSystemBreaksAdvanceAndRemainAvailable},
        {"TestOutOfMeasureEntriesAreIgnored", TestOutOfMeasureEntriesAreIgnored},
        {"TestTimingMicrosecondsAndEffects", TestTimingMicrosecondsAndEffects},
        {"TestRomanizedNotation", TestRomanizedNotation},
        {"TestRomanizedMakers", TestRomanizedMakers},
        {"TestPreviewTimeField", TestPreviewTimeField},
        {"TestSongCatalogPreviewTime", TestSongCatalogPreviewTime},
        {"TestPreviewStartMicroseconds", TestPreviewStartMicroseconds},
        {"TestSongSelectionNotation", TestSongSelectionNotation},
        {"TestSongSelectionScale", TestSongSelectionScale},
        {"TestSongSelectionRelists", TestSongSelectionRelists},
        {"TestInvalidNumericFieldsReportDiagnostics", TestInvalidNumericFieldsReportDiagnostics},
        {"TestChartFormatVersions", TestChartFormatVersions},
        {"TestSavedChartFormatVersions", TestSavedChartFormatVersions},
        {"TestSongCatalogFormatVersions", TestSongCatalogFormatVersions},
        {"TestNumericFieldsRejectEmbeddedNulls", TestNumericFieldsRejectEmbeddedNulls},
        {"TestSongCatalogIsolatesInvalidFiles", TestSongCatalogIsolatesInvalidFiles},
        {"TestSongLayout", TestSongLayout},
        {"TestSongCatalogIndex", TestSongCatalogIndex},
        {"TestChartFileHashFailures", TestChartFileHashFailures},
        {"TestSongCatalogIndexDamage", TestSongCatalogIndexDamage},
        {"TestOsuCatalogSongs", TestOsuCatalogSongs},
        {"TestOsuCatalogIndex", TestOsuCatalogIndex},
        {"TestOsuCatalogPacks", TestOsuCatalogPacks},
        {"TestOsuCatalogStop", TestOsuCatalogStop},
        {"TestOsuCatalogManySongs", TestOsuCatalogManySongs},
        {"TestSongCatalogReadsEffectOnce", TestSongCatalogReadsEffectOnce},
        {"TestSongCatalogScale", TestSongCatalogScale},
        {"TestOrderedReads", TestOrderedReads},
        {"TestCatalogReadThreads", TestCatalogReadThreads},
        {"TestSongCatalogThreadsAgree", TestSongCatalogThreadsAgree},
        {"TestSongCatalogSharedEffect", TestSongCatalogSharedEffect},
        {"TestSongCatalogThreadStop", TestSongCatalogThreadStop},
        {"TestSongCatalogScanLeavesWorker", TestSongCatalogScanLeavesWorker},
        {"TestSongCatalogHeldFiles", TestSongCatalogHeldFiles},
        {"TestSongCatalogWithoutAudio", TestSongCatalogWithoutAudio},
        {"TestSongCatalogChartLength", TestSongCatalogChartLength},
        {"TestChartLoadCancellation", TestChartLoadCancellation},
        {"TestChartLoadJobLifetime", TestChartLoadJobLifetime},
        {"TestSongCatalogProgressSelection", TestSongCatalogProgressSelection},
        {"TestSongCatalogRemovedSelection", TestSongCatalogRemovedSelection},
        {"TestSongCatalogImportFocus", TestSongCatalogImportFocus},
        {"TestSongFolders", TestSongFolders},
        {"TestSongFolderSelection", TestSongFolderSelection},
        {"TestSongFolderScan", TestSongFolderScan},
        {"TestSongsFolderStamp", TestSongsFolderStamp},
        {"TestChartSaveFailureRecovery", TestChartSaveFailureRecovery},
        {"TestChartSavePathCollisions", TestChartSavePathCollisions},
        {"TestChartSongEdits", TestChartSongEdits},
        {"TestPatternWithoutTags", TestPatternWithoutTags},
        {"TestDelayToLastMeasureLine", TestDelayToLastMeasureLine},
        {"TestChartParserBoundaries", TestChartParserBoundaries},
        {"TestChartPartialEdits", TestChartPartialEdits},
        {"TestEditorAudioAnalysis", TestEditorAudioAnalysis},
        {"TestSpectrumClipOffsets", TestSpectrumClipOffsets},
        {"TestAnalysisStatedLength", TestAnalysisStatedLength},
        {"TestChartNoteVisit", TestChartNoteVisit},
    };
    if (catalogRoot)
    {
        tests.push_back({"TestSongCatalog", [&] { TestSongCatalog(*catalogRoot); }});
        tests.push_back({"TestYmeEffects", [&] { TestYmeEffects(*catalogRoot); }});
        tests.push_back({"TestCatalogChartsLoseNoLines", [&] { TestCatalogChartsLoseNoLines(*catalogRoot); }});
        tests.push_back({"TestAngelDreamAllNotesReplay", [&] { TestAngelDreamAllNotesReplay(*catalogRoot); }});
        tests.push_back({"TestAutoPlayCatalog", [&] { TestAutoPlayCatalog(*catalogRoot); }});
        tests.push_back({"TestJudgementRegression", [&] { TestJudgementRegression(*catalogRoot, traceDirectory); }});
    }
    std::size_t selected = 0, failures = 0;
    for (const auto &test : tests)
    {
        if (test.name.find(filter) == std::string_view::npos)
            continue;
        ++selected;
        if (listOnly)
        {
            std::cout << test.name << '\n';
            continue;
        }
        try
        {
            test.run();
            std::cout << "PASS " << test.name << '\n';
        }
        catch (const std::exception &error)
        {
            ++failures;
            std::cerr << "FAIL " << test.name << ": " << error.what() << '\n';
        }
        catch (...)
        {
            ++failures;
            std::cerr << "FAIL " << test.name << ": unknown exception\n";
        }
    }
    if (selected == 0)
    {
        std::cerr << "No tests matched.\n";
        return EXIT_FAILURE;
    }
    if (!listOnly)
        std::cout << selected << " tests, " << failures << " failures.\n";
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
