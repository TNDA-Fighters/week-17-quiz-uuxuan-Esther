// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "TndaGameFlowSubsystem.h"
#include "TndaGameFlowLoadingWidget.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Rendering/SlateRenderer.h"
#include "RenderingThread.h"
#include "Slate/DeferredCleanupSlateBrush.h"
#include "Slate/WidgetRenderer.h"
#include "UObject/StrongObjectPtr.h"
#include "UnrealClient.h"
#include "Widgets/Images/SImage.h"
#include "Animation/AnimMontage.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/Button.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/MessageDialog.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeLock.h"
#include "UI/SystemMessageBox.h"

#if WITH_EDITOR
#include "Editor.h"
#endif
#include "AudioMixerBlueprintLibrary.h"
#include "Components/AudioComponent.h"
#include "Containers/Ticker.h"
#include "DataTable/TndaCommandData.h"
#include "DataTable/TndaDataTableSettings.h"
#include "DataTable/TndaDataTableSubsystem.h"
#include "Engine/AssetManager.h"
#include "Engine/Engine.h"
#include "Engine/DataTable.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "Fighting/FightingCpuCharacter.h"
#include "Fighting/FightingFeedbackSettings.h"
#include "Fighting/FightingPlayerCharacter.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Paths.h"
#include "MoviePlayer.h"
#include "NiagaraSystem.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Styling/CoreStyle.h"
#include "TndaFighter.h"
#include "UObject/ConstructorHelpers.h"
#include "Widgets/Layout/SBorder.h"

// 非同步載入可容忍壞 import 而仍交付根物件；保存引擎原始診斷，不以 nullptr
// 猜測是否留空。
class FGameFlowLoadErrors final : public FOutputDevice {
public:
  FGameFlowLoadErrors() {
    // AddOutputDevice 會回放既有 backlog；註冊完成才受理新診斷，避免把舊 Editor
    // 錯誤當成本次首錯。
    if (GLog) {
      GLog->AddOutputDevice(this);
    }
    FScopeLock Lock(&Mutex);
    bCapturing = true;
  }
  ~FGameFlowLoadErrors() override {
    if (GLog) {
      GLog->RemoveOutputDevice(this);
    }
  }
  bool CanBeUsedOnAnyThread() const override { return true; }
  void Serialize(const TCHAR *Text, ELogVerbosity::Type Verbosity,
                 const FName &Category) override {
    FScopeLock Lock(&Mutex);
    if (!bCapturing) {
      return;
    }
    if (Verbosity > ELogVerbosity::Warning ||
        (Category != TEXT("LogLinker") && Category != TEXT("LogStreaming") &&
         Category != TEXT("LogUObjectGlobals"))) {
      return;
    }
    const FString Message(Text);
    if (Verbosity > ELogVerbosity::Error &&
        !Message.Contains(TEXT("Failed to")) &&
        !Message.Contains(TEXT("Unable to")) &&
        !Message.Contains(TEXT("Could not")) &&
        !Message.Contains(TEXT("Couldn't")) &&
        !Message.Contains(TEXT("VerifyImport")) &&
        !Message.Contains(TEXT("Missing"))) {
      return;
    }
    if (FirstError.IsEmpty()) {
      FirstError = Category.ToString() + TEXT(": ") + Message;
    }
  }
  FString GetFirstError() {
    FScopeLock Lock(&Mutex);
    return FirstError;
  }

private:
  FCriticalSection Mutex;
  bool bCapturing = false;
  FString FirstError;
};

namespace {
// 載入清單與型別驗證共用完整路徑，避免資產短名成為隱含的型別契約。
const FSoftObjectPath PlayerClassPath(TEXT(
    "/Game/Fighting/Blueprints/BP_FightingPlayerCharacter.BP_FightingPlayerCharacter_C"));
const FSoftObjectPath CpuClassPath(TEXT(
    "/Game/Fighting/Blueprints/BP_FightingCpuCharacter.BP_FightingCpuCharacter_C"));
const FSoftObjectPath FeedbackPath(TEXT(
    "/Game/Fighting/Settings/DA_FightingFeedback.DA_FightingFeedback"));
const FSoftObjectPath StageWorldPath(TEXT("/Game/Fighting/stage1.stage1"));

TAutoConsoleVariable<float>
    CVarTndaGameFlowLoadDelay(TEXT("tnda.GameFlow.LoadDelay"), 0.0f,
                              TEXT("Delay the loaded-table completion on the "
                                   "normal preparation path (seconds)."));
TAutoConsoleVariable<float>
    CVarTndaGameFlowAssetDelay(TEXT("tnda.GameFlow.AssetDelay"), 0.0f,
                               TEXT("Delay each real asset completion by index "
                                    "* seconds for progress verification."));
TAutoConsoleVariable<int32> CVarTndaGameFlowFailAsset(
    TEXT("tnda.GameFlow.FailAsset"), 0,
    TEXT("Inject at the real loading boundary: 1=stage, 2=player, 3=table, "
         "4=montage, 5=effect, 6=sound, 7=BGM, 8=stage startup before reveal, "
         "9=stage startup after reveal. Required failures are one-shot."));

bool ConsumeRequiredFault(int32 Mode) {
  if (CVarTndaGameFlowFailAsset.GetValueOnGameThread() != Mode) {
    return false;
  }
  // ExecCmds 以 Console 優先級設定；一次性故障須用同級清除，否則重試仍會失敗。
  CVarTndaGameFlowFailAsset.AsVariable()->Set(0, ECVF_SetByConsole);
  return true;
}

} // namespace

UTndaGameFlowSubsystem::UTndaGameFlowSubsystem() {
  static ConstructorHelpers::FObjectFinder<USoundBase> MainMusic(
      TEXT("/Game/Fighting/Audio/bgm_main.bgm_main"));
  EntryMusicAsset = MainMusic.Object;
  // UI 屬於入口資源；硬類別引用同時供 Cook 收錄，不加入戰鬥非同步批次。
  static ConstructorHelpers::FClassFinder<UUserWidget> LoadingUI(
      TEXT("/Game/UI/WBP_GameFlowLoading"));
  LoadingWidgetClass = LoadingUI.Class;
  StageMusicAsset = FSoftObjectPath(TEXT("/Game/Fighting/Audio/bgm_stage1.bgm_stage1"));
  // 致命版面與確認文字由獨立 WBP 保存；軟引用保留用到才載入與原生備援。
  FailureMessageClass = FSoftClassPath(
      TEXT("/Game/UI/WBP_FatalMessageBox.WBP_FatalMessageBox_C"));
  static ConstructorHelpers::FObjectFinder<USoundBase> ItemChange(
      TEXT("/Engine/EngineSounds/1kSineTonePing.1kSineTonePing"));
  MenuItemChangeAsset = ItemChange.Object;
}

void UTndaGameFlowSubsystem::Initialize(FSubsystemCollectionBase &Collection) {
  Super::Initialize(Collection);
  PreLoadMapHandle = FCoreUObjectDelegates::PreLoadMapWithContext.AddUObject(this, &ThisClass::HandlePreLoadMap);
  PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(
      this, &UTndaGameFlowSubsystem::HandlePostLoadMap);
}

void UTndaGameFlowSubsystem::Deinitialize() {
  FCoreUObjectDelegates::PreLoadMapWithContext.Remove(PreLoadMapHandle);
  FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadMapHandle);
  RemoveFailureMessage();
  RemoveLoadingOverlay();
  StopPrototypeAudioCapture();
  if (ReturnAudioCaptureHandle.IsValid()) {
    FTSTicker::GetCoreTicker().RemoveTicker(ReturnAudioCaptureHandle);
  }
  ReturnAudioCaptureHandle.Reset();
  if (bReturnAudioCaptureActive) {
    FinishReturnAudioCapture(0.0f);
  }
  StopMusic();
  ReleaseCombatResources();
  bLoadingPresentationActive = false;
  bMatchRequestActive = false;
  RequestedMatch = FTndaMatchRequest();
  bStageTravelPending = false;
  bViewportHandoffStarted = false;
  Super::Deinitialize();
}

TSharedPtr<SWidget>
UTndaGameFlowSubsystem::MakeLoadingWidget(const FText &StageText,
                                          bool bInteractive) {
  check(IsInGameThread());
  UClass *Class = LoadingWidgetClass.Get();
  if (!Class || !Class->IsChildOf(UTndaGameFlowLoadingWidget::StaticClass())) {
    return nullptr;
  }
  // Outer 用 GameInstance，避免 viewport 的即時 UI 在跨圖時保住舊 World。
  TStrongObjectPtr<UTndaGameFlowLoadingWidget> Object(
      CreateWidget<UTndaGameFlowLoadingWidget>(GetGameInstance(), Class));
  if (!Object.IsValid() ||
      !Object->InitializePresentation(this, StageText, bInteractive)) {
    return nullptr;
  }
  const TSharedRef<SWidget> Source = Object->TakeWidget();
  if (bInteractive) {
    return Source;
  }
  UGameViewportClient *GameViewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
  const FIntPoint Size = GameViewport && GameViewport->Viewport
                            ? GameViewport->Viewport->GetSizeXY() : FIntPoint::ZeroValue;
  if (Size.X <= 0 || Size.Y <= 0 || !FSlateApplication::IsInitialized()) {
    return nullptr;
  }
  TStrongObjectPtr<UTextureRenderTarget2D> Target(
      FWidgetRenderer::CreateTargetFor(FVector2D(Size), TF_Bilinear, true));
  if (!Target.IsValid() || !Target->GameThread_GetRenderTargetResource()) {
    return nullptr;
  }
  FWidgetRenderer *Renderer = new FWidgetRenderer(true);
  // 與 fullscreen UMG 同一 DPI 比例；快照像素尺寸固定為切圖前的實際 viewport。
  Renderer->DrawWidget(Target.Get(), Source,
                       UWidgetLayoutLibrary::GetViewportScale(GameViewport),
                       FVector2D(Size), 0.0f, false);
  // 先提交繪製與 brush resource，再讓 MoviePlayer 載入執行緒只採樣不可變貼圖。
  FlushRenderingCommands();
  const TSharedRef<FDeferredCleanupSlateBrush> Brush =
      FDeferredCleanupSlateBrush::CreateBrush(Target.Get());
  const FSlateResourceHandle Handle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*Brush->GetSlateBrush());
  FlushRenderingCommands();
  // Renderer 同樣走引擎延後清理；失敗分支也不遺漏已送出的渲染資源。
  BeginCleanup(Renderer);
  if (!Handle.IsValid()) {
    return nullptr;
  }
  // Attribute 只保留引擎 brush，不捕捉來源 WBP／流程／World。最後 Slate 持有者
  // 釋放後，由 brush 的 FGCObject 與 deferred cleanup 管理貼圖生命週期。
  return SNew(SImage).Image_Lambda([Brush] { return Brush->GetSlateBrush(); });
}

bool UTndaGameFlowSubsystem::StartLoadingPresentation(UWorld *World) {
  if (bLoadingPresentationActive) {
    return true;
  }
  if (!IsValid(World) || !World->IsGameWorld()) {
    return false;
  }
  UGameViewportClient *GameViewport = World->GetGameViewport();
  if (!GameViewport) {
    return false;
  }
  TSharedPtr<SWidget> Widget =
      MakeLoadingWidget(FText::FromString(TEXT("載入對戰")), true);
  if (!Widget.IsValid()) {
    if (!bFailurePresented) {
      ShowPreparationFailure(World, TEXT("載入 UI 無法建立：/Game/UI/WBP_GameFlowLoading；請確認原生父類別及 StageText、Progress、ProgressText、Cancel 控件。"));
      return false;
    }
    // 唯一 WBP 損壞時仍遮住場景供共用錯誤框確認；備援只有黑底，沒有第二套版面。
    Widget = SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
                         .BorderBackgroundColor(FLinearColor::Black).Padding(0);
  }
  bLoadingPresentationActive = true;
  bViewportHandoffStarted = false;
  PreparedWorldDraws = 0;
  Viewport = GameViewport;
  ViewportOverlay = Widget;
  GameViewport->AddViewportWidgetContent(ViewportOverlay.ToSharedRef(), 1000);
  ViewportDrawnHandle = GameViewport->OnDrawn().AddUObject(
      this, &UTndaGameFlowSubsystem::HandleViewportDrawn);

  // 錄下跨圖前後的混音，檢查場地曲是否在揭幕前後連續。
  StopPrototypeAudioCapture();
  if (FParse::Param(FCommandLine::Get(), TEXT("TndaCaptureLoadingAudio"))) {
    UAudioMixerBlueprintLibrary::StartRecordingOutput(this, 6.0f);
    bPrototypeAudioCaptureActive = true;
  }
  return true;
}

bool UTndaGameFlowSubsystem::SetupMoviePlayer() {
  // MoviePlayer 名稱像在播影片，這裡不用 MoviePaths、也不需要任何 mp4。
  // OpenLevel 會拆掉舊 World，GameThread 暫停時即時 UMG 無法更新或繪製，
  // 中間會露出黑畫面或半套新關卡。MoviePlayer 活在 World 外，切圖期間仍能
  // 畫同一份 WBP 的 GPU 快照。穩定待在某個 World 時改由 viewport overlay 接手
  // （StartLoadingPresentation）；本函式只在真實 OpenLevel 前安裝跨圖遮罩。
  // entry→loading 抵達後必須 StopMovie，否則 bWaitForManualStop 會卡住 World
  // Tick，非同步準備與取消鈕都動不了。loading→stage1 則維持到對戰就緒、
  // BeginViewportHandoff 才停片，揭幕閘門仍由 overlay 與兩次 viewport draw
  // 負責。
  if (IsMoviePlayerEnabled()) {
    FLoadingScreenAttributes LoadingScreen;
    // 地圖載入完成 ≠ 對戰就緒；禁止引擎在 PostLoadMap 自動關遮罩。
    LoadingScreen.bAutoCompleteWhenLoadingCompletes = false;
    // 必須由本流程 StopMovie；否則切圖一結束就揭幕。
    LoadingScreen.bWaitForManualStop = true;
    // 遮罩期間仍要 Tick，音樂交叉淡化與非同步載入才能繼續。
    LoadingScreen.bAllowEngineTick = true;
    LoadingScreen.WidgetLoadingScreen =
        MakeLoadingWidget(FText::FromString(TEXT("進入對戰")));
    if (!LoadingScreen.WidgetLoadingScreen.IsValid()) {
      ShowPreparationFailure(GetWorld(), TEXT("載入 UI GPU 快照無法建立：/Game/UI/WBP_GameFlowLoading；已中止切圖。"));
      return false;
    }
    GetMoviePlayer()->SetupLoadingScreen(LoadingScreen);
  }
  return true;
}

void UTndaGameFlowSubsystem::TransitionMusic(USoundBase *Sound, float Volume,
                                             float FadeSeconds, FName Role,
                                             bool bRestartSame) {
  if (!IsValid(Sound)) {
    return;
  }
  if (!bRestartSame && CurrentMusicSound == Sound && IsValid(CurrentMusic) &&
      CurrentMusic->IsPlaying()) {
    return;
  }
  UAudioComponent *Next = UGameplayStatics::CreateSound2D(
      this, Sound, 1.0f, 1.0f, 0.0f, nullptr, true, true);
  if (!IsValid(Next)) {
    return;
  }
  Next->SetUISound(true);
  Next->OnAudioFinishedNative.AddUObject(this, &ThisClass::HandleMusicFinished);
  if (IsValid(OutgoingMusic)) {
    OutgoingMusic->Stop();
  }
  OutgoingMusic = CurrentMusic;
  const float Seconds = FMath::Max(0.01f, FadeSeconds);
  if (IsValid(OutgoingMusic)) {
    OutgoingMusic->FadeOut(Seconds, 0.0f);
  }
  CurrentMusic = Next;
  CurrentMusicSound = Sound;
  CurrentMusicRole = Role;
  Next->FadeIn(Seconds, FMath::Max(0.0f, Volume));
  UE_LOG(LogTndaFighter, Log,
         TEXT("Game flow music: role=%s sound=%s fade_real_seconds=%.3f"),
         *Role.ToString(), *GetNameSafe(Sound), Seconds);
}

void UTndaGameFlowSubsystem::FadeOutMusic(float FadeSeconds) {
  if (IsValid(OutgoingMusic)) {
    OutgoingMusic->Stop();
  }
  OutgoingMusic = CurrentMusic;
  CurrentMusic = nullptr;
  CurrentMusicSound = nullptr;
  CurrentMusicRole = NAME_None;
  if (IsValid(OutgoingMusic)) {
    OutgoingMusic->FadeOut(FMath::Max(0.01f, FadeSeconds), 0.0f);
    UE_LOG(LogTndaFighter, Log,
           TEXT("Game flow music: fade out real_seconds=%.3f"), FadeSeconds);
  }
}

void UTndaGameFlowSubsystem::StopMusic() {
  if (IsValid(CurrentMusic)) {
    CurrentMusic->Stop();
  }
  if (IsValid(OutgoingMusic)) {
    OutgoingMusic->Stop();
  }
  CurrentMusic = nullptr;
  OutgoingMusic = nullptr;
  CurrentMusicSound = nullptr;
  CurrentMusicRole = NAME_None;
}

void UTndaGameFlowSubsystem::HandleMusicFinished(UAudioComponent *Audio) {
  if (OutgoingMusic == Audio) {
    OutgoingMusic = nullptr;
  }
  if (CurrentMusic == Audio) {
    CurrentMusic = nullptr;
    CurrentMusicSound = nullptr;
    CurrentMusicRole = NAME_None;
  }
}

void UTndaGameFlowSubsystem::PlayEntryMusic(bool bRestart) {
  if (IsValid(EntryMusicAsset)) {
    TransitionMusic(EntryMusicAsset, 1.0f, 1.0f, TEXT("Main"), bRestart);
  } else {
    UE_LOG(LogTndaFighter, Warning,
           TEXT("Game flow music: optional main BGM unavailable"));
  }
}

void UTndaGameFlowSubsystem::StartStageMusic() {
  USoundBase* Stage = StageMusicAsset.Get();
  if (!IsValid(Stage)) {
    FailPreparationAsset(StageMusicAsset.ToSoftObjectPath(), TEXT("固定場地 BGM 尚未成功載入"));
    return;
  }
  TransitionMusic(Stage, 1.0f, 1.0f, TEXT("Stage"));
}

UAudioComponent *UTndaGameFlowSubsystem::PlayMenuItemChange() {
  if (!MenuItemChangeAsset) {
    return nullptr;
  }
  if (UAudioComponent *Audio = UGameplayStatics::CreateSound2D(
          this, MenuItemChangeAsset, 1.0f, 1.0f, 0.0f, nullptr, false, true)) {
    Audio->SetUISound(true);
    Audio->Play();
    return Audio;
  }
  return nullptr;
}

float UTndaGameFlowSubsystem::PlayMenuClick() {
  // 入口只讀這個短音，不為選單載入整份戰鬥表現設定。
  USoundBase *Click = LoadObject<USoundBase>(
      nullptr, TEXT("/Game/Fighting/Audio/uisfx_click.uisfx_click"));
  if (!Click) {
    UE_LOG(LogTndaFighter, Warning,
           TEXT("Game flow: optional menu click unavailable"));
    return 0.0f;
  }
  if (UAudioComponent *Audio = UGameplayStatics::CreateSound2D(
          this, Click, 1.0f, 1.0f, 0.0f, nullptr, true, true)) {
    Audio->SetUISound(true);
    Audio->Play();
    UE_LOG(LogTndaFighter, Log, TEXT("Game flow UI click: played"));
    return Click->GetDuration();
  }
  return 0.0f;
}

bool UTndaGameFlowSubsystem::HasActiveStageMusic() const {
  return CurrentMusicRole == TEXT("Stage") && IsValid(CurrentMusic) &&
         CurrentMusic->IsPlaying();
}

bool UTndaGameFlowSubsystem::BeginMatchFromEntry(
    UWorld *EntryWorld, const FTndaMatchRequest &Request) {
  if (bMatchRequestActive || bStageTravelPending || bFailurePresented ||
      PreparationState != ETndaCombatPreparationState::Idle ||
      !StartLoadingPresentation(EntryWorld)) {
    return false;
  }
  bMatchRequestActive = true;
  // 請求成立才記下對戰模式；新請求一定覆寫舊值。
  RequestedMatch = Request;
  PlayMenuClick();
  if (!SetupMoviePlayer()) {
    return false;
  }
  UE_LOG(LogTndaFighter, Log,
         TEXT("Game flow: entry -> loading request=%d versus=%d challenge=%s"),
         PreparationSerial + 1, RequestedMatch.bVersus ? 1 : 0,
         LexToString(RequestedMatch.Challenge));
  UGameplayStatics::OpenLevel(EntryWorld, TEXT("loading"));
  return true;
}

void UTndaGameFlowSubsystem::BeginLoadingPreparation(UWorld *LoadingWorld) {
  // 設計意圖：只有 entry 發起的正式請求、且確實身在 loading World
  // 時才開始準備； 直接開 stage1 或過期回呼（舊 World
  // 的延遲呼叫）一律靜默忽略， 避免在錯誤的 World 啟動非同步資源載入。
  if (!bMatchRequestActive || !IsValid(LoadingWorld) ||
      !LoadingWorld->GetMapName().EndsWith(TEXT("loading"))) {
    return;
  }
  // MoviePlayer 的跨 World 等待會阻塞 World Tick；loading World 已有同相位
  // viewport 遮罩，先把控制權交還。
  // 設計意圖：遮罩由 viewport overlay 接手而非 MoviePlayer，視覺上無縫銜接，
  // 同時讓 World Tick 恢復，後續非同步準備與 loading UI 才能推進。
  if (IsMoviePlayerEnabled() && GetMoviePlayer()->IsMovieCurrentlyPlaying()) {
    GetMoviePlayer()->StopMovie();
  }
  // 記錄 loading World，供取消（CanCancelLoading／CancelLoadingFromUI）
  // 與完成後的轉場辨識目前所處的 World。
  ActiveLoadingWorld = LoadingWorld;
  // 啟動必要資源非同步準備；固定舞台曲成功交付後才播放，避免同步預載繞過進度。
  // 準備結果由 PreparationState 表達，轉場時機交由 loading GameMode 判斷。
  StartCombatPreparation();
  if (APlayerController *Controller =
          LoadingWorld->GetFirstPlayerController()) {
    // 設計意圖：loading 期間只允許操作 loading UI（例如取消），
    // 因此切成 UI-only 輸入並顯示滑鼠，不讓輸入漏到遊戲層；
    // 不鎖定滑鼠，避免玩家無法移出視窗。
    Controller->bShowMouseCursor = true;
    FInputModeUIOnly InputMode;
    InputMode.SetWidgetToFocus(ViewportOverlay)
        .SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    Controller->SetInputMode(InputMode);
    // 鍵盤焦點需明確指定給 overlay；World 切換後 Slate 不保證沿用先前焦點，
    // 否則鍵盤操作（如取消）收不到輸入。
    if (ViewportOverlay.IsValid()) {
      FSlateApplication::Get().SetKeyboardFocus(ViewportOverlay,
                                                EFocusCause::SetDirectly);
    }
  }
}

bool UTndaGameFlowSubsystem::CanCancelLoading() const {
  return bMatchRequestActive && !bStageTravelPending &&
         ActiveLoadingWorld.IsValid() &&
         (PreparationState == ETndaCombatPreparationState::LoadingTables ||
          PreparationState == ETndaCombatPreparationState::LoadingMontages ||
          PreparationState == ETndaCombatPreparationState::Ready);
}

bool UTndaGameFlowSubsystem::CancelLoadingFromUI() {
  if (!CanCancelLoading()) {
    UE_LOG(LogTndaFighter, Log,
           TEXT("Game flow: cancel ignored after travel or outside loading"));
    return false;
  }
  UWorld *LoadingWorld = ActiveLoadingWorld.Get();
  UE_LOG(LogTndaFighter, Log, TEXT("Game flow: cancel accepted request=%d"),
         PreparationSerial);
  PlayMenuClick();
  AbortPreparation(LoadingWorld, true);
  return true;
}

void UTndaGameFlowSubsystem::ShowPreparationFailure(UWorld *World,
                                                    const FString &Reason) {
  if (bFailurePresented || !IsValid(World)) {
    return;
  }
  PreparationFailureReason =
      Reason.IsEmpty() ? TEXT("對戰資源或初始化失敗") : Reason;
  UE_LOG(LogTndaFighter, Error,
         TEXT("Game flow: showing failure request=%d reason=%s"),
         PreparationSerial, *PreparationFailureReason);
  bFailurePresented = true;
  bMatchRequestActive = false;
  RequestedMatch = FTndaMatchRequest();
  bStageTravelPending = false;
  ActiveLoadingWorld.Reset();
  ReleaseCombatResources();
  PreparationState = ETndaCombatPreparationState::Failed;
  if (IsMoviePlayerEnabled() && GetMoviePlayer()->IsMovieCurrentlyPlaying()) {
    GetMoviePlayer()->StopMovie();
  }
  // 揭幕後的初始化錯誤也須重新遮住場景；模態置於其上，不能讓取消鍵返回。
  if (!ViewportOverlay.IsValid()) {
    bLoadingPresentationActive = false;
    StartLoadingPresentation(World);
  }
  PresentFailureMessage();
}

void UTndaGameFlowSubsystem::PresentFailureMessage() {
  if (!bFailurePresented || bFailureMessagePending || FailureMessage ||
      bFailureQuitRequested) {
    return;
  }
  bFailureMessagePending = true;
  const int32 Serial = PreparationSerial;
  const FSoftObjectPath ClassPath = FailureMessageClass.ToSoftObjectPath();
  TSharedPtr<FGameFlowLoadErrors> MessageErrors =
      MakeShared<FGameFlowLoadErrors>();
  FailureMessageLoadHandle =
      UAssetManager::GetStreamableManager().RequestAsyncLoad(
          ClassPath,
          FStreamableDelegate::CreateWeakLambda(
              this, [this, Serial, MessageErrors]() mutable {
                if (Serial != PreparationSerial || !bFailurePresented) {
                  return;
                }
                bFailureMessagePending = false;
                UWorld *World = GetWorld();
                APlayerController *Controller =
                    World ? World->GetFirstPlayerController() : nullptr;
                UClass *MessageClass = FailureMessageClass.Get();
                FString DependencyReason = MessageErrors->GetFirstError();
                if (DependencyReason.IsEmpty() && Controller &&
                    IsValid(MessageClass) &&
                    MessageClass->IsChildOf(USystemMessageBox::StaticClass()) &&
                    (!FailureMessageLoadHandle.IsValid() ||
                     !FailureMessageLoadHandle->HasError()) &&
                    ValidateAssetDependencies(
                        FailureMessageClass.ToSoftObjectPath(),
                        DependencyReason)) {
                  FailureMessage =
                      CreateWidget<USystemMessageBox>(Controller, MessageClass);
                }
                if (DependencyReason.IsEmpty()) {
                  DependencyReason = MessageErrors->GetFirstError();
                }
                MessageErrors.Reset();
                // 三個 BindWidget 由 WBP 編譯驗證；此處只確認操作焦點，不再依賴 Canvas 版面。
                if (DependencyReason.IsEmpty() && FailureMessage &&
                    FailureMessage->GetConfirmButton()) {
                  FailureMessage->SetMessage(
                      FText::FromString(TEXT("載入失敗")),
                      FText::FromString(PreparationFailureReason +
                                        TEXT("\n\n確認後將結束遊戲。")));
                  FailureMessage->OnConfirmed.AddUniqueDynamic(
                      this, &ThisClass::HandleFailureConfirmed);
                  FailureMessage->AddToViewport(1001);
                  if (FailureMessage->IsInViewport()) {
                    if (ULocalPlayer *Player = Controller->GetLocalPlayer()) {
                      FailureLayerStack = Player->GetSubsystem<UTndaUILayerStack>();
                      if (FailureLayerStack.IsValid()) {
                        FailureLayer = FailureLayerStack->ClearThenPush(
                            {FailureMessage->GetConfirmButton(), FailureMessage.Get(),
                             true, TEXT("GameFlowFailure"), true});
                      }
                    }
                    if (FailureLayer.IsActive()) {
                      UE_LOG(LogTndaFighter, Log,
                             TEXT("Game flow: failure message shown"));
                      return;
                    }
                  }
                }
                // WBP
                // 本身不可用時不依賴另一份遊戲資產，亦不在載入回呼內遞迴開框。
                const FString FallbackReason = FString::Printf(
                    TEXT(
                        "%s\n\n錯誤訊息框無法建立：%s\n%s\n確認後將結束遊戲。"),
                    *PreparationFailureReason, *FailureMessageClass.ToString(),
                    *DependencyReason);
                UE_LOG(LogTndaFighter, Error,
                       TEXT("Game flow: native failure fallback: %s"),
                       *FallbackReason);
                FMessageDialog::Open(EAppMsgType::Ok,
                                     FText::FromString(FallbackReason));
                QuitAfterFailure();
              }));
  if (!FailureMessageLoadHandle.IsValid()) {
    bFailureMessagePending = false;
    FMessageDialog::Open(
        EAppMsgType::Ok,
        FText::FromString(
            PreparationFailureReason +
            TEXT("\n錯誤訊息框載入請求無法建立。確認後將結束遊戲。")));
    QuitAfterFailure();
  }
}

void UTndaGameFlowSubsystem::HandleFailureConfirmed(USystemMessageBox *Source) {
  if (!FailureLayer.IsActive()) {
    return;
  }
  QuitAfterFailure();
}

void UTndaGameFlowSubsystem::QuitAfterFailure() {
  if (!bFailurePresented || bFailureQuitRequested) {
    return;
  }
  bFailureQuitRequested = true;
  UWorld *World = GetWorld();
  UE_LOG(LogTndaFighter, Log,
         TEXT("Game flow: failure acknowledged; quitting game"));
  RemoveFailureMessage();
  ReleaseCombatResources();
  PreparationState = ETndaCombatPreparationState::Failed;
  StopMusic();
  RemoveLoadingOverlay();
#if WITH_EDITOR
  if (World && World->WorldType == EWorldType::PIE && GEditor) {
    GEditor->RequestEndPlayMap();
    return;
  }
#endif
  UKismetSystemLibrary::QuitGame(
      this, World ? World->GetFirstPlayerController() : nullptr,
      EQuitPreference::Quit, false);
}

void UTndaGameFlowSubsystem::RemoveFailureMessage() {
  if (FailureLayerStack.IsValid() && FailureLayer.IsValid()) {
    FailureLayerStack->Pop(FailureLayer);
  }
  FailureLayer = {};
  FailureLayerStack.Reset();
  if (FailureMessage) {
    FailureMessage->OnConfirmed.RemoveDynamic(
        this, &ThisClass::HandleFailureConfirmed);
    FailureMessage->RemoveFromParent();
    FailureMessage = nullptr;
  }
  if (FailureMessageLoadHandle.IsValid()) {
    FailureMessageLoadHandle->CancelHandle();
  }
  FailureMessageLoadHandle.Reset();
  bFailureMessagePending = false;
}

bool UTndaGameFlowSubsystem::ShouldInjectStageStartupFailure(
    bool bAfterReveal) {
  return ConsumeRequiredFault(bAfterReveal ? 9 : 8);
}

bool UTndaGameFlowSubsystem::StartPreparedStageTravel(UWorld *LoadingWorld) {
  if (!bMatchRequestActive || bStageTravelPending ||
      PreparationState != ETndaCombatPreparationState::Ready ||
      !IsValid(LoadingWorld) ||
      !LoadingWorld->GetMapName().EndsWith(TEXT("loading"))) {
    return false;
  }
  if (!bLoadingPhasesComplete) {
    return false;
  }
  const FString LoadError =
      LoadErrors.IsValid() ? LoadErrors->GetFirstError() : FString();
  if (!LoadError.IsEmpty()) {
    FailCombatPreparation(*LoadError);
    return false;
  }
  bStageTravelPending = true;
  ActiveLoadingWorld.Reset();
  if (!SetupMoviePlayer()) {
    return false;
  }
  UE_LOG(LogTndaFighter, Log,
         TEXT("Game flow: prepared loading -> stage1 request=%d"),
         PreparationSerial);
  UGameplayStatics::OpenLevel(LoadingWorld, TEXT("stage1"));
  return true;
}

void UTndaGameFlowSubsystem::BeginDirectStagePreparation(UWorld *StageWorld) {
  if (bStageTravelPending ||
      PreparationState != ETndaCombatPreparationState::Idle) {
    return;
  }
  // Headless PIE 沒有
  // viewport，資料仍須準備；有畫面時才等待遮罩的兩次實際繪製。
  bStageTravelPending = StartLoadingPresentation(StageWorld);
  if (bFailurePresented) {
    return;
  }
  StartCombatPreparation();
  UE_LOG(LogTndaFighter, Log,
         TEXT("Game flow: direct stage1 preparation request=%d"),
         PreparationSerial);
}

float UTndaGameFlowSubsystem::GetLoadingPhaseProgress() const {
  if (PreparationState == ETndaCombatPreparationState::Ready) {
    return 1.0f;
  }
  return LoadingPhasePaths.IsEmpty()
             ? 0.0f
             : static_cast<float>(CompletedLoadingAssets.Num()) /
                   LoadingPhasePaths.Num();
}

FText UTndaGameFlowSubsystem::GetLoadingProgressText() const {
  const int32 Total = LoadingPhasePaths.Num();
  const int32 CompletedCount = CompletedLoadingAssets.Num();
  // 整數除法避免 2/3 的浮點誤差把畫面百分比顯示成 67%；條本身保留精確比例。
  const int32 Percent = Total > 0 ? CompletedCount * 100 / Total : 0;
  FString Text = FString::Printf(TEXT("已載入 %d／%d（%d%%）"),
                                 CompletedCount, Total, Percent);
  if (!LastLoadedAssetName.IsEmpty()) {
    Text += TEXT("：") + LastLoadedAssetName;
  }
  return FText::FromString(Text);
}

void UTndaGameFlowSubsystem::BeginLoadingPhase(
    ETndaCombatPreparationState State) {
  PreparationState = State;
  LoadingPhaseFullAt = 0.0;
  // Ready 是完成提示，保留最後一批計數與名稱，不創造第三批假資源。
  if (State != ETndaCombatPreparationState::Ready) {
    LoadingPhasePaths.Reset();
    PhaseLoadHandles.Reset();
    CompletedLoadingAssets.Reset();
    LastLoadedAssetName.Reset();
  }
  if (bMatchRequestActive) {
    UE_LOG(LogTndaFighter, Log,
           TEXT("Game flow: loading phase started request=%d phase=%d"),
           PreparationSerial, static_cast<int32>(State));
  }
}

bool UTndaGameFlowSubsystem::ValidateAssetDependencies(
    const FSoftObjectPath &Path, FString &Reason) {
  IAssetRegistry &Registry =
      FModuleManager::LoadModuleChecked<FAssetRegistryModule>(
          TEXT("AssetRegistry"))
          .Get();
  TArray<FName> Pending{FName(*Path.GetLongPackageName())};
  TSet<FName> Visited;
  while (!Pending.IsEmpty()) {
    const FName Package = Pending.Pop(EAllowShrinking::No);
    if (Visited.Contains(Package)) {
      continue;
    }
    Visited.Add(Package);
    const FString Name = Package.ToString();
    // Script 依賴來自原生模組，不是可由 DoesPackageExist 查磁碟的資產。
    if (Name.StartsWith(TEXT("/Script/"))) {
      continue;
    }
    if (!FPackageName::DoesPackageExist(Name)) {
      Reason = FString::Printf(
          TEXT("已設定的資源 package 無法載入：%s\n引用來源：%s"), *Name,
          *Path.ToString());
      return false;
    }
    TArray<FName> Dependencies;
    if (!Registry.GetDependencies(
            Package, Dependencies,
            UE::AssetRegistry::EDependencyCategory::Package,
            UE::AssetRegistry::EDependencyQuery::Hard |
                UE::AssetRegistry::EDependencyQuery::Game)) {
      Reason = FString::Printf(TEXT("無法取得已設定硬相依來源：%s；請確認 "
                                    "AssetRegistry 掃描及 Cook 相依資料。"),
                               *Name);
      return false;
    }
    Pending.Append(Dependencies);
  }
  return true;
}

void UTndaGameFlowSubsystem::LoadPreparationAssets(
    const TArray<FSoftObjectPath> &Paths, TFunction<void()> OnCompleted) {
  for (const FSoftObjectPath &Path : Paths) {
    LoadingPhasePaths.AddUnique(Path);
  }
  LoadingAssetsCompleted = MoveTemp(OnCompleted);
  const int32 Serial = PreparationSerial;
  const ETndaCombatPreparationState State = PreparationState;
  UE_LOG(LogTndaFighter, Log,
         TEXT("Game flow: loading assets started request=%d phase=%d total=%d"),
         Serial, static_cast<int32>(State), LoadingPhasePaths.Num());
  for (int32 Index = 0; Index < LoadingPhasePaths.Num(); ++Index) {
    const FSoftObjectPath &Path = LoadingPhasePaths[Index];
    // 先保留全部 Handle
    // 再同時啟動，避免快取／同步錯誤回呼造成索引未建立或序列化載入。
    TSharedPtr<FStreamableHandle> Handle =
        UAssetManager::GetStreamableManager().RequestAsyncLoad(
            Path,
            FStreamableDelegate::CreateUObject(
                this, &ThisClass::HandlePreparationAssetLoaded, Serial, State,
                Index, false),
            FStreamableManager::DefaultAsyncLoadPriority, false, true);
    if (!Handle.IsValid()) {
      FailPreparationAsset(Path, TEXT("非同步載入請求無法建立"));
      return;
    }
    PhaseLoadHandles.Add(Handle);
    PreparationLoadHandles.Add(Handle);
  }
  const auto Handles = PhaseLoadHandles;
  for (const auto &Handle : Handles) {
    if (Serial != PreparationSerial) {
      return;
    }
    Handle->StartStalledHandle();
  }
}

void UTndaGameFlowSubsystem::HandlePreparationAssetLoaded(
    int32 Serial, ETndaCombatPreparationState State, int32 Index,
    bool bDelayElapsed) {
  if (Serial != PreparationSerial || State != PreparationState ||
      !LoadingPhasePaths.IsValidIndex(Index) ||
      CompletedLoadingAssets.Contains(Index)) {
    return;
  }
  const FSoftObjectPath Path = LoadingPhasePaths[Index];
  const auto Handle = PhaseLoadHandles[Index];
  FString Reason =
      LoadErrors.IsValid() ? LoadErrors->GetFirstError() : FString();
  if (!Reason.IsEmpty()) {
    FailCombatPreparation(*Reason);
    return;
  }
  if (Handle->HasError() || !IsValid(Path.ResolveObject())) {
    Reason = Handle->HasError()
                 ? Handle->GetError()->CreateErrorMessage().ToString()
                 : TEXT("資源不存在或無法載入");
    FailPreparationAsset(Path, Reason);
    return;
  }
  if (!ValidateAssetDependencies(Path, Reason)) {
    FailPreparationAsset(Path, Reason);
    return;
  }
  UObject *Asset = Path.ResolveObject();
  if (!IsPreparationAssetTypeValid(Path, Asset, State)) {
    FailPreparationAsset(Path, TEXT("資產型別或資料表 RowStruct 不符"));
    return;
  }
  const int32 Fault = CVarTndaGameFlowFailAsset.GetValueOnGameThread();
  const FString Name = Path.GetAssetName();
  const bool bInjected =
      State == ETndaCombatPreparationState::LoadingMontages
          ? ConsumeRequiredFault(4)
          : (Name == TEXT("stage1") && ConsumeRequiredFault(1)) ||
                (Name == TEXT("BP_FightingPlayerCharacter_C") &&
                 ConsumeRequiredFault(2)) ||
                (Name.StartsWith(TEXT("DT_")) && ConsumeRequiredFault(3)) ||
                (Name == TEXT("DA_FightingFeedback") && Fault >= 5 &&
                 Fault <= 7);
  if (bInjected) {
    FSoftObjectPath FailedPath = Path;
    if (const UFightingFeedbackSettings *Feedback =
            Cast<UFightingFeedbackSettings>(Asset)) {
      const UObject *Failed =
          Fault == 5   ? static_cast<const UObject *>(Feedback->HitEffect.Get())
          : Fault == 6 ? static_cast<const UObject *>(Feedback->HurtSound.Get())
                       : static_cast<const UObject *>(Feedback->StageBgm.Get());
      if (IsValid(Failed)) {
        FailedPath = FSoftObjectPath(Failed);
      }
    }
    FailPreparationAsset(FailedPath,
                         FString::Printf(TEXT("受控故障：%s載入失敗"),
                                         Fault == 5   ? TEXT("已設定特效")
                                         : Fault == 6 ? TEXT("已設定音效")
                                         : Fault == 7 ? TEXT("已設定 BGM")
                                                      : TEXT("資源")));
    return;
  }
  // 延遲只控制完成事件交付；真實載入與相依檢查已完成，不偽造成功物件。
  const float Delay = CVarTndaGameFlowAssetDelay.GetValueOnGameThread();
  if (!bDelayElapsed && Delay > 0.0f) {
    DelayedAssetCompletionHandles.Add(FTSTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateWeakLambda(this,
                                          [this, Serial, State, Index](float) {
                                            HandlePreparationAssetLoaded(
                                                Serial, State, Index, true);
                                            return false;
                                          }),
        Delay * (Index + 1)));
    return;
  }
  if (Name == TEXT("bgm_stage1") && bMatchRequestActive) {
    StartStageMusic();
  }
  CompletedLoadingAssets.Add(Index);
  const int32 CompletedCount = CompletedLoadingAssets.Num();
  LastLoadedAssetName = Name;
  UE_LOG(LogTndaFighter, Log,
         TEXT("Game flow: asset loaded request=%d phase=%d completed=%d "
              "total=%d percent=%d path=%s result=success"),
         Serial, static_cast<int32>(State), CompletedCount,
         LoadingPhasePaths.Num(),
         CompletedCount * 100 / LoadingPhasePaths.Num(), *Path.ToString());
  if (CompletedCount == LoadingPhasePaths.Num()) {
    TFunction<void()> Completed = MoveTemp(LoadingAssetsCompleted);
    Completed();
  }
}

bool UTndaGameFlowSubsystem::IsPreparationAssetTypeValid(
    const FSoftObjectPath &Path, UObject *Asset,
    ETndaCombatPreparationState State) const {
  // 呼叫端已確認載入成功及相依資源可用；這裡只回答「載入的物件能否用在
  // 這個位置」，不發起載入、不檢查表格內容，也不顯示錯誤或推進載入流程。
  // 呼叫時只會處於 LoadingTables 或 LoadingMontages；第一批雖名為 Tables，
  // 實際還包含場地、角色類別、BGM 與表現設定，所以必須依路徑區分用途。

  // 第二批的清單全部是招式及固定動作動畫，用途已由批次決定，不必再辨識路徑。
  if (State == ETndaCombatPreparationState::LoadingMontages) {
    return Cast<UAnimMontage>(Asset) != nullptr;
  }
  // 表格可以在 Project Settings 換成別的資產，不能用 DT_ 前綴或檔名猜用途。
  // 比對完整軟路徑，才能知道這個物件是否被登記為 Command、Damage，或兩者皆是。
  const auto &Tables = GetDefault<UTndaDataTableSettings>()->Tables;
  const bool bCommand =
      Path == Tables.FindRef(TEXT("Command")).ToSoftObjectPath();
  const bool bDamage =
      Path == Tables.FindRef(TEXT("Damage")).ToSoftObjectPath();
  // 先驗表格且成功後不立即 return：若誤把角色等固定資產的路徑登記成表格，
  // 同一個物件必須同時符合兩種用途，不能因先命中其中一種就放行。
  // Command 後續會把資料列解讀為 FTndaCommandRow，因此此時先確認 RowStruct；
  // Damage 的資料列規格及內容由後續 Reader 驗證。Command 真正讀取前仍會重驗，
  // 因為同次 PIE 的 Reimport 可能在載入完成後改變表格。
  if (bCommand || bDamage) {
    const UDataTable *Table = Cast<UDataTable>(Asset);
    if (!Table ||
        (bCommand && Table->GetRowStruct() != FTndaCommandRow::StaticStruct())) {
      return false;
    }
  }
  // 以下固定用途各有不同完整路徑，可以在命中後直接回傳；表格用途已在上方
  // 先檢查過。這些 Cast 只驗物件型別，不代表場地已建立或對戰已經就緒。
  if (Path == StageWorldPath) {
    return Cast<UWorld>(Asset) != nullptr;
  }
  // Blueprint 的 _C 路徑載入的是可供生成角色的 UClass，不是場上的角色實例；
  // 除了確認是類別，還要確認其父類別符合 PLAYER／CPU 各自需要的戰鬥能力。
  if (Path == PlayerClassPath) {
    const UClass *Class = Cast<UClass>(Asset);
    return Class && Class->IsChildOf(AFightingPlayerCharacter::StaticClass());
  }
  if (Path == CpuClassPath) {
    const UClass *Class = Cast<UClass>(Asset);
    return Class && Class->IsChildOf(AFightingCpuCharacter::StaticClass());
  }
  if (Path == StageMusicAsset.ToSoftObjectPath()) {
    return Cast<USoundBase>(Asset) != nullptr;
  }
  if (Path == FeedbackPath) {
    return Cast<UFightingFeedbackSettings>(Asset) != nullptr;
  }
  // 走到這裡代表沒有命中固定用途。只有已在上方通過檢查的登記表格能成功；
  // 未列入本次對戰需求的路徑一律拒絕，不能只因它碰巧是 DataTable 就接受。
  return bCommand || bDamage;
}

void UTndaGameFlowSubsystem::CompleteLoadingPhase(
    TFunction<void()> OnCompleted) {
  // 直接 stage1 的開發入口不需要選單流程的閱讀等待。
  if (!bMatchRequestActive) {
    OnCompleted();
    return;
  }
  LoadingPhaseFullAt = FPlatformTime::Seconds();
  const double HoldSeconds =
      PreparationState == ETndaCombatPreparationState::Ready ? 0.5 : 0.3;
  const int32 ExpectedSerial = PreparationSerial;
  LoadingPhaseCompletionHandle =
      FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(
          this, [this, ExpectedSerial, HoldSeconds,
                 OnCompleted = MoveTemp(OnCompleted),
                 bReportedFull = false](float) mutable {
            if (ExpectedSerial != PreparationSerial) {
              return false;
            }
            const double Now = FPlatformTime::Seconds();
            if (Now < LoadingPhaseFullAt) {
              return true;
            }
            if (!bReportedFull) {
              UE_LOG(LogTndaFighter, Log,
                     TEXT("Game flow: loading phase full request=%d phase=%d "
                          "progress=1.000"),
                     PreparationSerial, static_cast<int32>(PreparationState));
              bReportedFull = true;
              LoadingPhaseFullAt = Now;
            }
            if (Now - LoadingPhaseFullAt < HoldSeconds) {
              return true;
            }
            UE_LOG(LogTndaFighter, Log,
                   TEXT("Game flow: loading phase hold complete request=%d "
                        "phase=%d full_seconds=%.3f"),
                   PreparationSerial, static_cast<int32>(PreparationState),
                   Now - LoadingPhaseFullAt);
            LoadingPhaseCompletionHandle.Reset();
            OnCompleted();
            return false;
          }));
}

void UTndaGameFlowSubsystem::StartCombatPreparation() {
  if (PreparationState != ETndaCombatPreparationState::Idle) {
    return;
  }
  const auto &Tables = GetDefault<UTndaDataTableSettings>()->Tables;
  const TSoftObjectPtr<UDataTable> *Command = Tables.Find(TEXT("Command"));
  const TSoftObjectPtr<UDataTable> *Damage = Tables.Find(TEXT("Damage"));
  if (!Command || !Damage || Command->IsNull() || Damage->IsNull()) {
    FailCombatPreparation(TEXT("必要的 Command 或 Damage DataTable 未登記"));
    return;
  }
  const int32 Serial = ++PreparationSerial;
  FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"))
      .Get()
      .WaitForCompletion();
  if (!LoadErrors.IsValid()) { LoadErrors = MakeShared<FGameFlowLoadErrors>(); }
  LoadErrorTicker = FTSTicker::GetCoreTicker().AddTicker(
      FTickerDelegate::CreateWeakLambda(this, [this, Serial](float) {
        if (Serial != PreparationSerial || !LoadErrors.IsValid()) {
          return false;
        }
        const FString Error = LoadErrors->GetFirstError();
        if (!Error.IsEmpty()) {
          FailCombatPreparation(*Error);
          return false;
        }
        return true;
      }));
  BeginLoadingPhase(ETndaCombatPreparationState::LoadingTables);
  TArray<FSoftObjectPath> Paths{Command->ToSoftObjectPath(),
                                Damage->ToSoftObjectPath()};
  // 表現可合法留空，但已設定資源載入失敗與角色／場地一樣禁止進場。
  Paths.Add(PlayerClassPath);
  Paths.Add(CpuClassPath);
  Paths.Add(FeedbackPath);
  Paths.Add(StageMusicAsset.ToSoftObjectPath());
  // 主選單不硬參照場地；正式請求在 loading 同批預取 World package，真正建立仍由
  // OpenLevel 完成。
  if (bMatchRequestActive) {
    Paths.Add(StageWorldPath);
  }
  LoadPreparationAssets(
      Paths, [this, Serial] { HandleTableAssetsLoaded(Serial, false); });
}

void UTndaGameFlowSubsystem::HandleTableAssetsLoaded(int32 ExpectedSerial,
                                                     bool bDelayElapsed) {
  if (ExpectedSerial != PreparationSerial) {
    UE_LOG(
        LogTndaFighter, Log,
        TEXT("Game flow: stale table completion ignored request=%d current=%d"),
        ExpectedSerial, PreparationSerial);
    return;
  }
  if (PreparationState != ETndaCombatPreparationState::LoadingTables) {
    return;
  }
  const float Delay = CVarTndaGameFlowLoadDelay.GetValueOnGameThread();
  if (!bDelayElapsed && Delay > 0.0f) {
    UE_LOG(LogTndaFighter, Log,
           TEXT("Game flow: table completion delayed request=%d seconds=%.2f"),
           ExpectedSerial, Delay);
    DelayedTableCompletionHandle = FTSTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateWeakLambda(
            this,
            [this, ExpectedSerial](float) {
              DelayedTableCompletionHandle.Reset();
              HandleTableAssetsLoaded(ExpectedSerial, true);
              return false;
            }),
        Delay);
    return;
  }
  const auto &Tables = GetDefault<UTndaDataTableSettings>()->Tables;
  const UDataTable *Command = Tables.FindRef(TEXT("Command")).Get();
  const UDataTable *Damage = Tables.FindRef(TEXT("Damage")).Get();
  if (ConsumeRequiredFault(3)) {
    FailCombatPreparation(TEXT("受控故障：必要戰鬥資料表缺失"));
    return;
  }
  if (!IsValid(Command) || !IsValid(Damage) ||
      Command->GetRowStruct() != FTndaCommandRow::StaticStruct()) {
    FailCombatPreparation(TEXT("必要表格載入失敗或 Command RowStruct 不符"));
    return;
  }
  if (bMatchRequestActive &&
      !Cast<UWorld>(StageWorldPath.ResolveObject())) {
    FailCombatPreparation(TEXT("必要的 stage1 World 載入失敗"));
    return;
  }
  if (ConsumeRequiredFault(1)) {
    FailCombatPreparation(TEXT("受控故障：必要場地缺失"));
    return;
  }
  const UClass *PlayerClass = Cast<UClass>(PlayerClassPath.ResolveObject());
  const UClass *CpuClass = Cast<UClass>(CpuClassPath.ResolveObject());
  if (!PlayerClass ||
      !PlayerClass->IsChildOf(AFightingPlayerCharacter::StaticClass()) ||
      !CpuClass || !CpuClass->IsChildOf(AFightingCpuCharacter::StaticClass())) {
    FailCombatPreparation(TEXT("必要的 PLAYER 或 CPU 類別載入失敗"));
    return;
  }
  if (ConsumeRequiredFault(2)) {
    FailCombatPreparation(TEXT("受控故障：必要角色類別缺失"));
    return;
  }
  TSet<FSoftObjectPath> UniquePaths;
  for (const auto &Row : Command->GetRowMap()) {
    const FTndaCommandRow *CommandRow =
        reinterpret_cast<const FTndaCommandRow *>(Row.Value);
    if (!CommandRow ||
        !TndaCommandData::IsMontageShortName(CommandRow->Montage)) {
      FailCombatPreparation(TEXT("Command 表含無效的必要 Montage 名稱"));
      return;
    }
    UniquePaths.Add(FSoftObjectPath(
        FString::Printf(TEXT("/Game/Fighting/Anims/%s.%s"),
                        *CommandRow->Montage, *CommandRow->Montage)));
  }
  for (const TCHAR *Name : {TEXT("AM_Def"), TEXT("AM_Hitted"),
                            TEXT("AM_EndLost"), TEXT("AM_EndWin")}) {
    UniquePaths.Add(FSoftObjectPath(
        FString::Printf(TEXT("/Game/Fighting/Anims/%s.%s"), Name, Name)));
  }
  RequiredMontagePaths = UniquePaths.Array();
  CompleteLoadingPhase([this, ExpectedSerial] {
    BeginLoadingPhase(ETndaCombatPreparationState::LoadingMontages);
    LoadPreparationAssets(RequiredMontagePaths, [this, ExpectedSerial] {
      HandleMontageAssetsLoaded(ExpectedSerial);
    });
  });
}

void UTndaGameFlowSubsystem::HandleMontageAssetsLoaded(int32 ExpectedSerial) {
  if (ExpectedSerial != PreparationSerial) {
    UE_LOG(LogTndaFighter, Log,
           TEXT("Game flow: stale montage completion ignored request=%d "
                "current=%d"),
           ExpectedSerial, PreparationSerial);
    return;
  }
  if (PreparationState != ETndaCombatPreparationState::LoadingMontages) {
    return;
  }
  if (ConsumeRequiredFault(4)) {
    FailCombatPreparation(TEXT("受控故障：必要攻擊動畫缺失"));
    return;
  }
  for (const FSoftObjectPath &Path : RequiredMontagePaths) {
    if (!Cast<UAnimMontage>(Path.ResolveObject())) {
      FailCombatPreparation(TEXT("必要 Montage 缺失或資產型別不符"));
      return;
    }
  }
  UTndaDataTableSubsystem *Tables =
      GetGameInstance()->GetSubsystem<UTndaDataTableSubsystem>();
  if (!Tables || !Tables->FindPreparedTable(TEXT("Damage")) ||
      !Tables->FindPreparedTable(TEXT("Command"))) {
    FailCombatPreparation(TEXT("必要表格驗證或招式快取準備失敗"));
    return;
  }
  CompleteLoadingPhase([this] {
    BeginLoadingPhase(ETndaCombatPreparationState::Ready);
    UE_LOG(LogTndaFighter, Log,
           TEXT("Game flow: combat resources ready request=%d montages=%d"),
           PreparationSerial, RequiredMontagePaths.Num());
    CompleteLoadingPhase([this] { bLoadingPhasesComplete = true; });
  });
}

void UTndaGameFlowSubsystem::FailCombatPreparation(const TCHAR *Reason) {
  UE_LOG(LogTndaFighter, Error,
         TEXT("Game flow: preparation failed request=%d phase=%d completed=%d "
              "total=%d result=failure reason=%s"),
         PreparationSerial, static_cast<int32>(PreparationState),
         CompletedLoadingAssets.Num(), LoadingPhasePaths.Num(), Reason);
  ShowPreparationFailure(GetWorld(), Reason);
}

void UTndaGameFlowSubsystem::FailPreparationAsset(const FSoftObjectPath &Path,
                                                  const FString &Reason) {
  UE_LOG(LogTndaFighter, Error,
         TEXT("Game flow: asset failed request=%d phase=%d completed=%d "
              "total=%d path=%s result=failure reason=%s"),
         PreparationSerial, static_cast<int32>(PreparationState),
         CompletedLoadingAssets.Num(), LoadingPhasePaths.Num(), *Path.ToString(),
         *Reason);
  ShowPreparationFailure(
      GetWorld(),
      FString::Printf(TEXT("無法載入資源：%s\n路徑：%s\n原因：%s"),
                      *Path.GetAssetName(), *Path.ToString(), *Reason));
}

void UTndaGameFlowSubsystem::ReleaseCombatResources() {
  ++PreparationSerial;
  if (LoadErrorTicker.IsValid()) {
    FTSTicker::GetCoreTicker().RemoveTicker(LoadErrorTicker);
    LoadErrorTicker.Reset();
  }
  LoadErrors.Reset();
  if (LoadingPhaseCompletionHandle.IsValid()) {
    FTSTicker::GetCoreTicker().RemoveTicker(LoadingPhaseCompletionHandle);
    LoadingPhaseCompletionHandle.Reset();
  }
  LoadingPhaseFullAt = 0.0;
  bLoadingPhasesComplete = false;
  if (DelayedTableCompletionHandle.IsValid()) {
    FTSTicker::GetCoreTicker().RemoveTicker(DelayedTableCompletionHandle);
    DelayedTableCompletionHandle.Reset();
  }
  for (auto &Ticker : DelayedAssetCompletionHandles) {
    FTSTicker::GetCoreTicker().RemoveTicker(Ticker);
  }
  DelayedAssetCompletionHandles.Reset();
  for (auto &Handle : PreparationLoadHandles) {
    if (Handle.IsValid()) {
      Handle->CancelHandle();
    }
  }
  PreparationLoadHandles.Reset();
  PhaseLoadHandles.Reset();
  LoadingPhasePaths.Reset();
  CompletedLoadingAssets.Reset();
  LoadingAssetsCompleted = nullptr;
  LastLoadedAssetName.Reset();
  RequiredMontagePaths.Reset();
  if (UTndaDataTableSubsystem *Tables =
          GetGameInstance()->GetSubsystem<UTndaDataTableSubsystem>()) {
    Tables->ReleasePreparedTables();
  }
  PreparationState = ETndaCombatPreparationState::Idle;
}

void UTndaGameFlowSubsystem::AbortPreparation(UWorld *World,
                                              bool bReturnToEntry) {
  RemoveFailureMessage();
  bFailurePresented = false;
  bFailureQuitRequested = false;
  PreparationFailureReason.Reset();
  bMatchRequestActive = false;
  // 取消或回主選單後清回單人一般對戰，下一次請求由新選擇決定。
  RequestedMatch = FTndaMatchRequest();
  bStageTravelPending = false;
  ActiveLoadingWorld.Reset();
  ReleaseCombatResources();
  if (IsMoviePlayerEnabled() && GetMoviePlayer()->IsMovieCurrentlyPlaying()) {
    GetMoviePlayer()->StopMovie();
  }
  RemoveLoadingOverlay();
  StopPrototypeAudioCapture();
  if (bReturnToEntry && !bReturnAudioCaptureActive &&
      FParse::Param(FCommandLine::Get(), TEXT("TndaCaptureReturnAudio"))) {
    UAudioMixerBlueprintLibrary::StartRecordingOutput(this, 4.0f);
    bReturnAudioCaptureActive = true;
    ReturnAudioCaptureHandle = FTSTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateUObject(this,
                                       &ThisClass::FinishReturnAudioCapture),
        2.0f);
  }
  if (bReturnToEntry) {
    PlayEntryMusic(true);
  } else {
    StopMusic();
  }
  bLoadingPresentationActive = false;
  bViewportHandoffStarted = false;
  if (bReturnToEntry && IsValid(World)) {
    UGameplayStatics::OpenLevel(World, TEXT("/Game/Fighting/entry"));
  }
}

void UTndaGameFlowSubsystem::HandlePreLoadMap(const FWorldContext& Context, const FString& MapName)
{
  // 直接開 stage1 的硬參照可能早於 GameMode 準備；在所屬 GameInstance 切圖前收集，不套用其他 PIE World。
  if (Context.OwningGameInstance == GetGameInstance() && MapName.EndsWith(TEXT("stage1")) && !LoadErrors.IsValid())
  {
    LoadErrors = MakeShared<FGameFlowLoadErrors>();
  }
}

void UTndaGameFlowSubsystem::HandlePostLoadMap(UWorld *World) {
  if (!bStageTravelPending || !IsValid(World) ||
      !World->GetMapName().EndsWith(TEXT("stage1"))) {
    return;
  }
  PreparedWorldDraws = 0;
  UE_LOG(LogTndaFighter, Log,
         TEXT("Loading prototype: stage1 created; keeping MoviePlayer until "
              "fight readiness"));
}

void UTndaGameFlowSubsystem::BeginViewportHandoff() {
  if (!bStageTravelPending || bViewportHandoffStarted) {
    return;
  }
  UE_LOG(LogTndaFighter, Log,
         TEXT("Loading prototype: pre-handoff music-playing=%d"),
         HasActiveStageMusic());
  if (IsMoviePlayerEnabled() && GetMoviePlayer()->IsMovieCurrentlyPlaying()) {
    GetMoviePlayer()->StopMovie();
  }
  PreparedWorldDraws = 0;
  bViewportHandoffStarted = true;
  UE_LOG(
      LogTndaFighter, Log,
      TEXT("Loading prototype: viewport handoff started; awaiting two draws"));
}

void UTndaGameFlowSubsystem::HandleViewportDrawn() {
  if (bStageTravelPending && bViewportHandoffStarted &&
      PreparedWorldDraws < 2) {
    ++PreparedWorldDraws;
  }
}

void UTndaGameFlowSubsystem::RevealStage() {
  if (!bStageTravelPending || !bViewportHandoffStarted ||
      PreparedWorldDraws < 2) {
    return;
  }
  const FString LoadError =
      LoadErrors.IsValid() ? LoadErrors->GetFirstError() : FString();
  if (!LoadError.IsEmpty()) {
    FailCombatPreparation(*LoadError);
    return;
  }
  if (LoadErrorTicker.IsValid()) {
    FTSTicker::GetCoreTicker().RemoveTicker(LoadErrorTicker);
    LoadErrorTicker.Reset();
  }
  LoadErrors.Reset();
  RemoveLoadingOverlay();
  if (APlayerController *Controller =
          GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr) {
    Controller->bShowMouseCursor = false;
    Controller->SetInputMode(FInputModeGameOnly());
    FSlateApplication::Get().SetAllUserFocusToGameViewport(
        EFocusCause::SetDirectly);
  }
  bStageTravelPending = false;
  bViewportHandoffStarted = false;
  UE_LOG(LogTndaFighter, Log,
         TEXT("Loading prototype: stage1 revealed; music-playing=%d"),
         HasActiveStageMusic());
  if (bPrototypeAudioCaptureActive) {
    GetWorld()->GetTimerManager().SetTimer(
        PrototypeAudioCaptureTimer, this,
        &UTndaGameFlowSubsystem::StopPrototypeAudioCapture, 1.5f, false);
  }
}

void UTndaGameFlowSubsystem::StopPrototypeAudioCapture() {
  if (!bPrototypeAudioCaptureActive) {
    return;
  }
  if (UWorld *World = GetWorld()) {
    World->GetTimerManager().ClearTimer(PrototypeAudioCaptureTimer);
  }
  bPrototypeAudioCaptureActive = false;
  UAudioMixerBlueprintLibrary::StopRecordingOutput(
      this, EAudioRecordingExportType::WavFile, TEXT("Week17LoadingAudio"),
      FPaths::ProjectSavedDir());
  UE_LOG(LogTndaFighter, Log,
         TEXT("Loading prototype: audio capture exported to "
              "Saved/Week17LoadingAudio.wav"));
}

bool UTndaGameFlowSubsystem::FinishReturnAudioCapture(float DeltaSeconds) {
  if (!bReturnAudioCaptureActive) {
    return false;
  }
  bReturnAudioCaptureActive = false;
  ReturnAudioCaptureHandle.Reset();
  UAudioMixerBlueprintLibrary::StopRecordingOutput(
      this, EAudioRecordingExportType::WavFile, TEXT("Week17ReturnAudio"),
      FPaths::ProjectSavedDir());
  UE_LOG(LogTndaFighter, Log,
         TEXT("Game flow: return audio capture exported to "
              "Saved/Week17ReturnAudio.wav"));
  return false;
}

void UTndaGameFlowSubsystem::RemoveLoadingOverlay() {
  if (UGameViewportClient *GameViewport = Viewport.Get()) {
    if (ViewportOverlay.IsValid()) {
      GameViewport->RemoveViewportWidgetContent(ViewportOverlay.ToSharedRef());
    }
    if (ViewportDrawnHandle.IsValid()) {
      GameViewport->OnDrawn().Remove(ViewportDrawnHandle);
    }
  }
  ViewportDrawnHandle.Reset();
  ViewportOverlay.Reset();
  Viewport.Reset();
}
