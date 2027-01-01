# 변경 영향 지도

기능 → 소유 코드 → 회귀 검사의 유일한 원본이다. 계약은 [기능 문서](../README.md), 실행 방법은 [Verification](Verification.md)이다.

- 이름은 파일(클래스) 이름이다. `A/B`는 같은 접두사의 두 파일, `Submodules/`는 그 Scene·기능의 구현 폴더다.
- `…Tests`는 로직 테스트(`Tests/Rhythm/Submodules`, exe `YOUMU.Rhythm.Tests --filter <Test 이름>`)이거나
  Presentation 러너(`Tests/Presentation/Run<이름>.ps1`)다. `Test…`는 테스트 함수다.
- 묶음 러너: RunMusicSelectViewTests = MusicSelectView + SongSearchInput + PlayOptionsPanel + StillPointer,
  RunGameplayJudgementTests = GameplayJudgement + LaneKeyBeam,
  RunEditorPresentationTests = EditorAudioView + EditorMode + EditorFoundation + EditorList + EditorSavedBand + EditorMenu + EditorPlayback +
  EditorMetronome + EditorAudioAnalysisIntegration.
- `--catalog-root`가 필요한 로직 테스트: TestSongCatalog, TestYmeEffects, TestAngelDreamAllNotesReplay, TestAutoPlayCatalog, TestJudgementRegression.
- RunGameplayTimingProbe는 측정 하네스다(`-AllRunners`에서 빠짐). 플레이 타이밍·오디오 지연을 바꾸면 전후를 비교한다.

## 곡 선택·타이틀

경로 없는 이름은 대부분 `Client/GameScene/MusicSelectScene/Submodules`에 있다.

| 작업 | 소유 코드 | 회귀 |
| --- | --- | --- |
| 곡 카드·검색·정렬·이동 | MusicSelectView, SongSelectInput.cpp, SongListView, SongBrowserPanel, SongSearchBar, SongSelectionState(`SongTexts`) | SceneStateTests(TestSongSearchChartNames, TestSongSelectionScale), RunMusicSelectViewTests |
| 게임/에디터 곡 선택의 차이·진입 로딩 | SongSelectRole, SongSelectPurpose, SongSelectUi, PendingLaunch, RecordLaunch, EditorDocumentLoader, `GameFlow/PlaySessionLoader`, MusicSelectScene | RunMusicSelectViewTests, EditorModeTests, RunSkinTests |
| 난이도 재기·저장 | `YOUMU.Difficulty`(DifficultyRules), `Difficulty/ChartDifficulties`, `Difficulty/DifficultyStore`, `Difficulty/SongDifficulties`, `Difficulty/DifficultyDetails`(상세의 표·그래프), `App/SqliteAccess`, `IPlayGameMode::PlayedNotes`(`Modes/Taiko/Submodules/TaikoChartNotes`), 서브모듈 RhythmDifficulty | DifficultyTests |
| 난이도의 기준 타법과 최종·피지컬(옵션 Visual의 `Taiko style`, `Type`) | `YOUMU.Difficulty`(`DifficultyBasis`, `DifficultyType`, `ListedStyles`, `GradesFor`), `App/TaikoSettings`, OptionsTaiko, `Difficulty/SongDifficulties`(`DifficultyView`), `GameFlow/SongLibrary`(`CurrentDifficultyView`), DifficultyPanel(`Open`) | TestDifficultyBasis, TestDifficultyTypeOfTheEasiest, TestDifficultyBasisManyCharts, TestSongDifficulties, TestDifficultyStore, TestDifficultyStoreBefore, RunOptionsPanelTests(TestModeEntries, TestTaikoStyle), RunMusicSelectViewTests(TestDifficultyPanel, TestSongLibraryDifficultyType) |
| 배속(Accelerate)의 난이도 | `YOUMU.Difficulty`(`DifficultyRate`, `RateConversion`, `DifficultyRules`), `Difficulty/DifficultyStore`(`RateTables`), `Difficulty/ChartDifficulties`(`SetCharts`), `Difficulty/SongDifficulties`(`DifficultyView::MultiplierFor`), `Difficulty/DifficultyDetails`, MusicSelectScene(기록 열기) | TestDifficultyRates, TestRateConversion, TestDifficultyStoreRates, TestDifficultyQueueRates, TestSongDifficultiesRates, TestDifficultyBasisManyCharts, RunMusicSelectViewTests(TestDifficultyPanel, TestSongLibraryDifficultyType), RunReplaySceneTests(기록을 열고 Retry) |
| 난이도 표시(목록·정보·툴팁·로딩·결과, 단위와 기준, 최종·피지컬) | `App/DifficultyDisplay`, DifficultyHint, SongListView, SongInformationPanel, SongSelectionState, OptionsDifficulty, `DisplayText.h`, `GameplayLaunchRequest` | TestDifficultySort, TestSongDifficulties, RunMusicSelectViewTests(TestDifficultyView), RunOptionsPanelTests |
| 곡 필터 | SongFilter, SongFilterPanel; 채보 길이는 `Chart/Catalog/SongCatalogIndex` | TestSongFilters, TestSongFilterRows, TestSongCatalogChartLength, RunMusicSelectViewTests |
| 컬렉션(즐겨찾기) | SongFavorites/Json, JsonReader, `Chart/Utility/SharedFile`, SongFavoriteTabs, SongFavoritesPanel, SongSelectFavorites.cpp, `Chart/Catalog/ChartHash` | SongFavoritesTests, TestJsonReader, TestSongCatalogIndex, RunMusicSelectViewTests |
| 화면 틀·곡 정보·기록 줄·하단 띠 | SongSelectLayout.h, SongSelectBoard, SongInformationPanel, SongSelectFooter, SongRecordView, `Presentation/RankName.h` | RunMusicSelectViewTests, RunSkinTests, ResultPresentationTests |
| 채보 BG | SongBackgroundPreview, ChartBackgroundCrossfade, `Presentation/BackgroundLayout.h`, `Presentation/ScreenImageRead`, PlayBackground; 쓰는 곳 TitlePlayerView, RhythmTestScene, TaikoResultView, EditorView | TestBackgroundCacheLimit, TestBackgroundScreenSteps, TestChartBackgroundCrossfade, TestBackgroundCrossfade, RunTitlePlayerTests, GameplayPauseTests(`--play-background`), TestPlayBackgroundScreenSteps, ResultPresentationTests, TestChartBackgroundBounds, TestImageBoxes, TestChartBackgroundPreviews, TestCoveredImageFits |
| 곡 목록·곡 폴더 배치·캐시·비동기 로딩 | `GameFlow/ChartLoadJob`, SongCatalogLoader, `Chart/Catalog`(SongCatalog, 파일 읽기 SongCatalogReading, 디스크 캐시 SongCatalogIndex·CatalogIndexFile, 두 목록이 함께 쓰는 CatalogScan, 읽기 스레드 OrderedReads, SongLayout, SongsFolderStamp), PlaySessionLoader, 다시 탐색하는 때(`SongLibrary::CheckSongsFolder`·`PollSongsFolderCheck`, 엔진 `UpdateContext::cameToFront`) | ChartLoadingTests, SongCatalogTests(TestSongCatalogReadsEffectOnce, TestSongCatalogScale), SongCatalogThreadTests, SongsFolderStampTests, MusicSelectViewTests, GameplayPauseTests |
| 미리듣기·공유 곡 목록 | `GameFlow/SongLibrary`, SongPreviewController(반복 전 1초, Adopt), MusicPlayerState, `Audio/ContinuingMusic`·`GameFlow/PlayResultSlot`(플레이→결과→곡 선택 음악), YMP `Preview Time`(PatternParser, ChartEditor::WritePattern, SongCatalogIndex, 변환기) | TestMusicPlayerTransport, TestMusicPlaylistSteps, TestPreviewStartMicroseconds, TestPreviewTimeField, TestSongCatalogPreviewTime, RunGameplayAudioRetirementTests(TestMusicHandoff), RunEditorPresentationTests, MusicSelectViewTests, 변환기 TestPreviewTime |
| 타이틀·음악 플레이어 | `YOUMULogoScene`(+`Submodules`: TitlePlayerView, LogoView, LogoInput.cpp) | RunTitlePlayerTests, RunSkinTests |
| 곡·채보 표기(로마자 줄) | `Chart/Model/Submodules/NotationText`, MusicParser, PatternParser, SongSelectionText.h, OptionsDisplay, 변환기 | TestRomanizedNotation, TestRomanizedMakers, TestSongSelectionNotation, RunMusicSelectViewTests, RunOptionsPanelTests, RunOsuImportValidationTests |
| 우클릭 메뉴·삭제 | 엔진 PopupMenu·PopupList, UiTheme(ContextMenu), SongContextMenu, SongDeletionPrompt, SongSelectMenu.cpp, SongSelectCommand.h, `GameFlow/SongDeletion` | SongDeletionTests, TestSongContextMenu, TestDeletionPrompt |
| 난이도 상세 패널 | DifficultyPanel, DifficultyStyleList, DifficultyGraphView, DifficultyParameterList, SongSelectFooter, `Presentation/LineGraph`(결과의 HP 곡선도 씀), `Presentation/DrawnOnce`(결과의 그래프·링도 씀), `App/DifficultyDisplay`·`[DifficultyStyles]`(타법 이름) | TestDifficultyTable, TestDifficultyDetails, RunMusicSelectViewTests(TestDifficultyPanel), RunResultPresentationTests |
| 새 난이도·.osu 가져오기 | `EditorScene/Submodules/EditorPatternCreation`, OsuImport, OsuImportValidation(JsonReader), OsuSongPlacement(`App/FileAccess`), OsuImportPanel, OsuImportAlert, OsuImportButton, 가져온 곡 포커스(SongSelectionState `FocusWhenListed`) | RunNewDifficultyTests, TestNewDifficultyDraft, RunOsuImportValidationTests, RunMusicSelectViewTests, TestSongCatalogImportFocus |

## 옵션·공용 UI·자산

경로 없는 이름은 대부분 `Client/Presentation`에 있다.

| 작업 | 소유 코드 | 회귀 |
| --- | --- | --- |
| 여러 Songs 폴더 | `App/SongFolders`, `App/OptionSettings`(`[Songs]`), SongCatalogLoader·`Chart/Catalog/SongCatalog`(`songsRoot`, `missingRoots`, MergeCatalogs), `SongLibrary`, SongSelectionState(ShowSongFolder·KeepSongFolders), SongBrowserPanel, 옵션 목록 OptionsSongFolders·SongFolderDialog(`App/FolderDialog`, 섹션 높이 `OptionsPanel::FieldHeightsChanged`) | SongFoldersTests, TestSongFolderSettings·TestSongFolderOptions·TestSongFolderListSize(RunOptionsPanelTests), TestSongFolderList·TestSongFoldersAtScale·TestScanSongFolders(RunMusicSelectViewTests) |
| 옵션 패널·키 편집·Option.ini | OptionsPanel(+`Submodules`), `App/OptionSettings`, `App/EditorLayoutSettings.h`(에디터 배치) | RunOptionsPanelTests, OptionTimingTests |
| 옵션 서랍의 분류(막대·섹션·작은 제목, 모드의 난이도 옵션과 `[Mode.<mode ID>]`) | OptionsPanel.cpp(`CreateCategories`), OptionsGroup, OptionsHeading, OptionsRail.cpp(`ReachedSection`), OptionsModes, OptionsTaiko, `App/OptionSettings`(`modeSettings`), `App/TaikoSettings`, `Presentation/ModePresentation`(`ModeNameTextKey`) | RunOptionsPanelTests(TestSectionsAndJapanese, TestVisualCategory, TestTaikoStyle, TestModeEntries), RunSkinTests, RunTitlePlayerTests |
| 종료·세션 종료 때 저장 | `App/ExitSave`, `YOUMUGame`(`OnClientShuttingDown`·`OnSessionEnding`), `Records/RecordWriter`(`WaitForQueued`), 엔진 `IGameClient::OnSessionEnding` | RunResultPresentationTests(`TestSessionEndSave`), 엔진 `--window-control` |
| 옵션 패널이 열린 동안의 뒤 화면, 읽는 동안의 진입 취소 | OptionsPanel(`CloseOnOutsideClick`, `ScreenShift`), MusicSelectView(`OptionsOpen`)·SongSelectInput·SongSelectBoard, MusicSelectScene, LogoView | RunSongSelectOptionsTests, RunMusicSelectViewTests, RunTitlePlayerTests(OptionsHoldTheTitle) |
| 음량 | `App/AudioVolumes.h`(200%·상대값), VolumeOverlay, OptionsPercentSlider, SceneWheel.h, `Audio/GameplayAudioRouter`, SongPreviewController, EditorPlayback | RunOptionsPanelTests, RunGameplayAudioRetirementTests, EditorPlaybackTests, 청음 |
| 경고 대화상자 | UiAlert, 엔진 Modal·ScrollView·Text/TextWrap·Button(밑줄), UiTheme(Dialog·AlertButton·DangerButton), EditorAlerts.cpp | RunOptionsPanelTests, RunResultPresentationTests, RunMusicSelectViewTests, EditorAudioViewTests |
| 드롭다운 | 엔진 Dropdown·PopupList, UiTheme·UiKit, 화면의 목록 열림 처리(MusicSelectView, LogoView) | 엔진 TestVisual2DDropdown, RunOptionsPanelTests, RunMusicSelectViewTests(TestSortListThroughScreen), RunTitlePlayerTests |
| 평평한 모달·대화상자 틀 | 엔진 Modal·겹침 층, UiModal, UiNameDialog, UiTheme(Dialog), SongFavoritesPanel, OsuImportPanel, OptionsInput(키 설정 창), OptionsPanel(Dismissed), SongFilterPanel·RecordFilterPanel·PlayOptionsPanel(Enter/Esc) | 엔진 TestVisual2DModal, RunMusicSelectViewTests(TestFavoriteFolders), RunSkinTests, RunOptionsPanelTests(TestNameDialog, 키 대기 Dismissed) |
| 곡 선택의 창이 열린 동안 멈춘 포인터 아래 찾기 | `Presentation/SeenRevisions.h`, SongSelectInput.cpp(`FollowPanels`), 각 창의 `Revision`, 엔진 Visual2DInputRouter | RunMusicSelectViewTests(TestStillPointer) |
| 버튼·스위치·탭·슬라이더 | 엔진 Button·Switch·TabGroup·Slider·ControlFill(그림 조각), UiTheme(스킨 부품·Refresh·Revision)·UiKit, YOUMUGame(테마 새로 채움), UiModal, PlayOptionsPanel, SongFilterPanel, RecordFilterPanel, OptionsPercentSlider, 기본 스킨 `Common/Buttons`·`Editor/Timeline` | 엔진 TestVisual2DButtons(TestSlices), RunOptionsPanelTests(TestVolumes), RunMusicSelectViewTests, RunSkinTests(ThemeChecks) |
| 글로벌 오프셋 칸 | 엔진 NumberBox, OptionsNumberBox, OptionsAudio, OptionsPanelStyle(`NumberBoxLook`) | 엔진 TestVisual2DButtons(숫자 상자), RunOptionsPanelTests(TestExtraOptions) |
| 위치 끌기(옵션 화면 위치, 에디터 BG 위치) | `Presentation/PositionDrag.h`; 쓰는 곳 OptionsDisplayPosition, `Modes/Taiko/TaikoEditorMetadata.cpp`(`IEditorMode::BeginMetadataDrag`), `Tabs/EditorMetadataTab` | EditorBackgroundDragTests, RunOptionsPanelTests |
| 해상도 드롭다운·너비·높이 상자 | 엔진 NumberBox·WindowControl, OptionsNumberBox, OptionsDisplay·OptionsDisplayResolution, OptionsPanelStyle(`NumberBoxLook`) | 엔진 TestVisual2DButtons(숫자 상자), `--window-control`, RunOptionsPanelTests(TestExtraOptions) |
| 프레임 제한 탭 | 엔진 TabGroup, OptionsGroup(`CreateTabField`), OptionsDisplay, OptionsPanelStyle(`SegmentedTabsLook`), `App/OptionSettings`(`RenderRate` 기본값) | 엔진 TestVisual2DButtons(탭), RunOptionsPanelTests(TestExtraOptions·TestOptionPersistence) |
| 컨트롤 스타일·만들기(입력칸, 스크롤바) | UiTheme, UiKit | RunMusicSelectViewTests, RunOptionsPanelTests, RunSkinTests, RunEditorPresentationTests |
| 툴팁, 포인터가 머문 시간 | 엔진 Tooltip·Visual2DInputRouter, UiTheme(Tooltip, `ui_dwell`), UiKit(Hint), `[Tooltips]` 문구 | 엔진 TestVisual2DHints, RunOptionsPanelTests(TestTooltipHints, 분류 막대), RunMusicSelectViewTests(StillPointerTests), RunResultPresentationTests, RunReplayControlsTests |
| 스크롤(곡 목록·폴더 탭·옵션 본문) | 엔진 ScrollView·Scrollbar, SongListView, SongFavoriteTabs, OptionsPanel | TestSongListScrolling(RunMusicSelectViewTests), RunOptionsPanelTests, 엔진 TestVisual2DControls |
| F7 성능 띠 | PerformanceBand, YOUMUGame | TestPerformanceBand, smoke |
| F12 스크린샷·토스트 | `Client/Screenshots`, ToastStack, ToastMotion, FolderOpener, YOUMUGame(F12·ClaimsPointer·렌더 훅), GameDataPaths, `[Screenshot]` 문구, 엔진 `RenderContext::SaveImageFile`·`ClaimsPointer` | TestScreenshotNames·TestScreenshotNotices·TestToastMotion, RunMusicSelectViewTests(TestCornerToasts), `--stress=cycle --stress-screenshots`, 엔진 `--image-files`·`--pointer-claim` |
| 문구·언어·글꼴·색 | `Client/Texts`, UiColors.h, UiFonts.h, UiTheme, `YOUMU.Assets/Assets/Fonts` | RunLanguageFileTests, 해당 화면 러너 |
| 스킨을 자리마다 고르는 창 | SkinMixDialog, SkinMixModel, SkinMixTree, SkinMixChoices, SkinMixSample, SkinPreviewCell, SkinSoundPreview, `Presentation/RowPool`, `App/SkinPlaces`, OptionsSkin | RunSkinTests(`SkinMixTests.h`), RunOptionsPanelTests, 이름을 바꾸면 RunLanguageFileTests |
| 스킨·자산·배포 | `App/SkinManifest`, SkinTree, SkinPlaces, SkinChoiceFile, SkinSetSelection, AssetPaths.h, GameDataPaths, SkinVisualComponent, `YOUMU.Assets` | RunSkinTests, RunAssetPathTests, RunFailureBoundaryTests |
| 로그·덤프·실행 인자·그래픽 장치 시험 설정 | `Client/Diagnostics`, `App/Main.cpp` | RunCrashDiagnosticsTests, RunGraphicsSwitchesTests |
| UTF-8·경로 변환 | `YOUMU.Text/Utf8/Utf8.h`, Client `Texts/Utf8Text.h` | RunUtf8Tests, RunResultPresentationTests |
| 계약 위반(`FailContract`)·게임 로그 | 엔진 `Shared/Contract/ContractFailure.h`, `YOUMU.Diagnostics/GameLog`, `Diagnostics/ContractFailureReport.cpp`, `Tests/Rhythm/Submodules/ContractFailureReport.cpp`, `Tests/Presentation/ClientObjects.ps1`(러너마다 게임 로그·보고 함수 링크) | TestContractReport, RunCrashDiagnosticsTests(`contract`, 로그 글) |
| `Test.ps1`이 러너의 통과·실패를 세는 방법 | `Scripts/Verify/TestRunner.ps1`(`Invoke-TestRunner`) | RunTestRunnerTests |
| 러너가 링크하는 오브젝트·라이브러리의 오래됨 검사 | `Tests/Presentation/ClientObjects.ps1`(`Get-ClientObjects`, `Assert-LibrariesCurrent`) | RunBuildRecordTests |
| 시작·Scene 수명·launch snapshot | `Client/App`, `Client/GameFlow`, 각 Scene 주 파일 | SceneStateTests, ResultPresentationTests, smoke |
| 엔진 API·GPU·장치 수명 | PhantomCore 저장소([EngineOverview](../../Dependencies/PhantomCore/Docs/EngineOverview.md)) | 엔진 저장소 회귀 |

## 플레이·결과

`Gameplay…` 화면 부품은 `Client/GameScene/RhythmTestScene/Submodules`, 그중 에디터 Preview도 쓰는 기어 그리기 부품(GameplayGearView·
NoteView·NoteVisibility·HighlightView·InputView·StatisticsView·GameplaySupport, `NoteLooks/`, PlayBackground, ScreenMarkThinning)은
`Client/Presentation/Gameplay`, `Taiko…`는 `YOUMU.Modes/Taiko`에 있다.

| 작업 | 소유 코드 | 회귀 |
| --- | --- | --- |
| 모드 등록·키 정책·레인 입력 | `Modes/Mode`: PlayGameModeFactory, ModeInputLayout, `Submodules/PlaySession` | ModeRegistryTests, LaneRoutingTests, OptionTimingTests |
| 모드별 Client 표현 | `Presentation/ModePresentation` | RunOptionsPanelTests, GameplayPauseTests, RunEditorPresentationTests |
| 플레이 시계·Debug 정지·입력 순서 | `GameFlow/Submodules`: GameplaySessionController, GameplayInput.cpp, KeyboardInputSource, GameplayState.cpp; `GameFlow/PlayInputSource.h`; `Rhythm/Time` | RhythmCoreTests, InputOrderingTests, RunPlayInputSourceTests, RunGameplayPauseTests(CheckOtherInputSource) |
| ESC·재개·되감기·Retire·SKIP | `GameFlow/Submodules/GameplayPause.cpp`, `GameFlow/SkipSpans`(SKIP 구간), GameplayInput.cpp(SKIP 키와 홀드), GameplayPauseMenu/Layout, GameplayScreenFade, GameplaySkipButton, PlaySessionSeeking.cpp, `App/OptionSettings`(SkipKey) | PlayPauseTests, GameplayPauseTests(TestSkipButton, TestSkipSpans, CheckSkip, CheckSkipStress, CheckRestSkip, CheckRestSkipEdges, CheckRestSkipStress, `--rest-skip-scene`), ResultPresentationTests, RunOptionsPanelTests |
| 플레이 오디오·히트사운드·YME 연결 | `GameFlow/Submodules/GameplayAudioSession`, `Audio/GameplayAudioRouter`, `Audio/SampleRestartGate`, `Audio/TimelineCursor`(메트로놈·리플레이 소리 예약), `CollectCues`(ReplayPlayback), TaikoChartAudio | SoundPolicyTests, SampleRestartGateTests, TimelineCursorTests, ReplayTests, TestUnusedChartSoundsAreNotPrepared, GameplayPauseTests, AllNotesGameplayTests, RunGameplayAudioRetirementTests, 엔진 `SampleChannelRingTests`·`--sample-channels` |
| 소리 출력·버퍼·장치 옵션·어긋남 로그 | `App/OptionSettings`, `YOUMUGame::ConfigureEngine`, `VideoExport/OffscreenReplay`, `Presentation/OptionsPanel/Submodules/OptionsAudio`, `GameFlow/Submodules/AudioDriftLog`, `GameFlow/AudioDeviceHold.h`(배제 장치를 놓고 쥠) | OptionsPanelTests(`TestFormerAudioEntries`, `TestBufferLengthEntries`, `TestDeviceBufferOptions`, `TestDeviceBufferLists`, `TestExclusiveOutputEntries`, `TestAudioDeviceHold`), GameplayPauseTests(`TestAudioDriftLog`), `GameplayTimingProbe --stall-*` |
| 레인·노트·마디선·키빔·진행바·HUD | GameplayPresenter, GameplayLayout.cpp, GameplayGearView(에디터 Preview도 씀), GameplayNoteView, `NoteLooks/`, ScreenMarkThinning, GameplayInputView, GameplayProgressView, GameplayStatisticsView, `Presentation/LaneKeyBeam` | RunGameplayJudgementTests, RunAllNotesGameplayTests, ScreenMarkThinningTests |
| 남은 타격이 하나인 노트의 그림 | `INoteRule::LastHitAction`, `NotePresentationInfo::VisualNow`, `TaikoLastHitVisuals`, GameplayNoteView, `NoteLooks/` | LastHitLookTests, TestLastHitHeads, TestLastHitStress |
| Highlight·풍선/뎅뎅 그림·남은 타격 배지 | GameplayHighlightView, `NoteLooks/` | TestHighlightJudgementCircle, TestCountOnlyHeadsAndCounters, RunSkinTests |
| 로딩 화면·화면 오류 줄·준비 실패·개별 오프셋 | `Presentation/UiErrorLine`, RhythmTestScene, GameplayLoadingSettings, LoadingStartWait, GameplayOffsetNotice, `Records/LocalOffsetStore`, SongCatalogLoader(탐색 끝) | TestScreenErrorLine, RunGameplayPauseTests, TestLocalOffsetStore, TestLocalOffsetFollowsChart, TestLocalOffsetSetWhileRead, TestLocalOffsetUnreadable, RunMusicSelectViewTests(TestScanRecordVersions) |
| 판정 인디케이터·판정 글자 | GameplayJudgementView, GameplayFeedbackVisuals.cpp | GameplayJudgementTests |
| 판정·정확도·POOR·Buzz | `YOUMU.Rhythm`(`Note`, `Judgement`, `Lane`), PlaySession | AccuracyTests, JudgementSequenceTests, InputOrderingTests, RollFocusTests, BuzzReplayTests, PlayPauseTests, JudgementRegressionTests(기준 hash) |
| Taiko 노트 종류·사운드 정책 | `Modes/Taiko/Submodules` | TaikoModeTests, SoundPolicyTests, EditorModeTests |
| JudgeLevel | `Rhythm/Judgement`, PatternParser, TaikoSessionBuilder | RhythmCoreTests, ChartParserTests, NewDifficultyTests |
| HP·게이지 표시 | `Rhythm/Gauge`(`PlayHp`·게이지 세트 `IHpGaugeSet`·`YoumuHpGaugeSet`·`HpNoteShares`·게이지 둘), `Modes/Mode/Submodules/SessionHpGauge`(생성), PlaySession(0%에서 끝내기), `Presentation/HpGaugeColors.h`, GameplayHpView, 결과 HP 그래프, SongRecordView·`RecordPerfectLamp`(램프), PlayRecordStore(`JudgedHpGauge`), ReplayCheck·`RecordedHp` | HpGaugeTests(다른 세트 TestOtherHpGaugeSet), JudgementSequenceTests, JudgementRegressionTests, PlayOptionsTests(TestRecordSchemaUpgrade), ReplayTests, GameplayJudgementTests, GameplayPauseTests, ResultPresentationTests, MusicSelectViewTests(램프) |
| 실패 연출(Failing) | `GameFlow/GameplaySessionController`(`Finish`·`EnterFailing`·`UpdateFailing`), `PlaySession::HpFailed`, `PlayResultSummary::IsFailed`, `ReplayScript::failed`, `GameplayAudioSession::Fail`·`GameplayAudioRouter::FadeOutMusicAndStopSamples`, `Presentation/Gameplay/ScreenCut`, GameplayFailView, `play_presentation::PresentStep`, 스킨 `InGame/Fail`·`InGame/Sounds` | GameplayPauseTests(CheckFailing, CheckFailingReplay), GameplayJudgementTests(TestFailView), ReplaySceneTests(FailByHand, ReplayFailure), VideoExportTests |
| 플레이 옵션·모드 옵션·배속·Random | `Mode/PlayOptions`, `Mode/ModeOptions`, `Taiko/TaikoModeOptions`, TaikoNoteTransform, `GameFlow/RandomSeeds`, `Presentation/PlayOptionsPanel` | PlayOptionsTests, RunMusicSelectViewTests, RunSongSelectOptionsTests, GameplayPauseTests, RunResultPresentationTests |
| 오토플레이 입력 만들기 | `Rhythm/Note`(규칙마다 `PlanPerfectPlay`, PerfectPlay), `Modes/Taiko/TaikoAutoPlay`, `Modes/Mode/Replay/AutoPlay` | AutoPlayTests, JudgementRegressionTests(exact·retire), RunAllNotesGameplayTests |
| 오토플레이의 스위치·시작·결과 | `Mode/PlayOptions`(`autoPlay`), PlayGameModeFactory(`PlayOptionsIn`), `GameFlow`의 PlaySessionLoader·AutoPlayLaunch·GameplayRetry, `Presentation/PlayOptionsPanel`, TaikoResultHero | AutoPlayTests, ModeRegistryTests, RunReplaySceneTests, RunResultPresentationTests(TestAutoPlayPlate), RunMusicSelectViewTests(TestAutoPlaySwitch) |
| 리플레이 로그·형식·일치 검사 | `Modes/Mode/Replay`, PlaySession(단계를 남기는 조건), `Records/RecordReplayCheck`, `Records/PlayRecordStore`(`Replays`) | ReplayTests, ReplayRecordTests, JudgementRegressionTests, GameplayPauseTests(CheckRecordedReplay) |
| 리플레이 재생·이동·속도, Replay 버튼 | `Modes/Mode/Replay/ReplayPlayback`, `GameFlow`의 GameplayReplay·ReplayLaunch·ReplayInputSource·GameplayPause.cpp(Stop·Continue·MoveTo·SetSpeed), `RhythmTestScene/Submodules/ReplayStage`, ResultScene | ReplayTests, AutoPlayTests, GameplayPauseTests(CheckReplayOnTheClock), RunReplaySceneTests |
| MP4 내보내기 | `Client/VideoExport`, ResultScene·MusicSelectScene(시작·나갈 때 질문), TaikoResultView·PlayOptionsPanel(버튼), ExportProgressView, PlayPresentation, GameDataPaths, `[VideoExport]` 문구, 엔진 `IOffscreenRenderer`·`AudioOutputBackend::Offline`·`VideoFileWriter` | TestVideoNames·TestExportPlan, RunVideoExportTests, RunResultPresentationTests, RunMusicSelectViewTests, 엔진 `--offscreen-frames`·`--offline-audio`·`--video-files` |
| 리플레이 조작 띠·막대·제어 표시 | `RhythmTestScene/Submodules`의 ReplayControls·ReplayControlValues·ReplayMarks, UiTheme(`Replay`), 문구 `[Replay]` | RunReplayControlsTests |
| 바꿔 쓰는 파일의 읽기·교체 | `Chart/Utility/SharedFile`; 쓰는 곳 CatalogIndexFile, ChartHash, ParserSupport.h, ChartEditor(저장), DifficultyRules(YMP 읽기), `Records/LocalOffsetStore`, `App/OptionSettings`, SongFavorites | SharedFileTests, TestDifficultyOfSavedFile, TestLocalOffsetFollowsChart, TestChartSaveFailureRecovery, SongFavoritesTests, RunOptionsPanelTests |
| 기록·기록 필터·기록 순서·저장한 기록의 쪽 | `Client/Records`, `GameFlow/PlayResultSlot`, `IPlayGameMode::TieBreakJudgement`, RecordFilterPanel, SongRecordView, `Taiko/Results` | RecordFilterTests, PlayOptionsTests(TestRecordPageReads, TestRecordOrder), RunMusicSelectViewTests, RunResultPresentationTests, RunSongSelectOptionsTests |
| 기록의 채보 버전(찾기·숨김·되돌림·지움) | `Catalog/ChartHash`(`ChartVersionOf`), `Catalog/HashedChartFile`(한 번 읽어 해시와 문서), SongCatalog(YME 해시), TaikoMode(세션 버전), `Records/PlayRecordStore`(`PatternVersions`), `Records/ChartSighting.h`, SongRecordView, SongCatalogLoader(탐색 끝), EditorWorkspace·EditorAlerts(저장·확인), RecordReplayCheck | RecordVersionTests, ReplayRecordTests, PlayOptionsTests(TestRecordOldRulesDeleted), RunMusicSelectViewTests(TestScanRecordVersions), RunEditorPresentationTests(TestEditorSaveRecordVersions, 기록 경고) |
| 정확도 표시 형식 | `Presentation/AccuracyText.h` | TestAccuracyText, RunGameplayJudgementTests |
| 결과·그래프·판정 비율 원·Retry | `Modes/Mode/Results`, `Taiko/Results`, `GameScene/ResultScene` | PlayResultTests, ResultPresentationTests |

## 에디터·파일 형식

`Editor…`는 `Client/EditorScene/Submodules`, `Chart/…`는 `YOUMU.Chart`에 있다.

| 작업 | 소유 코드 | 회귀 |
| --- | --- | --- |
| 조립·모드/문서 교체 | EditorScene, EditorWorkspace, `Modes/`, `Chart/Editing/IEditorDocument` | EditorModeTests |
| 바뀐 부분 번호·양식·그린 영역 | EditorRevisions, EditorForm, EditorFieldEdit, EditorTextFields, EditorStage | EditorFoundationTests, EditorModeTests, EditorAudioViewTests |
| 모드 양식(Metadata, 노트 Inspector) | `Modes/IEditorModeForm`, EditorModeForm, EditorForm, `Tabs/EditorFormTab`, `Tabs/EditorMetadataTab`, `Modes/Taiko/TaikoEditorMetadata.cpp` | EditorFoundationTests, EditorModeTests, NewDifficultyTests |
| Song 칸(YMM 고치기·저장) | `Modes/Taiko/TaikoEditorMetadata.cpp`(DeclareSong), TaikoEditorMode(OpenDocument·NewDocument가 YMM을 붙임), `Chart/Editing/ChartEditor`(OpenMusic·ReplaceMusic·WriteMusic·Save), MusicParser(역할), EditorWorkspace(ReplaceMusic·SongTitle, Create), EditorShell(위쪽 줄 곡명) | TestChartSongEdits, EditorFoundationTests(TestMetadataSong), ChartReviewRegressionTests |
| 목록 창(Chart by, Song의 Title·Artist) | `Presentation/UiListDialog`, EditableList.h, EditorListWindow.cpp, `Modes/IEditorContext`(EditList), `Modes/Taiko/TaikoEditorMetadata.cpp` | EditorListTests |
| 셸(메뉴 줄·화면 탭·오른쪽 정렬 문서 이름·재생 줄·보기 탭 셋·아래 줄·박자 분할) | EditorShell, EditorMenuBar, EditorTransport, EditorShellView.cpp, EditorInput.cpp, `UiTheme::Editor`·`Transport` | EditorFoundationTests, EditorMenuTests, EditorAudioViewTests, NewDifficultyTests |
| 화면 배치·Compose 효과 행·목록·띠·Inspector·가운데 위 자리, 변경 위치와 종류 색 | EditorLayout, EditorView, EditorSurface, EditorChangeMarks, EditorTransport(타임라인 표시), EditorShellView.cpp, `Tabs/`, `Tabs/Channels/`, EditorCurvesDialog.cpp, `Modes/Taiko`, `UiTheme::Compose` | EditorModeTests, EditorAudioViewTests, EditorFoundationTests(TestComposePlaces) |
| Realtime 노트 수정 영역(가운데 위, 모드가 그림)·눈금자 금빛 틀·잘린 구간·Notes·Spacing | `Modes/IEditorMode`(EditorModeAreas::edit, ShownTimeRange), `Modes/Taiko/TaikoRealtimeView`·`TaikoEditorLayout.h`, `Tabs/EditorComposeTab`(Part::Edit)·`EditorComposeChannels.cpp`, EditorCutMarks.h, `Tabs/EditorNotesSpacing` | EditorModeTests(TestRealtimeEditArea, TestLaneArrangement, TestScoreSkinNotes), EditorFoundationTests(TestComposePlaces), EditorAudioViewTests(TestToolBar) |
| 경계 끌기(H 240–396, 두 번 눌러 360, View → Reset layout, Option.ini 저장, 위아래 화살표 포인터) | `Tabs/EditorComposeSplit.cpp`, EditorView(SplitHeight·DragSplit·ResetLayout·RequestPointerShape), `EditorLayout.h`(RealtimePlaces·DraggedSplitHeight), EditorLayoutSetting, EditorMenuBar(View), EditorInput.cpp(Alt+V·두 번 누르기) | EditorFoundationTests(TestComposePlaces), EditorAudioViewTests(TestSplit), EditorMenuTests |
| 효과 행 순서(끌기·머리 메뉴·Alt+↑/↓, Option.ini 저장) | `Tabs/EditorComposeRowOrder.cpp`, EditorWorkspace(RowOrder·MoveRow), EditorLayoutSetting, EditorInput.cpp(Esc·Alt 키·우클릭 전달), `App/EditorLayoutSettings.h` | EditorAudioViewTests(TestRowOrder), RunOptionsPanelTests(읽기 규칙) |
| Compose 도구 막대·키(Q·W·1–5)·변형·Ctrl+클릭·Ctrl+휠 | `Modes/Taiko`(TaikoEditorTool.h, TaikoEditorTools.cpp, TaikoEditorSelection.cpp), `Tabs/EditorComposeTab`, EditorInput.cpp, EditorLayout(Tool 치수) | EditorModeTests(TestToolKeyOrder, TestTaikoToolGroups), EditorAudioViewTests(TestToolBar) |
| Preview(보기 탭, 이 보기에서만 재구성·도구 꺼짐, 플레이 세션·작업 스레드·Live 스위치) | EditorPreviewPlay, `Tabs/EditorPreviewPane`, GameplayGearView, `GameFlow/AutoPlayLaunch`, `App/EditorLayoutSettings`(PreviewLive), EditorLayoutSetting(저장) | EditorModeTests(TestPreviewPlay, TestPreviewView, TimePreviewRebuild), EditorFoundationTests(TestPreviewSwitch, TestPreviewPane), OptionsPanelTests(TestEditorEntries), EditorAudioViewTests(TestRowOrder의 저장) |
| 저장 띠 | EditorSavedBand, EditorShell(ShowSaved), EditorWorkspace(Saves), `Presentation/NoticeFade.h`(개별 오프셋 알림과 함께 씀) | EditorSavedBandTests, TestNoticeFade |
| 메뉴·선택·붙여넣기·찾기/바꾸기·대화상자 | EditorMenuBar, EditorInput.cpp, EditorSelection.cpp, EditorClipboard.cpp, EditorFindReplace, EditorAlerts.cpp, 파일 다시 읽기(`EditorWorkspace::Reload`·`ChartFiles`) | EditorMenuTests, EditorModeTests, EditorAudioViewTests, EditorEditStressTests, EditorReloadTests, ChartEditorTests |
| 노트·타이밍·효과 편집·Undo/Redo·저장 | TaikoEditorNoteInspector(초안·Apply), TaikoEditorNotePanel(칸), EditorForms, `Chart/Editing/ChartEditor`, `Chart/Utility/IntervalIndex` | ChartEditorTests, ChartReviewRegressionTests, EditorModeTests, EditorEditStressTests, PerformanceRegressionTests |
| 메타데이터 편집(표시 머리만 / 전체 다시 만들기) | TaikoEditorMetadata(칸마다 경로), `Chart/Editing/ChartEditor`(ReplaceHeader·Replace), ChartEditorHistory(머리 기록·`RestoreHeader`), IEditorContext·EditorWorkspace(ReplaceHeader) | ChartEditorTests(TestMetadataHeaderEdits·TestMetadataHeaderEditCost), EditorFoundationTests(TestMetadataForm) |
| 파형·FFT·배속·offset·메트로놈 | EditorAnalysisController, EditorSpectrumCache, `Tabs/EditorAudioTab`(도구 줄 `Tabs/EditorAudioControls`, `Tabs/EditorFormTab`), EditorPlayback, EditorMetronome, `YOUMU.Editor/Audio` | EditorAudioAnalysisTests, EditorAudioAnalysisIntegrationTests, EditorAudioViewTests, EditorMetronomeTests, EditorPlaybackTests |
| `.osu` 곡 목록 | `Chart/Catalog`: OsuCatalog·IOsuListReader·CatalogScan·CatalogIndexFile, `GameFlow/OsuListReader`, SongCatalogLoader, SongSelectMenu, `GameFlow/SongDeletion`, 변환기 `Core/OsuChartReading`(ReadOsuListing) | OsuCatalogTests, RunOsuPlayTests, RunMusicSelectViewTests(TestSongLibraryListsOsu, TestSongLibraryOfOsuOnly, TestSongLibraryOfRefusedOsu, TestSongContextMenu) |
| `.osu` 바로 플레이 | `Modes/Mode`: ChartLoading·IOsuChartReader·PlayedNote, `Chart/Catalog`: OsuChartFile·ChartHash(`OsuChartVersionOf`), `GameFlow/OsuChartReader`, `YOUMU.Difficulty`(DifficultyRules), 변환기 `Core/OsuChartReading` | OsuChartLoadingTests, RunOsuPlayTests, RunReplaySceneTests(`--osu`), 변환기 OsuChartReadingTests |
| 채보 읽기에서 세션까지(`TimedChart`) | `Chart/Model/Submodules/TimedChart.h`, `Chart/Timing/ChartTiming`, `Chart/Automation/TimedEffects`, `Modes/Taiko/Submodules`: TaikoChartReading, TaikoSessionBuilder | TimedChartTests, TaikoModeTests, YmeEffectsTests, JudgementRegressionTests |
| YMM/YMP/YME 문법·효과·타이밍 | `Chart/Parsing`, `Chart/Model`, `Chart/Timing`, `Chart/Automation` | ChartParserTests, YmeEffectsTests, ChartEditorTests |
| 형식 버전 | `Chart/Model/Submodules`의 세 문서 헤더(버전 상수), `CheckFormatVersion`(ParserSupport.h), 세 파서, `Chart/Editing/ChartEditor`(저장) | TestChartFormatVersions, TestSavedChartFormatVersions, TestSongCatalogFormatVersions |
| 속도 효과(Scroll·Note·Overall) | `Chart/Automation`(EffectCommandKinds·ScrollAutomation), `PlaySession`(MinimumOverallSpeed·OverallSpeedAt), GameplayNoteView·GameplayNoteVisibility, 에디터 ScrollSpeedChannel | TestOverallSpeed, YmeEffectsTests, PlayOptionsTests, RunGameplayJudgementTests(TestOverallSpeedSpacing·Stress), RunEditorPresentationTests(TestBundleRows), 변환기 테스트 |

## 소유권 경계

- Scene은 Controller/Presenter를 소유하고 전환을 요청한다. UI는 전환 의도만 돌려준다.
- 노트·편집 원본은 안정 ID와 소유 트리를 유지한다. 화면·구간·효과 인덱스는 revision으로 갱신하는 읽기 전용 projection이다.
  실패한 수정은 원본과 이력을 보존한다.
- 저장 노트 ID는 파서, 모드 의미는 Taiko 정의, 표시는 NoteVisualKind, 기본 cue는 TaikoSoundIds가 맡는다.
  노트 규칙은 엔진·UI에 의존하지 않는다.
- 기능의 `.h/.cpp`를 함께 두고 물리 경로와 `.vcxproj.filters`를 맞춘다.
- 테스트는 ClientLogic의 공통 상태를 쓰고 Client 구현 `.cpp`를 include하지 않는다.

## 구조 그림

아래 코드를 바꾸면 그 그림·표를 같은 PR에서 고친다.

| 그림·표 | 근거 코드 |
| --- | --- |
| [프로젝트 의존·층](../Architecture/Overview.md#저장소와-프로젝트-의존) | 각 `.vcxproj`의 `ProjectReference`·include 경로(`YOUMU.Diagnostics`, `YOUMU.Text`), `Scripts/CheckArchitecture.ps1` |
| [Scene 클래스와 수명](../Architecture/Overview.md#화면scene) | `App/YOUMUGame`, `GameFlow/YOUMUSceneIds.h`, 각 Scene 헤더 |
| [플레이 클래스](../Architecture/Gameplay.md#클래스) | RhythmTestScene, GameplaySessionController, GameplayAudioSession, GameplayPresenter, PlaySession, ScrollGear, TaikoSessionBuilder |
| [플레이 상태 전이](../Architecture/Gameplay.md#상태-전이) | `PlayState`, GameplaySessionController, GameplayInput.cpp, GameplayPause.cpp |
| [실행 순서](../Architecture/ExecutionFlow.md)·[플레이 한 프레임](../Architecture/ExecutionFlow.md#플레이-한-프레임) | `App/Main.cpp`, YOUMUGame, `RhythmTestScene::Update/Render` |
| [작업 흐름](Workflow.md) | 작업 규칙(코드 없음) |
| 엔진 [EngineOverview](../../Dependencies/PhantomCore/Docs/EngineOverview.md) | 엔진 `Engine/Core/App/Engine.cpp`, `SceneGameClient.h` |
