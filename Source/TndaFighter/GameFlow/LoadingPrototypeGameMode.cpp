// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "LoadingPrototypeGameMode.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "TndaFighter.h"
#include "TndaGameFlowSubsystem.h"


// ALoadingPrototypeGameMode:
// 只接受 entry 發起的對戰請求；loading 本身不建立另一套對戰入口。

// 建構式：啟用 Tick，確保隨時觀察並執行狀態轉移
ALoadingPrototypeGameMode::ALoadingPrototypeGameMode() {
  PrimaryActorTick.bCanEverTick = true;
}

// 遊戲開始時：設置於下一個 tick 執行自定義載入邏輯，避免 BeginPlay 中過早啟動
// travel
void ALoadingPrototypeGameMode::BeginPlay() {
  Super::BeginPlay();
  // 利用 SetTimerForNextTick，確保 BeginPlay 執行序結束後才走 transition
  GetWorldTimerManager().SetTimerForNextTick(
      this, &ALoadingPrototypeGameMode::BeginLoadingFlow);
}

// 沒有 entry 請求時回主選單，避免直接開 loading 繞過準備或永久等待。
void ALoadingPrototypeGameMode::BeginLoadingFlow() {
  UTndaGameFlowSubsystem *Flow =
      GetGameInstance()->GetSubsystem<UTndaGameFlowSubsystem>();
  if (!Flow) {
    UE_LOG(LogTndaFighter, Error,
           TEXT("Game flow: loading requires TndaGameFlowSubsystem"));
    return;
  }
  if (!Flow->IsMatchRequestActive()) {
    UE_LOG(LogTndaFighter, Warning,
           TEXT("Game flow: loading has no entry match request; returning to entry"));
    // 沿用共同清理入口，撤銷可能殘留的工作及遮罩，再建立可操作的主選單。
    Flow->AbortPreparation(GetWorld(), true);
    return;
  }
  // 在 loading 非同步準備並檢查表格、角色、動畫與 stage1；Tick 等 Ready
  // 及階段展示結束才切圖；失敗提示由 GameFlow 統一處理。
  Flow->BeginLoadingPreparation(GetWorld());
}

// 只輪詢有效請求的切圖條件；GameFlow 受理失敗時會使請求失效並自行提示。
void ALoadingPrototypeGameMode::Tick(float DeltaSeconds) {
  Super::Tick(DeltaSeconds);
  // 取得流程子系統，未啟動對戰請求則不執行任何狀態檢查
  UTndaGameFlowSubsystem *Flow =
      GetGameInstance()->GetSubsystem<UTndaGameFlowSubsystem>();
  if (!Flow || !Flow->IsMatchRequestActive()) {
    return;
  }

  // 準備完成：進行預設舞台的正式 level travel
  if (Flow->GetCombatPreparationState() == ETndaCombatPreparationState::Ready) {
    Flow->StartPreparedStageTravel(GetWorld());
  }
}
