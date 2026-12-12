#include <gtest/gtest.h>

#include "AutoPageTurnInterval.h"
#include "EpubReaderMenuModel.h"
#include "FrontlightPanelModel.h"
#include "PendingOverlayResume.h"
#include "components/SliderValue.h"

TEST(ReaderDrawerModel, TabOrderMatchesTouchDesign) {
  EXPECT_EQ(static_cast<uint8_t>(ReaderDrawerTab::Font), 0);
  EXPECT_EQ(static_cast<uint8_t>(ReaderDrawerTab::Layout), 1);
  EXPECT_EQ(static_cast<uint8_t>(ReaderDrawerTab::More), 2);
  EXPECT_EQ(static_cast<uint8_t>(ReaderDrawerTab::Location), 3);
  EXPECT_EQ(static_cast<uint8_t>(ReaderDrawerTab::Settings), 4);
}

TEST(ReaderDrawerModel, ButtonTabsWrapAtBothEnds) {
  EXPECT_EQ(adjacentReaderDrawerTab(ReaderDrawerTab::Settings, true), ReaderDrawerTab::Font);
  EXPECT_EQ(adjacentReaderDrawerTab(ReaderDrawerTab::Font, false), ReaderDrawerTab::Settings);
  EXPECT_EQ(adjacentReaderDrawerTab(ReaderDrawerTab::More, true), ReaderDrawerTab::Location);
}

TEST(ReaderDrawerModel, ButtonSliderFocusEditAndBackAreExplicit) {
  ReaderButtonSliderState state;
  EXPECT_EQ(readerButtonSliderInput(state, ReaderButtonSliderInput::Next), ReaderButtonSliderAction::None);
  EXPECT_EQ(state.focus, 1);
  EXPECT_EQ(readerButtonSliderInput(state, ReaderButtonSliderInput::Confirm), ReaderButtonSliderAction::None);
  EXPECT_TRUE(state.editing);
  EXPECT_EQ(readerButtonSliderInput(state, ReaderButtonSliderInput::Next), ReaderButtonSliderAction::Increase);
  EXPECT_EQ(readerButtonSliderInput(state, ReaderButtonSliderInput::Previous), ReaderButtonSliderAction::Decrease);
  EXPECT_EQ(readerButtonSliderInput(state, ReaderButtonSliderInput::Back), ReaderButtonSliderAction::None);
  EXPECT_FALSE(state.editing);
  EXPECT_EQ(readerButtonSliderInput(state, ReaderButtonSliderInput::Previous), ReaderButtonSliderAction::None);
  EXPECT_EQ(state.focus, 0);
  EXPECT_EQ(readerButtonSliderInput(state, ReaderButtonSliderInput::Back), ReaderButtonSliderAction::LeavePane);
}

TEST(ReaderDrawerModel, FailedPreviewRestoresFontWithoutDiscardingOtherEdits) {
  ReaderSettingsDraft draft;
  draft.fontFamily = 2;
  draft.readerFontPointSize = 25;
  draft.sdFontFamilyName[0] = 'X';
  draft.orientation = 3;
  draft.hyphenationEnabled = 1;
  draft.screenMarginHorizontal = 45;
  ReaderSettingsDraft lastGood;
  lastGood.fontFamily = 1;
  lastGood.readerFontPointSize = 18;
  lastGood.orientation = 0;
  lastGood.screenMarginHorizontal = 15;

  restoreReaderDraftFont(draft, lastGood);
  EXPECT_EQ(draft.fontFamily, 1);
  EXPECT_EQ(draft.readerFontPointSize, 18);
  EXPECT_EQ(draft.sdFontFamilyName[0], '\0');
  EXPECT_EQ(draft.orientation, 3);
  EXPECT_EQ(draft.hyphenationEnabled, 1);
  EXPECT_EQ(draft.screenMarginHorizontal, 45);
}

TEST(ReaderDrawerModel, UnavailableSampleKeepsSizeInSameSdFamily) {
  ReaderSettingsDraft previous;
  std::strcpy(previous.sdFontFamilyName.data(), "LexendDeca-CG");
  previous.readerFontPointSize = 14;
  auto draft = previous;
  draft.readerFontPointSize = 15;
  restoreUnpreviewedSdFamily(draft, previous);
  EXPECT_EQ(draft.readerFontPointSize, 15);
  std::strcpy(draft.sdFontFamilyName.data(), "Another family");
  restoreUnpreviewedSdFamily(draft, previous);
  EXPECT_STREQ(draft.sdFontFamilyName.data(), "LexendDeca-CG");
  EXPECT_EQ(draft.readerFontPointSize, 14);
}

TEST(ReaderDrawerModel, TapSlidersSnapArbitraryValuesToTheNearestFive) {
  EXPECT_EQ(snapSliderTapValue(82, 70, 200, 5), 80);   // Line Spacing
  EXPECT_EQ(snapSliderTapValue(83, 70, 200, 5), 85);   // Line Spacing
  EXPECT_EQ(snapSliderTapValue(8, 5, 150, 5), 10);     // Screen Margin
  EXPECT_EQ(snapSliderTapValue(43, 0, 100, 5), 45);    // Go to %
  EXPECT_EQ(snapSliderTapValue(118, 5, 120, 5), 120);  // Auto Page Turn
  EXPECT_EQ(snapSliderTapValue(43, 0, 100, 1), 43);    // Fixed values stay exact
  EXPECT_EQ(snapSliderTapValue(3, 0, 4, 1), 3);        // Word spacing levels stay numeric and exact
}

TEST(ReaderDrawerModel, DrawerStateRoundTripsWithoutLosingScrollOrFontPreview) {
  ReaderDrawerState original;
  original.tab = ReaderDrawerTab::Location;
  original.pane = ReaderDrawerPane::EnumOptions;
  original.selectedIndex = 17;
  original.rootTopIndex = {2, 4, 6, 8, 10};
  original.paneTopIndex = 13;
  original.pendingFontIndex = 5;

  const ReaderDrawerState restored = original;
  EXPECT_EQ(restored.tab, ReaderDrawerTab::Location);
  EXPECT_EQ(restored.pane, ReaderDrawerPane::EnumOptions);
  EXPECT_EQ(restored.selectedIndex, 17);
  EXPECT_EQ(restored.rootTopIndex, (std::array<int16_t, READER_DRAWER_TAB_COUNT>{2, 4, 6, 8, 10}));
  EXPECT_EQ(restored.paneTopIndex, 13);
  EXPECT_EQ(restored.pendingFontIndex, 5);
}

TEST(ReaderDrawerModel, ResumeRestoresScrollToTheActiveRootOrPane) {
  ReaderDrawerState root;
  root.tab = ReaderDrawerTab::Settings;
  root.pane = ReaderDrawerPane::Root;
  restoreReaderDrawerScroll(root, 7);
  EXPECT_EQ(root.rootTopIndex[static_cast<size_t>(ReaderDrawerTab::Settings)], 7);
  EXPECT_EQ(root.paneTopIndex, 0);

  ReaderDrawerState pane;
  pane.tab = ReaderDrawerTab::Location;
  pane.pane = ReaderDrawerPane::EnumOptions;
  restoreReaderDrawerScroll(pane, 11);
  EXPECT_EQ(pane.paneTopIndex, 11);
  EXPECT_EQ(pane.rootTopIndex[static_cast<size_t>(ReaderDrawerTab::Location)], 0);
}

TEST(ReaderDrawerModel, CatalogOrderAndConditionalRowsMatchTouchDesign) {
  const ReaderDrawerCatalog minimal = makeReaderDrawerCatalog({});
  const auto& font = minimal[static_cast<size_t>(ReaderDrawerTab::Font)];
#if FREEINK_DEVICE_EEGO_A4
  constexpr int extraToneRow = 1;
  EXPECT_EQ(font.items[5], ReaderDrawerCatalogItem::TwoToneTextAa);
#else
  constexpr int extraToneRow = 0;
#endif
  EXPECT_EQ(font.count, 9 + extraToneRow);
  EXPECT_EQ(font.items[0], ReaderDrawerCatalogItem::ReaderFont);
  EXPECT_EQ(font.items[2], ReaderDrawerCatalogItem::Spacing);
  EXPECT_EQ(font.items[3], ReaderDrawerCatalogItem::CharacterSpacing);
  EXPECT_EQ(font.items[4], ReaderDrawerCatalogItem::TextAa);
  EXPECT_EQ(font.items[5 + extraToneRow], ReaderDrawerCatalogItem::TextDarkness);
  EXPECT_EQ(font.items[6 + extraToneRow], ReaderDrawerCatalogItem::Focus);
  EXPECT_EQ(font.items[7 + extraToneRow], ReaderDrawerCatalogItem::GuideDots);
  EXPECT_EQ(font.items[8 + extraToneRow], ReaderDrawerCatalogItem::RuledLines);

  const auto& layout = minimal[static_cast<size_t>(ReaderDrawerTab::Layout)];
  EXPECT_EQ(layout.count, 9);
  EXPECT_EQ(layout.items[0], ReaderDrawerCatalogItem::Margins);
  EXPECT_EQ(layout.items[3], ReaderDrawerCatalogItem::Images);
  EXPECT_EQ(layout.items[4], ReaderDrawerCatalogItem::Hyphenation);

  const auto& minimalMore = minimal[static_cast<size_t>(ReaderDrawerTab::More)];
  EXPECT_EQ(minimalMore.count, 3);
  EXPECT_EQ(minimalMore.items[0], ReaderDrawerCatalogItem::SelectChapter);
  EXPECT_EQ(minimalMore.items[2], ReaderDrawerCatalogItem::AutoPageTurn);

  ReaderDrawerAvailability stableAvailable{};
  stableAvailable.hasStablePageNumbers = true;
  const ReaderDrawerCatalog stableCatalog = makeReaderDrawerCatalog(stableAvailable);
  const auto& stableMore = stableCatalog[static_cast<size_t>(ReaderDrawerTab::More)];
  EXPECT_EQ(stableMore.count, 4);
  EXPECT_EQ(stableMore.items[1], ReaderDrawerCatalogItem::GoToPercent);
  EXPECT_EQ(stableMore.items[2], ReaderDrawerCatalogItem::GoToStablePage);

  const auto& minimalLocation = minimal[static_cast<size_t>(ReaderDrawerTab::Location)];
  EXPECT_EQ(minimalLocation.count, 8);
  EXPECT_EQ(minimalLocation.items[0], ReaderDrawerCatalogItem::BookmarkToggle);
  EXPECT_EQ(minimalLocation.items[1], ReaderDrawerCatalogItem::SaveClipping);
  EXPECT_EQ(minimalLocation.items[2], ReaderDrawerCatalogItem::SyncProgress);
  EXPECT_EQ(minimalLocation.items[3], ReaderDrawerCatalogItem::BookFusionSync);
  EXPECT_EQ(minimalLocation.items[4], ReaderDrawerCatalogItem::NearbyPositionSync);
  EXPECT_EQ(minimalLocation.items[5], ReaderDrawerCatalogItem::SendNearbyBook);
  EXPECT_EQ(minimalLocation.items[6], ReaderDrawerCatalogItem::Screenshot);
  EXPECT_EQ(minimalLocation.items[7], ReaderDrawerCatalogItem::DisplayQr);

  const ReaderDrawerCatalog complete = makeReaderDrawerCatalog({true, true, true, true, true, true});
  const auto& more = complete[static_cast<size_t>(ReaderDrawerTab::More)];
  EXPECT_EQ(more.count, 7);
  EXPECT_EQ(more.items[0], ReaderDrawerCatalogItem::Lookup);
  EXPECT_EQ(more.items[1], ReaderDrawerCatalogItem::LookupHistory);
  EXPECT_EQ(more.items[2], ReaderDrawerCatalogItem::SelectChapter);
  EXPECT_EQ(more.items[3], ReaderDrawerCatalogItem::GoToPercent);
  EXPECT_EQ(more.items[4], ReaderDrawerCatalogItem::GoToStablePage);
  EXPECT_EQ(more.items[5], ReaderDrawerCatalogItem::AutoPageTurn);

  const auto& location = complete[static_cast<size_t>(ReaderDrawerTab::Location)];
  EXPECT_EQ(location.count, 11);
  EXPECT_EQ(location.items[0], ReaderDrawerCatalogItem::BookmarkToggle);
  EXPECT_EQ(location.items[1], ReaderDrawerCatalogItem::ViewBookmarks);
  EXPECT_EQ(location.items[2], ReaderDrawerCatalogItem::DeleteBookmarks);
  EXPECT_EQ(location.items[3], ReaderDrawerCatalogItem::SaveClipping);
  EXPECT_EQ(location.items[4], ReaderDrawerCatalogItem::ViewClippings);
  EXPECT_EQ(location.items[5], ReaderDrawerCatalogItem::SyncProgress);
  EXPECT_EQ(location.items[6], ReaderDrawerCatalogItem::BookFusionSync);
  EXPECT_EQ(location.items[7], ReaderDrawerCatalogItem::NearbyPositionSync);
  EXPECT_EQ(location.items[8], ReaderDrawerCatalogItem::SendNearbyBook);
  EXPECT_EQ(location.items[9], ReaderDrawerCatalogItem::Screenshot);
  EXPECT_EQ(location.items[10], ReaderDrawerCatalogItem::DisplayQr);

  const auto& settings = complete[static_cast<size_t>(ReaderDrawerTab::Settings)];
  EXPECT_EQ(settings.count, 12);
  EXPECT_EQ(settings.items[0], ReaderDrawerCatalogItem::StatusBar);
  EXPECT_EQ(settings.items[1], ReaderDrawerCatalogItem::Controls);
  EXPECT_EQ(settings.items[5], ReaderDrawerCatalogItem::ToggleCompleted);
  EXPECT_EQ(settings.items[6], ReaderDrawerCatalogItem::ToggleArchived);
  EXPECT_EQ(settings.items[7], ReaderDrawerCatalogItem::TrackBookStats);
  EXPECT_EQ(settings.items[8], ReaderDrawerCatalogItem::ResetReadingPace);
  EXPECT_EQ(settings.items[11], ReaderDrawerCatalogItem::ResetBookReaderSettings);
}

TEST(ReaderDrawerModel, SettingsTabSwapsToCycleStatusForAo3Books) {
  // An AO3 fic's Finished/Archived state is driven by its own 5-state status cycle and its own
  // index-aware Archive Fic/Restore, not the generic ToggleCompleted/ToggleArchived pair -- matching
  // the button-driven menu's own isAo3Book split.
  ReaderDrawerAvailability ao3Available{};
  ao3Available.isAo3Book = true;
  const ReaderDrawerCatalog ao3Catalog = makeReaderDrawerCatalog(ao3Available);
  const auto& settings = ao3Catalog[static_cast<size_t>(ReaderDrawerTab::Settings)];
  EXPECT_EQ(settings.count, 10);
  EXPECT_EQ(settings.items[5], ReaderDrawerCatalogItem::CycleStatus);
  EXPECT_EQ(settings.items[6], ReaderDrawerCatalogItem::TrackBookStats);
  EXPECT_EQ(settings.items[7], ReaderDrawerCatalogItem::DeleteCache);
}

TEST(ReaderDrawerModel, StatsRowsFollowGlobalAndBookTrackingChoices) {
  ReaderDrawerAvailability available{};
  available.buttonDevice = true;
  available.bookStatsEnabled = false;
  auto catalog = makeReaderDrawerCatalog(available);
  EXPECT_EQ(catalog[static_cast<size_t>(ReaderDrawerTab::More)].count, 3);
  const auto& settings = catalog[static_cast<size_t>(ReaderDrawerTab::Settings)];
  EXPECT_EQ(settings.items[7], ReaderDrawerCatalogItem::TrackBookStats);
  EXPECT_EQ(settings.items[settings.count - 1], ReaderDrawerCatalogItem::ResetBookReaderSettings);

  available.globalStatsEnabled = false;
  catalog = makeReaderDrawerCatalog(available);
  const auto& globalOffSettings = catalog[static_cast<size_t>(ReaderDrawerTab::Settings)];
  for (uint8_t i = 0; i < globalOffSettings.count; ++i) {
    EXPECT_NE(globalOffSettings.items[i], ReaderDrawerCatalogItem::TrackBookStats);
    EXPECT_NE(globalOffSettings.items[i], ReaderDrawerCatalogItem::DeleteStats);
  }
}

TEST(ReaderDrawerModel, PromotionAppearsAfterResetOnlyWhenTheBookHasOverrides) {
  for (const bool buttonDevice : {false, true}) {
    ReaderDrawerAvailability available{};
    available.buttonDevice = buttonDevice;
    available.showReadingPaceReset = true;
    const auto inherited = makeReaderDrawerCatalog(available)[static_cast<size_t>(ReaderDrawerTab::Settings)];
    ASSERT_GT(inherited.count, 0);
    EXPECT_EQ(inherited.items[inherited.count - 1], ReaderDrawerCatalogItem::ResetBookReaderSettings);

    available.hasBookReaderOverrides = true;
    const auto customized = makeReaderDrawerCatalog(available)[static_cast<size_t>(ReaderDrawerTab::Settings)];
    ASSERT_EQ(customized.count, inherited.count + 1);
    EXPECT_EQ(customized.items[customized.count - 2], ReaderDrawerCatalogItem::ResetBookReaderSettings);
    EXPECT_EQ(customized.items[customized.count - 1], ReaderDrawerCatalogItem::SetBookReaderSettingsAsDefault);
  }
}

TEST(ReaderDrawerModel, ButtonDevicesRestoreReadingStatsInMoreTab) {
  // ReadingStats is still button-device-only (unlike the Location-tab sync rows below,
  // which now show on every device -- see SyncRowsAppearInLocationTabRegardlessOfDevice).
  ReaderDrawerAvailability available{};
  available.buttonDevice = true;
  const ReaderDrawerCatalog catalog = makeReaderDrawerCatalog(available);
  const auto& more = catalog[static_cast<size_t>(ReaderDrawerTab::More)];
  EXPECT_EQ(more.count, 4);
  EXPECT_EQ(more.items[3], ReaderDrawerCatalogItem::ReadingStats);
}

TEST(ReaderDrawerModel, SyncRowsAppearInLocationTabRegardlessOfDevice) {
  // SyncProgress/BookFusionSync/NearbyPositionSync/SendNearbyBook used to be gated on
  // available.buttonDevice -- an artifact of the old separate touch menu never having had
  // them, not a deliberate touch-UX choice. Fixed 2026-10-23: they now show on every device,
  // with the reader-menu-visibility veto giving touch users an opt-out if they don't want them.
  ReaderDrawerAvailability touchAvailable{};
  touchAvailable.buttonDevice = false;
  const ReaderDrawerCatalog touchCatalog = makeReaderDrawerCatalog(touchAvailable);
  const auto& touchLocation = touchCatalog[static_cast<size_t>(ReaderDrawerTab::Location)];
  EXPECT_EQ(touchLocation.count, 8);
  EXPECT_EQ(touchLocation.items[2], ReaderDrawerCatalogItem::SyncProgress);
  EXPECT_EQ(touchLocation.items[3], ReaderDrawerCatalogItem::BookFusionSync);
  EXPECT_EQ(touchLocation.items[4], ReaderDrawerCatalogItem::NearbyPositionSync);
  EXPECT_EQ(touchLocation.items[5], ReaderDrawerCatalogItem::SendNearbyBook);
  EXPECT_EQ(touchLocation.items[6], ReaderDrawerCatalogItem::Screenshot);
  EXPECT_EQ(touchLocation.items[7], ReaderDrawerCatalogItem::DisplayQr);

  ReaderDrawerAvailability buttonAvailable{};
  buttonAvailable.buttonDevice = true;
  buttonAvailable.hasBookmarks = true;
  buttonAvailable.hasClippings = true;
  const ReaderDrawerCatalog buttonCatalog = makeReaderDrawerCatalog(buttonAvailable);
  const auto& buttonLocation = buttonCatalog[static_cast<size_t>(ReaderDrawerTab::Location)];
  EXPECT_EQ(buttonLocation.count, 11);
  EXPECT_EQ(buttonLocation.items[5], ReaderDrawerCatalogItem::SyncProgress);
  EXPECT_EQ(buttonLocation.items[6], ReaderDrawerCatalogItem::BookFusionSync);
}

TEST(ReaderDrawerModel, ChangeMaskSeparatesPreviewRelayoutAndOrientation) {
  const auto mask =
      ReaderSettingsChangeMask::Preview | ReaderSettingsChangeMask::Relayout | ReaderSettingsChangeMask::Orientation;
  EXPECT_TRUE(hasReaderSettingsChange(mask, ReaderSettingsChangeMask::Preview));
  EXPECT_TRUE(hasReaderSettingsChange(mask, ReaderSettingsChangeMask::Relayout));
  EXPECT_TRUE(hasReaderSettingsChange(mask, ReaderSettingsChangeMask::Orientation));
  EXPECT_FALSE(hasReaderSettingsChange(mask, ReaderSettingsChangeMask::NonLayout));
}

TEST(FrontlightPanelModel, ChoosesCurrentThenLastThenDeviceStats) {
  EXPECT_EQ(chooseFrontlightBookSource(true, true, true), FrontlightBookSource::CurrentBook);
  EXPECT_EQ(chooseFrontlightBookSource(false, false, true), FrontlightBookSource::LastBook);
  EXPECT_EQ(chooseFrontlightBookSource(true, false, true), FrontlightBookSource::LastBook);
  EXPECT_EQ(chooseFrontlightBookSource(false, false, false), FrontlightBookSource::DeviceOnly);
}

TEST(FrontlightPanelModel, ActiveReaderBookRequiresReaderAndExistingBook) {
  EXPECT_TRUE(hasFrontlightActiveReaderBook(true, true));
  EXPECT_FALSE(hasFrontlightActiveReaderBook(false, true));
  EXPECT_FALSE(hasFrontlightActiveReaderBook(true, false));
}

TEST(FrontlightPanelModel, ReaderDetailsRequireAnOpenReaderWithoutFrontlight) {
  EXPECT_TRUE(shouldShowReaderDetails(false, true));
  EXPECT_FALSE(shouldShowReaderDetails(true, true));
  EXPECT_FALSE(shouldShowReaderDetails(false, false));
  EXPECT_FALSE(shouldShowReaderDetails(true, false));
}

TEST(FrontlightPanelModel, ReaderTopDrawerRequiresTouchAndUsefulContent) {
  EXPECT_FALSE(supportsReaderTopDrawer(false, true, true));
  EXPECT_FALSE(supportsReaderTopDrawer(false, true, false));
  EXPECT_FALSE(supportsReaderTopDrawer(false, false, true));
  EXPECT_TRUE(supportsReaderTopDrawer(true, true, false));
  EXPECT_TRUE(supportsReaderTopDrawer(true, true, true));
  // A touch device with a Home key but no light must not expose brightness
  // controls from Home/Settings. The Home key does not decide drawer content.
  EXPECT_FALSE(supportsReaderTopDrawer(true, false, false));
  EXPECT_TRUE(supportsReaderTopDrawer(true, false, true));
}

TEST(ReaderDrawerModel, PercentStepsDoNotBecomeSettingsChanges) {
  EXPECT_TRUE(readerDrawerStepChangesSettings(ReaderDrawerPane::Spacing));
  EXPECT_TRUE(readerDrawerStepChangesSettings(ReaderDrawerPane::Margins));
  EXPECT_TRUE(readerDrawerStepChangesSettings(ReaderDrawerPane::AutoPageTurn));
  EXPECT_FALSE(readerDrawerStepChangesSettings(ReaderDrawerPane::Percent));
  EXPECT_TRUE(readerDrawerSliderPreviewsText(ReaderDrawerPane::Spacing));
  EXPECT_TRUE(readerDrawerSliderPreviewsText(ReaderDrawerPane::Margins));
  EXPECT_FALSE(readerDrawerSliderPreviewsText(ReaderDrawerPane::AutoPageTurn));
  EXPECT_FALSE(readerDrawerSliderPreviewsText(ReaderDrawerPane::Percent));
  EXPECT_FALSE(readerDrawerSliderPreviewsText(ReaderDrawerPane::StablePage));
}

TEST(ReaderDrawerModel, AntiAliasingOnlyRunsWhenTheReaderPreviewWasRedrawn) {
  EXPECT_TRUE(shouldRenderReaderDrawerAntiAliasing(true, true, true));
  EXPECT_FALSE(shouldRenderReaderDrawerAntiAliasing(false, true, true));
  EXPECT_FALSE(shouldRenderReaderDrawerAntiAliasing(true, false, true));
  EXPECT_FALSE(shouldRenderReaderDrawerAntiAliasing(true, true, false));
}

TEST(ReaderDrawerModel, TouchModeDoesNotRenderPhysicalButtonFocus) {
  EXPECT_FALSE(isReaderDrawerRowFocused(false, 0, 0));
  EXPECT_EQ(readerDrawerFocusedWindowIndex(false, 7, 5), -1);

  EXPECT_TRUE(isReaderDrawerRowFocused(true, 0, 0));
  EXPECT_FALSE(isReaderDrawerRowFocused(true, 0, 1));
  EXPECT_EQ(readerDrawerFocusedWindowIndex(true, 7, 5), 2);
}

TEST(ReaderDrawerModel, RootRowsUseStandardDrawerCadence) { EXPECT_EQ(readerDrawerVisibleRows(260, 52, 8), 4); }

TEST(ReaderDrawerModel, LandscapeRootHeightReservesFourRealRows) {
  EXPECT_EQ(readerDrawerListHeightForRows(4, 52, 8), 232);
}

TEST(ReaderDrawerModel, TallLandscapeSheetCoversDualSlidersAndTheKeypadPanes) {
  EXPECT_TRUE(readerDrawerNeedsTallLandscapeSheet(ReaderDrawerPane::Spacing));
  EXPECT_TRUE(readerDrawerNeedsTallLandscapeSheet(ReaderDrawerPane::Margins));
  EXPECT_TRUE(readerDrawerNeedsTallLandscapeSheet(ReaderDrawerPane::Percent));
  EXPECT_TRUE(readerDrawerNeedsTallLandscapeSheet(ReaderDrawerPane::StablePage));
  EXPECT_FALSE(readerDrawerNeedsTallLandscapeSheet(ReaderDrawerPane::Root));
  EXPECT_FALSE(readerDrawerNeedsTallLandscapeSheet(ReaderDrawerPane::AutoPageTurn));
}

TEST(ReaderDrawerModel, DirtyPreviewCanReplaceAStaleExternalBackdrop) {
  EXPECT_FALSE(readerDrawerNeedsExternalBackdrop(true, true, false));
  EXPECT_FALSE(readerDrawerNeedsExternalBackdrop(true, false, true));
  EXPECT_TRUE(readerDrawerNeedsExternalBackdrop(false, true, true));
  EXPECT_TRUE(readerDrawerNeedsExternalBackdrop(true, false, false));
}

TEST(PendingOverlayResume, ConsumptionIsOneShot) {
  PendingOverlayResume stored;
  stored.origin = PendingOverlayOrigin::Reader;
  stored.overlay = PendingOverlayType::FrontlightDrawer;
  stored.selectedIndex = 3;
  stored.bookPath = "/books/test.epub";
  stored.readerOrientation = 0;
  stored.preserveReaderOrientation = true;

  PendingOverlayResume consumed;
  EXPECT_TRUE(consumePendingOverlayResumeOnce(stored, consumed));
  EXPECT_FALSE(stored.valid());
  EXPECT_EQ(consumed.origin, PendingOverlayOrigin::Reader);
  EXPECT_EQ(consumed.overlay, PendingOverlayType::FrontlightDrawer);
  EXPECT_EQ(consumed.selectedIndex, 3);
  EXPECT_EQ(consumed.bookPath, "/books/test.epub");
  EXPECT_EQ(consumed.readerOrientation, 0);
  EXPECT_TRUE(consumed.preserveReaderOrientation);

  PendingOverlayResume second;
  EXPECT_FALSE(consumePendingOverlayResumeOnce(stored, second));
}

TEST(ReaderDrawerModel, SamplePreviewCoversLiveTextSettingsOnly) {
  using Pane = ReaderDrawerPane;
  using Tab = ReaderDrawerTab;
  using Row = ReaderDrawerCatalogItem;
  EXPECT_TRUE(readerDrawerShowsSamplePreview(Pane::Root, Tab::Font, Row::FontSize));
  for (const auto pane : {Pane::ReaderFont, Pane::FontFamily, Pane::Spacing, Pane::Margins})
    EXPECT_TRUE(readerDrawerShowsSamplePreview(pane, Tab::Layout, Row::FontSize));
  for (const auto row : {Row::FontSize, Row::Alignment, Row::RuledLines})
    EXPECT_TRUE(readerDrawerShowsSamplePreview(Pane::EnumOptions, Tab::Layout, row));
  for (const auto tab : {Tab::Layout, Tab::More, Tab::Location, Tab::Settings})
    EXPECT_FALSE(readerDrawerShowsSamplePreview(Pane::Root, tab, Row::FontSize));
  for (const auto row : {Row::Orientation, Row::DictionaryFontFamily, Row::DictionaryFontSize, Row::Images})
    EXPECT_FALSE(readerDrawerShowsSamplePreview(Pane::EnumOptions, Tab::Layout, row));
  EXPECT_FALSE(readerDrawerShowsSamplePreview(Pane::DictionaryFont, Tab::Font, Row::FontSize));
}

TEST(PendingOverlayResume, FileBrowserReturnPreservesLargeListPosition) {
  PendingOverlayResume stored;
  stored.origin = PendingOverlayOrigin::FileBrowser;
  EXPECT_FALSE(stored.valid());
  stored.fileBrowserPath = "/books";
  stored.selectedIndex = 40000;
  stored.scrollPosition = 39990;

  PendingOverlayResume consumed;
  ASSERT_TRUE(consumePendingOverlayResumeOnce(stored, consumed));
  EXPECT_EQ(consumed.fileBrowserPath, "/books");
  EXPECT_EQ(consumed.selectedIndex, 40000);
  EXPECT_EQ(consumed.scrollPosition, 39990);
  EXPECT_FALSE(stored.valid());
  EXPECT_TRUE(stored.fileBrowserPath.empty());
}

TEST(ReaderDrawerModel, LandscapePreviewPanesPlaceSamplePreviewBesideControls) {
  EXPECT_TRUE(readerDrawerSamplePreviewBesideControls(true));
  EXPECT_FALSE(readerDrawerSamplePreviewBesideControls(false));
}

TEST(ReaderDrawerModelTest, CharacterSpacingReservesPreviewAndUsesSliderInput) {
  EXPECT_TRUE(readerDrawerStepChangesSettings(ReaderDrawerPane::CharacterSpacing));
  EXPECT_TRUE(readerDrawerShowsSamplePreview(ReaderDrawerPane::CharacterSpacing, ReaderDrawerTab::Font,
                                             ReaderDrawerCatalogItem::CharacterSpacing));
  EXPECT_TRUE(readerDrawerSliderPreviewsText(ReaderDrawerPane::CharacterSpacing));
}

TEST(ReaderDrawerModel, HiddenRowVetoSkipsOnlyThatItem) {
  const ReaderDrawerCatalog complete = makeReaderDrawerCatalog({true, true, true, true, true, true});
  const auto& baselineMore = complete[static_cast<size_t>(ReaderDrawerTab::More)];
  ASSERT_EQ(baselineMore.items[3], ReaderDrawerCatalogItem::GoToPercent);
  const int goToPercentBit = readerDrawerItemVisibilityBit(ReaderDrawerCatalogItem::GoToPercent);
  ASSERT_GE(goToPercentBit, 0);

  const ReaderDrawerCatalog withHidden =
      makeReaderDrawerCatalog({true, true, true, true, true, true}, 1ULL << goToPercentBit);
  const auto& more = withHidden[static_cast<size_t>(ReaderDrawerTab::More)];
  EXPECT_EQ(more.count, baselineMore.count - 1);
  for (uint8_t i = 0; i < more.count; ++i) {
    EXPECT_NE(more.items[i], ReaderDrawerCatalogItem::GoToPercent);
  }
  // Nothing else in the same tab moved out of its relative order.
  EXPECT_EQ(more.items[0], ReaderDrawerCatalogItem::Lookup);
  EXPECT_EQ(more.items[2], ReaderDrawerCatalogItem::SelectChapter);
  EXPECT_EQ(more.items[3], ReaderDrawerCatalogItem::GoToStablePage);
}

TEST(ReaderDrawerModel, HiddenRowVetoNeverTouchesFontOrLayoutTabs) {
  // All bits set: if any Font/Layout item carried a bit, hiding "everything" would empty
  // those tabs too. They must be fully unaffected -- those are settings pickers, not
  // optional menu actions.
  const ReaderDrawerCatalog allHidden = makeReaderDrawerCatalog({true, true, true, true, true, true}, ~0ULL);
  const ReaderDrawerCatalog none = makeReaderDrawerCatalog({true, true, true, true, true, true});
  const auto& font = allHidden[static_cast<size_t>(ReaderDrawerTab::Font)];
  const auto& layout = allHidden[static_cast<size_t>(ReaderDrawerTab::Layout)];
  EXPECT_EQ(font.count, none[static_cast<size_t>(ReaderDrawerTab::Font)].count);
  EXPECT_EQ(layout.count, none[static_cast<size_t>(ReaderDrawerTab::Layout)].count);
  // The action tabs, by contrast, are emptied entirely.
  EXPECT_EQ(allHidden[static_cast<size_t>(ReaderDrawerTab::More)].count, 0);
  EXPECT_EQ(allHidden[static_cast<size_t>(ReaderDrawerTab::Location)].count, 0);
  EXPECT_EQ(allHidden[static_cast<size_t>(ReaderDrawerTab::Settings)].count, 0);
}

TEST(ReaderDrawerModel, VisibilityBitsAreStableAndUniqueAcrossEveryHideableItem) {
  // Every item the real catalog can ever add (full availability) either opts out (-1,
  // Font/Layout only) or claims a bit no other item claims -- a duplicate would silently
  // hide two unrelated rows together. Covers both the shared catalog and this branch's own
  // AO3-only CycleStatus item.
  const ReaderDrawerCatalog complete = makeReaderDrawerCatalog({true, true, true, true, true, true});
  ReaderDrawerAvailability ao3Available = {true, true, true, true, true, true};
  ao3Available.isAo3Book = true;
  const ReaderDrawerCatalog ao3Complete = makeReaderDrawerCatalog(ao3Available);
  // The two catalogs legitimately re-list the same shared items under the same bits (Lookup,
  // StatusBar, etc.); only a DIFFERENT item claiming an already-claimed bit is the bug to catch.
  std::array<bool, 64> seen{};
  std::array<ReaderDrawerCatalogItem, 64> claimedBy{};
  for (const ReaderDrawerCatalog* catalog : {&complete, &ao3Complete}) {
    for (const auto& tab : *catalog) {
      for (uint8_t i = 0; i < tab.count; ++i) {
        const int bit = readerDrawerItemVisibilityBit(tab.items[i]);
        ASSERT_GE(bit, -1);
        if (bit < 0) continue;
        ASSERT_LT(bit, 64);
        if (seen[bit]) {
          EXPECT_EQ(claimedBy[bit], tab.items[i]) << "bit " << bit << " claimed by more than one catalog item";
        } else {
          seen[bit] = true;
          claimedBy[bit] = tab.items[i];
        }
      }
    }
  }
}

TEST(ReaderDrawerModel, AutoPageTurnOffKeepsEveryExistingIntervalSelectable) {
  using namespace autoPageTurnInterval;
  EXPECT_EQ(slotFor(0), 0);
  EXPECT_EQ(secondsFor(0), 0);
  EXPECT_EQ(secondsFor(-1), 0);
  EXPECT_EQ(secondsFor(1), MIN_SECONDS);
  EXPECT_EQ(secondsFor(slotFor(MIN_SECONDS) - 1), 0);
  for (uint16_t seconds = MIN_SECONDS; seconds <= MAX_SECONDS; ++seconds) {
    EXPECT_GT(slotFor(seconds), 0);
    EXPECT_EQ(secondsFor(slotFor(seconds)), seconds);
  }
  EXPECT_EQ(secondsFor(LAST_SLOT), MAX_SECONDS);
  EXPECT_EQ(secondsFor(LAST_SLOT + 1), MAX_SECONDS);
}
