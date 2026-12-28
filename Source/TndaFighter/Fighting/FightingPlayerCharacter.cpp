// Copyright © 2026 USERJOY Technology Co., Ltd.All Rights Reserved.

#include "FightingPlayerCharacter.h"
#include "TndaFighterActorTags.h"
#include "Components/CapsuleComponent.h"
#include "Components/SphereComponent.h"
#include "Components/WidgetComponent.h"
#include "FightingHealthComponent.h"
#include "FightingGameMode.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedInputComponent.h"
#include "EnhancedPlayerInput.h"
#include "CanvasItem.h"
#include "Debug/DebugDrawService.h"
#include "DrawDebugHelpers.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "FightingPlayerController.h"
#include "FightingCpuCharacter.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "TndaFighter.h"

namespace
{
	/** Capsule 接觸容差，涵蓋 CharacterMovement 停在 Blocking Hit 前留下的微小間距。 */
	constexpr float PushContactToleranceCm = 2.0f;

	/** 方向投影超過此值才視為角色確實想朝對手移動，避免幾乎平行的側移誤觸推擠。 */
	constexpr float PushTowardIntentThreshold = 0.01f;

	/** 取得 CharacterMovement 本幀的地面主動意圖；零向量代表沒有主動移動輸入。 */
	FVector GetGroundMovementIntent(const ACharacter& Character)
	{
		// 主動意圖取加速度而非 Velocity；被別人 Sweep 推走或受外力位移，不應因此被當成自己也想推人。
		const UCharacterMovementComponent* MovementComponent = Character.GetCharacterMovement();
		if (!IsValid(MovementComponent) || !MovementComponent->IsMovingOnGround())
		{
			return FVector::ZeroVector;
		}

		FVector CurrentAcceleration = MovementComponent->GetCurrentAcceleration();
		CurrentAcceleration.Z = 0.0f;
		return CurrentAcceleration.GetSafeNormal();
	}

	/** 以最大加速度正規化本幀輸入大小，讓類比輸入能維持其原本的地面移動比例。 */
	float GetGroundMovementInputScale(const ACharacter& Character)
	{
		const UCharacterMovementComponent* MovementComponent = Character.GetCharacterMovement();
		if (!IsValid(MovementComponent) || !MovementComponent->IsMovingOnGround())
		{
			return 0.0f;
		}

		FVector CurrentAcceleration = MovementComponent->GetCurrentAcceleration();
		CurrentAcceleration.Z = 0.0f;
		// 正規化後的方向不含搖桿力道，因此另外保留 0～1 比例；最大加速度為零時安全回到無輸入。
		const float MaxAcceleration = MovementComponent->GetMaxAcceleration();
		return MaxAcceleration > KINDA_SMALL_NUMBER
			? FMath::Clamp(CurrentAcceleration.Size() / MaxAcceleration, 0.0f, 1.0f)
			: 0.0f;
	}

#if !UE_BUILD_SHIPPING
	/**
	 * 將 Console 的 on／1／off／0 參數寫入目前 Player 0 角色既有的 `bShowCombatDebug`。
	 * 指令只改執行中 instance，不改 Blueprint Class Defaults；沒有有效遊戲 World 或玩家時不保留待套用狀態。
	 */
	void SetShowCombatDebug(const TArray<FString>& Args, UWorld* World)
	{
		const bool bEnable = Args.Num() == 1
			&& (Args[0].Equals(TEXT("on"), ESearchCase::IgnoreCase) || Args[0] == TEXT("1"));
		const bool bDisable = Args.Num() == 1
			&& (Args[0].Equals(TEXT("off"), ESearchCase::IgnoreCase) || Args[0] == TEXT("0"));
		if (!bEnable && !bDisable)
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("Usage: tnda.Debug.ShowCombatDebug on|1|off|0"));
			return;
		}

		if (!IsValid(World) || !World->IsGameWorld())
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("tnda.Debug.ShowCombatDebug failed: the command requires an active PIE or game World."));
			return;
		}

		AFightingPlayerCharacter* Player = Cast<AFightingPlayerCharacter>(UGameplayStatics::GetPlayerCharacter(World, 0));
		if (!IsValid(Player))
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("tnda.Debug.ShowCombatDebug failed: player 0 is not a valid AFightingPlayerCharacter."));
			return;
		}

		Player->bShowCombatDebug = bEnable;
		Player->SetCombatTraceDebugEnabled(bEnable);
		if (AFightingCharacter* Opponent = Player->GetOpponent())
		{
			Opponent->SetCombatTraceDebugEnabled(bEnable);
		}
		UE_LOG(LogTndaFighter, Display, TEXT("tnda.Debug.ShowCombatDebug %s: Combat Debug Draw is now %s for %s."),
			*Args[0], Player->bShowCombatDebug ? TEXT("on") : TEXT("off"), *Player->GetName());
	}

	/** 非 Shipping 組態中的 Combat Debug Draw 執行期開關。 */
	FAutoConsoleCommandWithWorldAndArgs ShowCombatDebugConsoleCommand(
		TEXT("tnda.Debug.ShowCombatDebug"),
		TEXT("Toggle AFightingPlayerCharacter Combat Debug Draw. Usage: tnda.Debug.ShowCombatDebug on|1|off|0"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SetShowCombatDebug));

	/**
	 * 將 Console 的 on／1／off／0 參數寫入目前 Player 0 角色的 `bShowCameraDebug`。
	 * 與 Combat Debug 相同只改執行中 instance；只影響攝影機與操控方向的幾何，不動判定軌跡記錄。
	 */
	void SetShowCameraDebug(const TArray<FString>& Args, UWorld* World)
	{
		const bool bEnable = Args.Num() == 1
			&& (Args[0].Equals(TEXT("on"), ESearchCase::IgnoreCase) || Args[0] == TEXT("1"));
		const bool bDisable = Args.Num() == 1
			&& (Args[0].Equals(TEXT("off"), ESearchCase::IgnoreCase) || Args[0] == TEXT("0"));
		if (!bEnable && !bDisable)
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("Usage: tnda.Debug.ShowCameraDebug on|1|off|0"));
			return;
		}

		if (!IsValid(World) || !World->IsGameWorld())
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("tnda.Debug.ShowCameraDebug failed: the command requires an active PIE or game World."));
			return;
		}

		AFightingPlayerCharacter* Player = Cast<AFightingPlayerCharacter>(UGameplayStatics::GetPlayerCharacter(World, 0));
		if (!IsValid(Player))
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("tnda.Debug.ShowCameraDebug failed: player 0 is not a valid AFightingPlayerCharacter."));
			return;
		}

		Player->bShowCameraDebug = bEnable;
		UE_LOG(LogTndaFighter, Display, TEXT("tnda.Debug.ShowCameraDebug %s: Camera Debug Draw is now %s for %s."),
			*Args[0], Player->bShowCameraDebug ? TEXT("on") : TEXT("off"), *Player->GetName());
	}

	/** 非 Shipping 組態中的 Camera Debug Draw 執行期開關。 */
	FAutoConsoleCommandWithWorldAndArgs ShowCameraDebugConsoleCommand(
		TEXT("tnda.Debug.ShowCameraDebug"),
		TEXT("Toggle AFightingPlayerCharacter Camera Debug Draw. Usage: tnda.Debug.ShowCameraDebug on|1|off|0"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SetShowCameraDebug));

		/** 一次性輸出雙方摘要到 Log 與畫面；畫面回合資料分行，避免新增倒數超出視窗。 */
	void PrintFighters(const TArray<FString>& Args, UWorld* World)
	{
		const AFightingPlayerCharacter* Player = IsValid(World) && World->IsGameWorld()
			? Cast<AFightingPlayerCharacter>(UGameplayStatics::GetPlayerCharacter(World, 0)) : nullptr;
		if (!IsValid(Player))
		{
			UE_LOG(LogTndaFighter, Warning, TEXT("tnda.Debug.PrintFighters failed: the command requires an active PIE or game World with player 0."));
			return;
		}
		const AFightingCharacter* Fighters[] = { Player, Player->GetOpponent() };
		for (const AFightingCharacter* Fighter : Fighters)
		{
			const FString Line = IsValid(Fighter) ? Fighter->GetFighterSummaryText() : FString(TEXT("(no opponent)"));
			UE_LOG(LogTndaFighter, Display, TEXT("PrintFighters: %s"), *Line);
			if (GEngine)
			{
					GEngine->AddOnScreenDebugMessage(INDEX_NONE, 5.0f, FColor::Yellow, Line.Replace(TEXT(" | Round "), TEXT("\nRound ")));
			}
		}
	}

	FAutoConsoleCommandWithWorldAndArgs PrintFightersConsoleCommand(
		TEXT("tnda.Debug.PrintFighters"),
		TEXT("Print both fighters' state, HP, attack, phase, stun and defense intent to the log and screen."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&PrintFighters));
#endif
}

AFightingPlayerCharacter::AFightingPlayerCharacter()
{
	// 推擠需在角色本幀原生移動前補足相對速度，讓同向接觸的兩者在同一幀同步；攝影機在 PostPhysics 讀取本幀結果。
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	// Actor Yaw 由 AFightingCharacter 對手面向統一控制，不直接複製 Controller 旋轉。
	bUseControllerRotationYaw = false;
	// 與目前 Manny 角色尺寸一致，讓碰撞中心和角色腳底位置保持既有配置。
	GetCapsuleComponent()->InitCapsuleSize(35.0f, 90.0f);

	// 原生預設步行速度；Blueprint 子類仍可在 Class Defaults 覆寫。
	GetCharacterMovement()->MaxWalkSpeed = 400.0f;

	// 供使用 Actor Tag 查詢的執行期系統辨識這名玩家角色。
	Tags.Add(TndaFighterActorTags::Player);
}

void AFightingPlayerCharacter::Move(const FInputActionValue& Value)
{
	// MoveAction 約定輸出 Vector2D：X 是左右，Y 是前後。
	FVector2D MovementVector = Value.Get<FVector2D>();

	// 集中走 DoMove，讓 Enhanced Input 與 Blueprint／UI 共用完全相同的方向換算。
	DoMove(MovementVector.X, MovementVector.Y);
}

void AFightingPlayerCharacter::StopMove(const FInputActionValue&)
{
	// Completed／Canceled 到達時立即清掉本類別保存的輸入快照，避免 CharacterMovement 已消耗輸入後
	// 推擠仍沿用上一幀方向。這裡不強制停速度，一般移動的煞停仍交由 CharacterMovement。
	GroundPushIntent = FVector::ZeroVector;
	GroundPushInputScale = 0.0f;
	SetCurrentRelativeDirection(ERelativeDirection::Neutral);
}

void AFightingPlayerCharacter::DoMove(float Right, float Forward)
{
	if (!IsRoundFight() || (GetController() && GetController()->IsMoveInputIgnored()))
	{
		SetCurrentRelativeDirection(ERelativeDirection::Neutral);
		ConsumeMovementInputVector();
		ClearAttackMovementIntent();
		return;
	}
	if (GetController() != nullptr)
	{
		// 1. View Target 不是有效格鬥攝影機時，沿用 Controller 旋轉作為移動基準。
		FRotator Rotation = GetController()->GetControlRotation();
		if (const AFightingPlayerController* PlayerController = Cast<AFightingPlayerController>(GetController()))
		{
			// 共用攝影機啟用後，以實際畫面方向作為相對攝影機移動的唯一基準。
			PlayerController->GetFightingCameraRotation(Rotation);
		}
		const FRotator YawRotation(0, Rotation.Yaw, 0);

		// 只取 Yaw，避免攝影機俯角讓水平移動產生垂直分量。
		const FVector ForwardDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);

		// 右方向和前方向使用同一份 Yaw 基準，確保搖桿兩軸在畫面空間互相垂直。
		const FVector RightDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);

		// 2. 推擠解算與 CharacterMovement 同處 PrePhysics，先把畫面輸入換成世界意圖並保存，
		// 避免 Tick 順序消耗輸入後失去 1P 意圖。強度限制為 1，斜向輸入不會額外提高推擠速度。
		FVector MovementIntent = ForwardDirection * Forward + RightDirection * Right;
		MovementIntent.Z = 0.0f;
		GroundPushInputScale = FMath::Clamp(MovementIntent.Size(), 0.0f, 1.0f);
		GroundPushIntent = MovementIntent.GetSafeNormal();

		// 3. 先更新輸入的 4／6 語意再檢查攻擊鎖定，讓 UI／除錯仍能觀察目前意圖；
		// 這份快照只描述本次移動輸入，攻擊選招會另外取樣按下攻擊鍵當幀的 Action 值。
		FVector OpponentDirection;
		const ERelativeDirection NewRelativeDirection = TryGetOpponentDirection(OpponentDirection)
			? ClassifyRelativeDirection(MovementIntent, OpponentDirection)
			: ERelativeDirection::Neutral;
		SetCurrentRelativeDirection(NewRelativeDirection);
		// 方向語意已更新；只阻擋實際移動，按住方向可在解鎖後由下一次 Triggered 自然恢復。
		if (!IsCombatStateActionable(GetCombatState()))
		{
			ClearAttackMovementIntent();
			return;
		}
		// 4. 通過鎖定檢查後才提交主動移動。CharacterMovement 會合成兩軸輸入並限制最大加速度，
		// 不需在這裡自行正規化，才能保留各軸類比輸入的原始比例。
		AddMovementInput(ForwardDirection, Forward);
		AddMovementInput(RightDirection, Right);
	}
	else
	{
		SetCurrentRelativeDirection(ERelativeDirection::Neutral);
	}
}

void AFightingPlayerCharacter::BeginPlay()
{
	Super::BeginPlay();
#if !UE_BUILD_SHIPPING
	// 文字面板走 viewport 的 Canvas 回呼（與 ShowDebug 同一機制），才能貼齊畫面角落而不受角色位置影響。
	CombatDebugDrawHandle = UDebugDrawService::Register(TEXT("Game"),
		FDebugDrawDelegate::CreateUObject(this, &AFightingPlayerCharacter::DrawCombatDebugCanvas));
	FrameBarTickHandle = FWorldDelegates::OnWorldTickEnd.AddUObject(this, &AFightingPlayerCharacter::HandleWorldTickEndForFrameBar);
#endif

	// 新的執行期角色尚未收到移動輸入，不能帶著推擠方向或強度開始第一次 Tick。
	GroundPushIntent = FVector::ZeroVector;
	GroundPushInputScale = 0.0f;
}

EFightingCommandResult AFightingPlayerCharacter::SubmitCommand(FName Command, const TArray<int32>& Directions)
{
	// 玩家額外要求有效控制權，再交由共同角色處理選招及播放；CPU 的共用入口不受這項玩家限制。
	return IsValid(GetController()) ? Super::SubmitCommand(Command, Directions) : EFightingCommandResult::Rejected;
}

void AFightingPlayerCharacter::Attack(const FInputActionValue&, FName Command)
{
	// 攻擊語意 X／Y 由綁定參數決定，方向在事件當下取樣；不使用前一次移動事件留下的方向歷史。
	SubmitCommand(Command, SampleAttackDirections());
}

TArray<int32> AFightingPlayerCharacter::SampleAttackDirections() const
{
	TArray<int32> Directions;
	FVector2D MoveValue = FVector2D::ZeroVector;
	ERelativeDirection Relative = ERelativeDirection::Neutral;
	if (!TrySampleMoveAction(MoveValue, Relative))
	{
		return Directions;
	}
	if (Relative == ERelativeDirection::Forward6) { Directions.Add(6); }
	else if (Relative == ERelativeDirection::Backward4) { Directions.Add(4); }
	// 4. Y 軸獨立產生 8／2 語意，這不是跳躍或蹲下操作；與 X 軸合成的集合可同時命中多條單方向條件。
	// 軸值已由 Input Action 合成，反向輸入抵銷為零時不加入該軸條件，由 Reader 排序決定最後一招。
	if (MoveValue.Y > KINDA_SMALL_NUMBER) { Directions.Add(8); }
	else if (MoveValue.Y < -KINDA_SMALL_NUMBER) { Directions.Add(2); }
	return Directions;
}

bool AFightingPlayerCharacter::TrySampleMoveAction(FVector2D& OutMoveValue, ERelativeDirection& OutRelativeDirection) const
{
	OutMoveValue = FVector2D::ZeroVector;
	OutRelativeDirection = ERelativeDirection::Neutral;
	if (!IsRoundFight()) { return false; }
	const APlayerController* PlayerController = Cast<APlayerController>(GetController());
	// 教學情境沿用 Controller 正式輸入控制；忽略移動時，後退防禦亦不使用仍按住的硬體值。
	if (PlayerController && PlayerController->IsMoveInputIgnored()) { return false; }
	const UEnhancedPlayerInput* PlayerInput = PlayerController ? Cast<UEnhancedPlayerInput>(PlayerController->PlayerInput) : nullptr;
	if (!PlayerInput || !IsValid(MoveAction))
	{
		return false;
	}

	// ActionInstanceData 在輸入事件前已更新；直接取值才能反映同幀按下、放開與相反鍵抵銷。
	const FInputActionValue Value = PlayerInput->GetActionValue(MoveAction);
	if (Value.GetValueType() != EInputActionValueType::Axis2D)
	{
		return false;
	}
	OutMoveValue = Value.Get<FVector2D>();

	FRotator CameraRotation = PlayerController->GetControlRotation();
	if (const AFightingPlayerController* FightingController = Cast<AFightingPlayerController>(PlayerController))
	{
		FightingController->GetFightingCameraRotation(CameraRotation);
	}
	FVector OpponentDirection = FVector::ZeroVector;
	TryGetOpponentDirection(OpponentDirection);
	const AFightingCharacter* CurrentOpponent = GetOpponent();
	if (IsValid(CurrentOpponent)
		&& UpdateHorizontalOpponentDirection(GetActorLocation(), CurrentOpponent->GetActorLocation(), OpponentDirection))
	{
		const FVector RightDirection = FRotationMatrix(FRotator(0.0f, CameraRotation.Yaw, 0.0f)).GetUnitAxis(EAxis::Y);
		OutRelativeDirection = ClassifyRelativeDirection(RightDirection * OutMoveValue.X, OpponentDirection);
	}
	return true;
}

ERelativeDirection AFightingPlayerCharacter::GetLiveInputRelativeDirection() const
{
	FVector2D MoveValue = FVector2D::ZeroVector;
	ERelativeDirection Relative = ERelativeDirection::Neutral;
	TrySampleMoveAction(MoveValue, Relative);
	return Relative;
}

bool AFightingPlayerCharacter::EvaluateBackwardGuardEligibility(
	bool bHasControl,
	bool bGrounded,
	ECombatState State,
	ERelativeDirection Direction)
{
	return GetBackwardGuardBlockReason(bHasControl, bGrounded, State, Direction).IsNone();
}

FName AFightingPlayerCharacter::GetBackwardGuardBlockReason(
	bool bHasControl,
	bool bGrounded,
	ECombatState State,
	ERelativeDirection Direction)
{
	if (!bHasControl) { return TEXT("NoControl"); }
	if (!bGrounded) { return TEXT("Airborne"); }
	// Blockstun 中仍可成立（連續格擋）；Attacking、Hitstun 與終態以狀態名回報，Debug 直接對照戰鬥狀態欄。
	switch (State)
	{
	case ECombatState::Attacking: return TEXT("Attacking");
	case ECombatState::Hitstun: return TEXT("Hitstun");
	case ECombatState::KnockedOut: return TEXT("KnockedOut");
	case ECombatState::Victory: return TEXT("Victory");
	default: break;
	}
	return Direction == ERelativeDirection::Backward4 ? NAME_None : FName(TEXT("Direction"));
}

FString AFightingPlayerCharacter::GetBackwardGuardDebugText() const
{
	FVector2D MoveValue = FVector2D::ZeroVector;
	ERelativeDirection LiveDirection = ERelativeDirection::Neutral;
	const bool bHasLiveInput = TrySampleMoveAction(MoveValue, LiveDirection);
	const UCharacterMovementComponent* MovementComponent = GetCharacterMovement();
	FName Reason = GetBackwardGuardBlockReason(
		IsValid(Cast<APlayerController>(GetController())),
		IsValid(MovementComponent) && MovementComponent->IsMovingOnGround(),
		GetCombatState(),
		LiveDirection);
	if (!bHasLiveInput && Reason == TEXT("Direction")) { Reason = TEXT("InputUnavailable"); }

	const EFightingReactionType LastResult = GetLastResolvedReactionType();
	FString Last = TEXT("None");
	if (LastResult == EFightingReactionType::Defense)
	{
		Last = FString::Printf(TEXT("Guard/%s"), *UEnum::GetDisplayValueAsText(GetLastResolvedDefenseSource()).ToString());
	}
	else if (LastResult == EFightingReactionType::Hit)
	{
		Last = TEXT("Hit");
	}
	// DefIntent 直接呼叫正式意圖判定，不用快取值，顯示才與命中結算一致。
	return FString::Printf(TEXT("1P Guard: Live %s | Eligible %s | Reason %s | DefIntent %s | Last %s"),
		*UEnum::GetDisplayValueAsText(LiveDirection).ToString(), Reason.IsNone() ? TEXT("yes") : TEXT("no"),
		Reason.IsNone() ? TEXT("Ready") : *Reason.ToString(), *GetDefenseSourceName(EvaluateDefenseIntent()), *Last);
}

EFightingDefenseSource AFightingPlayerCharacter::EvaluateDefenseIntentAs(ECombatState AssumedState) const
{
	if (!IsRoundFight()) { return EFightingDefenseSource::None; }
	const UCharacterMovementComponent* MovementComponent = GetCharacterMovement();
	const bool bCanGuard = EvaluateBackwardGuardEligibility(
		IsValid(Cast<APlayerController>(GetController())),
		IsValid(MovementComponent) && MovementComponent->IsMovingOnGround(),
		AssumedState,
		GetLiveInputRelativeDirection());
	return bCanGuard ? EFightingDefenseSource::PlayerBackward : EFightingDefenseSource::None;
}

void AFightingPlayerCharacter::ClearAttackMovementIntent()
{
	// 攻擊鎖定清除推擠方向與力道，但保留 CurrentRelativeDirection，讓按住方向的語意仍可被觀察。
	GroundPushIntent = FVector::ZeroVector;
	GroundPushInputScale = 0.0f;
}

void AFightingPlayerCharacter::CloseRoundCombat()
{
	Super::CloseRoundCombat();
	SetCurrentRelativeDirection(ERelativeDirection::Neutral);
}

void AFightingPlayerCharacter::ResetRoundCombat()
{
	Super::ResetRoundCombat();
	SetCurrentRelativeDirection(ERelativeDirection::Neutral);
#if !UE_BUILD_SHIPPING
	FrameBarRecorder.Reset();
	LastFrameBarSampleTime = -1.0;
#endif
}

void AFightingPlayerCharacter::UnPossessed()
{
	// 失去控制權後不再保留待執行輸入或方向快照；原攻擊僅請求淡出，仍由同一 instance 的結束流程解鎖。
	ConsumeMovementInputVector();
	ClearAttackMovementIntent();
	SetCurrentRelativeDirection(ERelativeDirection::Neutral);
	CancelAttack();
	Super::UnPossessed();
}

void AFightingPlayerCharacter::Tick(float DeltaSeconds)
{
	// 父類先刷新攻擊資格與對手方向，接著用一致狀態解算推擠，最後繪製本次計算結果供除錯觀察。
	Super::Tick(DeltaSeconds);
	ResolveGroundPushInteraction(DeltaSeconds);
#if !UE_BUILD_SHIPPING
	SetCombatTraceDebugEnabled(bShowCombatDebug);
	if (AFightingCharacter* CurrentOpponent = GetOpponent())
	{
		CurrentOpponent->SetCombatTraceDebugEnabled(bShowCombatDebug);
	}
#endif
	DrawCombatDebug();
	DrawCameraDebug();
}

void AFightingPlayerCharacter::ResolveGroundPushInteraction(float DeltaSeconds)
{
	// 1P 是一對一推擠的唯一協調者：此函式在 1P 的 PrePhysics Tick 執行，CPU 不會再做第二次對稱解算，
	// PostPhysics 的格鬥攝影機因此能直接讀取本幀雙方最終位置。非普通地面狀態仍交由原生
	// CharacterMovement、Montage 或 Root Motion 處理，Pawn 碰撞未維持 Block 時也不介入測試用 Overlap 流程。
	AFightingCharacter* CurrentOpponent = GetOpponent();
	if (!IsValid(CurrentOpponent)
		|| DeltaSeconds <= 0.0f
		|| !IsInNormalGroundState()
		|| !CurrentOpponent->IsInNormalGroundState()
		|| GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block
		|| CurrentOpponent->GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block)
	{
		return;
	}

	// 推擠只解算地面 XY 平面；Capsule 半徑總和是實際接觸距離，微小容差只吸收碰撞解算後的數值間隙，
	// 不用來補償單幀推距或允許遠距推動。距離近乎零時方向無法穩定正規化，直接保留既有碰撞結果。
	FVector PlayerToCpu = CurrentOpponent->GetActorLocation() - GetActorLocation();
	PlayerToCpu.Z = 0.0f;
	const float PlayerToCpuDistance = PlayerToCpu.Size();
	const float ContactDistance = GetCapsuleComponent()->GetScaledCapsuleRadius()
		+ CurrentOpponent->GetCapsuleComponent()->GetScaledCapsuleRadius()
		+ PushContactToleranceCm;
	if (PlayerToCpuDistance > ContactDistance || PlayerToCpuDistance <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	// 1P 意圖來自 Enhanced Input 保存的世界方向；CPU 意圖取自 CharacterMovement 的本幀主動加速度。
	// 將兩者投影到 Capsule 中心連線後，正值只代表「朝對手靠近」的分量；切線輸入仍由原生移動保留。
	const FVector PlayerToCpuDirection = PlayerToCpu / PlayerToCpuDistance;
	const FVector PlayerIntent = GroundPushIntent;
	const FVector CpuIntent = GetGroundMovementIntent(*CurrentOpponent);
	const float PlayerTowardCpu = FVector::DotProduct(PlayerIntent, PlayerToCpuDirection);
	const float CpuTowardPlayer = FVector::DotProduct(CpuIntent, -PlayerToCpuDirection);

	// 雙方都有相向意圖時不比較速度或決定勝負，維持原生 Blocking Collision 的對頂結果；
	// 兩人的主動加速度不會被清除，受阻 locomotion 因此仍能維持各自的移動動畫。
	if (PlayerTowardCpu > PushTowardIntentThreshold && CpuTowardPlayer > PushTowardIntentThreshold)
	{
		return;
	}

	// 只有一方朝對手靠近時才建立推動者／被推者。若被推者正沿相同方向主動移動，只補足推動者
	// 超過其前進速度的差額；前方角色速度相同或更快時 PushDistance 為零，雙方會自然分離而不被牽引。
	ACharacter* PushingCharacter = nullptr;
	ACharacter* PushedCharacter = nullptr;
	FVector PushDirection = FVector::ZeroVector;
	float PushDistance = 0.0f;
	if (PlayerTowardCpu > PushTowardIntentThreshold)
	{
		const UCharacterMovementComponent* PlayerMovement = GetCharacterMovement();
		const UCharacterMovementComponent* CpuMovement = CurrentOpponent->GetCharacterMovement();
		PushingCharacter = this;
		PushedCharacter = CurrentOpponent;
		PushDirection = PlayerToCpuDirection;
		const float PlayerPushSpeed = PlayerMovement->GetMaxSpeed() * GroundPushInputScale * PlayerTowardCpu;
		const float CpuForwardSpeed = CpuMovement->GetMaxSpeed()
			* GetGroundMovementInputScale(*CurrentOpponent)
			* FMath::Max(FVector::DotProduct(CpuIntent, PushDirection), 0.0f);
		PushDistance = FMath::Max(PlayerPushSpeed - CpuForwardSpeed, 0.0f) * DeltaSeconds;
	}
	else if (CpuTowardPlayer > PushTowardIntentThreshold)
	{
		const UCharacterMovementComponent* CpuMovement = CurrentOpponent->GetCharacterMovement();
		const UCharacterMovementComponent* PlayerMovement = GetCharacterMovement();
		PushingCharacter = CurrentOpponent;
		PushedCharacter = this;
		PushDirection = -PlayerToCpuDirection;
		const float CpuPushSpeed = CpuMovement->GetMaxSpeed() * GetGroundMovementInputScale(*CurrentOpponent) * CpuTowardPlayer;
		const float PlayerForwardSpeed = PlayerMovement->GetMaxSpeed()
			* GroundPushInputScale
			* FMath::Max(FVector::DotProduct(PlayerIntent, PushDirection), 0.0f);
		PushDistance = FMath::Max(CpuPushSpeed - PlayerForwardSpeed, 0.0f) * DeltaSeconds;
	}

	// 沒有單方靠近意圖，或同向速度差不足以追上時，不新增任何被動位移與慣性。
	if (!IsValid(PushingCharacter) || !IsValid(PushedCharacter) || PushDistance <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	// 速度單位為 cm/s，乘 DeltaSeconds 得到本幀要補的 cm；投影係數只保留靠近對手的分量。
	// 後續直接以碰撞位移協調雙方，不把被動推距加進對方的輸入或速度，避免 Idle 角色被誤判為主動走路。
	const FVector PushOffset = PushDirection * PushDistance;
	// 每個水平軸都以三段式協作取得「雙方共同可達位移」：
	// 1. 被推者先用 Capsule Sweep 探出實際可走距離，牆面等 WorldStatic 仍是權威限制。
	// 2. 推動者只嘗試跟進被推者真正完成的位移，避免單幀推距大於接觸容差時把兩人拆開。
	// 3. 推動者若又受其他場景碰撞限制，立即 Sweep 收回被推者未能共同完成的差額。
	// 位移量使用 Sweep 前後 Transform 的差值，而非假設 RequestedOffset 全數成功，連同碰撞截短結果一起納入。
	// MovePairAlongAxis 是只活在本函式裡的區域小函式（lambda），下方會分別拿 X、Y 位移呼叫它。
	// 中括號把本次選出的推動者與被推者指標保存進 lambda；RequestedOffset 則是這次「希望移動多少」的世界座標差值，
	// 例如 (10, 0, 0) 代表沿世界 X 正方向移動 10 Unreal Units，而不是把角色直接放到 X = 10 的位置。
	const auto MovePairAlongAxis = [PushingCharacter, PushedCharacter](const FVector& RequestedOffset)
	{
		// 浮點運算可能留下極小誤差，所以不直接與 FVector::ZeroVector 比較；近乎零就沒有必要執行碰撞查詢。
		if (RequestedOffset.IsNearlyZero())
		{
			return;
		}

		// 先記住被推者移動前的世界位置。Sweep 遇牆時可能只完成部分位移，因此稍後必須用「移動後位置 - 起點」
		// 量出真正完成的距離，不能直接把 RequestedOffset 當成結果。
		const FVector PushedStart = PushedCharacter->GetActorLocation();
		FHitResult PushedHit;
		// AddActorWorldOffset 是「在目前世界位置上再加一段位移」，不是設定絕對座標。四個參數依序是：
		// 1. RequestedOffset：想增加的世界座標位移。
		// 2. true：開啟 Sweep。Character 的 Root Component 是 Capsule；引擎會讓 Capsule 沿路檢查阻擋，
		//    有足夠空間就走完整段，途中碰牆就只走到不穿牆的位置，也可能完全走不動。
		// 3. &PushedHit：讓引擎把碰到什麼、碰撞點與法線等結果寫入 PushedHit。本演算法以實際前後位置計算距離，
		//    不依賴 Hit.Time，仍保留 HitResult 來接收 Sweep API 的輸出並方便除錯觀察。
		// 4. ETeleportType::None：採用一般位移流程，不把這次移動視為物理瞬移；是否沿路檢查碰撞仍由第二個參數 Sweep 決定。
		PushedCharacter->AddActorWorldOffset(RequestedOffset, true, &PushedHit, ETeleportType::None);

		// AvailableOffset 是被推者實際走完的距離，可能等於 RequestedOffset、被牆截短，或為零。
		// 清掉 Z 是為了讓推動者只跟隨地面 XY 位移，不把碰撞修正可能產生的垂直微量誤差傳給另一人。
		FVector AvailableOffset = PushedCharacter->GetActorLocation() - PushedStart;
		AvailableOffset.Z = 0.0f;
		// 被推者完全走不動時，推動者也不能繼續向前，否則兩個 Capsule 會互相擠壓並產生顫抖。
		if (AvailableOffset.IsNearlyZero())
		{
			return;
		}

		// 接著讓推動者嘗試跟上「被推者實際完成的 AvailableOffset」，而不是原本要求的 RequestedOffset。
		// 推動者同樣使用 Sweep，所以自己若被牆或其他 Blocking 物件擋住，也只會完成安全可達的部分。
		const FVector PusherStart = PushingCharacter->GetActorLocation();
		FHitResult PusherHit;
		PushingCharacter->AddActorWorldOffset(AvailableOffset, true, &PusherHit, ETeleportType::None);

		// FollowedOffset 是推動者實際跟上的距離；UnmatchedOffset 是被推者已走、推動者卻沒能跟上的差額。
		// 例：被推者走了 7、推動者受阻只走 5，差額就是 2。若不處理，兩人會平白多出 2 Units 的間隙。
		FVector FollowedOffset = PushingCharacter->GetActorLocation() - PusherStart;
		FollowedOffset.Z = 0.0f;
		const FVector UnmatchedOffset = AvailableOffset - FollowedOffset;
		// 將被推者往反方向移動差額（上例為 -2），讓雙方最後共同完成約 5 Units，維持原本的接觸距離。
		// 回收也維持 Sweep；若反方向另有阻擋，引擎仍以不穿牆為優先，不用 Teleport 強行還原而造成 Capsule 重疊。
		if (!UnmatchedOffset.IsNearlyZero())
		{
			FHitResult RollbackHit;
			PushedCharacter->AddActorWorldOffset(-UnmatchedOffset, true, &RollbackHit, ETeleportType::None);
		}
	};

	// X、Y 分軸依固定順序各自求共同可達距離，避免一個受阻分量取消整段斜向位移；
	// 未受阻的水平分量仍可繼續，保留目前場地牆面的沿牆與繞行行為。
	const FVector XOffset(PushOffset.X, 0.0f, 0.0f);
	const FVector YOffset(0.0f, PushOffset.Y, 0.0f);
	MovePairAlongAxis(XOffset);
	MovePairAlongAxis(YOffset);
}

void AFightingPlayerCharacter::SetCurrentRelativeDirection(ERelativeDirection NewDirection)
{
	// 這是目前移動輸入的單一快照，不累積 CommandBuffer；相同語意直接保留，鬆鍵由 StopMove 設回中立。
	if (CurrentRelativeDirection == NewDirection)
	{
		return;
	}

	CurrentRelativeDirection = NewDirection;
	OnRelativeDirectionChanged.Broadcast(CurrentRelativeDirection);
}

void AFightingPlayerCharacter::DrawCameraDebug() const
{
#if !UE_BUILD_SHIPPING
	// 1. 除錯圖只在非 Shipping 且開關啟用時繪製，讀取既有 Gameplay 結果，不改變配對或方向狀態。
	if (!bShowCameraDebug || !IsValid(GetWorld()))
	{
		return;
	}

	const AFightingCharacter* CurrentOpponent = GetOpponent();
	if (!IsValid(CurrentOpponent))
	{
		return;
	}

	// 2. 幾何標記抬高到角色附近以便觀察：黃線表示雙方連線，顏色球表示當次移動的 4／6／中立快照。
	constexpr float DrawHeightCm = 100.0f;
	constexpr float DirectionLengthCm = 150.0f;
	const FVector HeightOffset(0.0f, 0.0f, DrawHeightCm);
	const FVector PlayerLocation = GetActorLocation() + HeightOffset;
	const FVector OpponentLocation = CurrentOpponent->GetActorLocation() + HeightOffset;
	DrawDebugLine(GetWorld(), PlayerLocation, OpponentLocation, FColor::Yellow, false, 0.0f, 0, 2.0f);

	const ERelativeDirection LiveRelativeDirection = GetLiveInputRelativeDirection();
	FColor RelativeDirectionColor = FColor::Silver;
	if (LiveRelativeDirection == ERelativeDirection::Backward4)
	{
		RelativeDirectionColor = FColor::Red;
	}
	else if (LiveRelativeDirection == ERelativeDirection::Forward6)
	{
		RelativeDirectionColor = FColor::Green;
	}
	DrawDebugSphere(
		GetWorld(),
		PlayerLocation + FVector(0.0f, 0.0f, 40.0f),
		10.0f,
		12,
		RelativeDirectionColor,
		false,
		0.0f,
		0,
		2.0f);

	// 3. 中點與畫面右向各自來自共同資料及實際 View Target，便於核對攝影機座標和對手方向是否一致。
	FVector CombatMidpoint;
	if (TryGetCombatMidpoint(CombatMidpoint))
	{
		CombatMidpoint += HeightOffset;
		DrawDebugSphere(GetWorld(), CombatMidpoint, 12.0f, 12, FColor::Cyan, false, 0.0f, 0, 2.0f);

		FRotator CameraRotation = GetController() ? GetController()->GetControlRotation() : FRotator::ZeroRotator;
		if (const AFightingPlayerController* PlayerController = Cast<AFightingPlayerController>(GetController()))
		{
			PlayerController->GetFightingCameraRotation(CameraRotation);
		}
		const FVector ScreenXAxis = FRotationMatrix(FRotator(0.0f, CameraRotation.Yaw, 0.0f)).GetUnitAxis(EAxis::Y);
		DrawDebugDirectionalArrow(
			GetWorld(),
			CombatMidpoint - ScreenXAxis * DirectionLengthCm,
			CombatMidpoint + ScreenXAxis * DirectionLengthCm,
			20.0f,
			FColor::Magenta,
			false,
			0.0f,
			0,
			3.0f);
	}

	FVector OpponentDirection;
	if (TryGetOpponentDirection(OpponentDirection))
	{
		DrawDebugDirectionalArrow(
			GetWorld(),
			PlayerLocation,
			PlayerLocation + OpponentDirection * DirectionLengthCm,
			20.0f,
			FColor::Green,
			false,
			0.0f,
			0,
			3.0f);
	}

	// 藍箭頭呈現目標 Yaw；平滑轉身尚未完成時，它可以不同於目前 Actor 的實際朝向。
	const FVector DesiredFacingDirection = FRotator(0.0f, DesiredFacingYaw, 0.0f).Vector();
	DrawDebugDirectionalArrow(
		GetWorld(),
		PlayerLocation,
		PlayerLocation + DesiredFacingDirection * DirectionLengthCm,
		20.0f,
		FColor::Blue,
		false,
		0.0f,
		0,
		3.0f);
#endif
}

void AFightingPlayerCharacter::DrawCombatDebug() const
{
#if !UE_BUILD_SHIPPING
	// 文字與 Frame Bar 不在這裡畫：DrawCombatDebugCanvas 以固定面板呈現，這裡只負責世界空間的判定標記。
	if (!bShowCombatDebug || !IsValid(GetWorld()))
	{
		return;
	}
	const AFightingCharacter* CurrentOpponent = GetOpponent();
	if (!IsValid(CurrentOpponent))
	{
		return;
	}

	// Week 07 判定元件：兩名角色的 Hurtbox 常駐以青綠色描邊、開啟中的 Hitbox 以橙色描邊、
	// 剛被命中的對手 Hurtbox 以紅色粗線描邊並標出部位名稱；只讀元件實際形狀，不另建判定。
	// 命中由攻擊者記錄 LastHitHurtbox 與命中時間；紅色維持 HitMarkerSeconds 讓人看得清楚，單幀標示肉眼看不到。
	constexpr float HitMarkerSeconds = 0.5f;
	const float Now = GetWorld()->GetTimeSeconds();
	for (const AFightingCharacter* Fighter : { static_cast<const AFightingCharacter*>(this), CurrentOpponent })
	{
		const TArray<FVector>& Trace = Fighter->GetCombatTraceSegments();
		for (int32 Index = 0; Index + 1 < Trace.Num(); Index += 2)
		{
			DrawDebugLine(GetWorld(), Trace[Index], Trace[Index + 1],
				Fighter == this ? FColor::Orange : FColor::Magenta, false, 0.2f, 0, 2.0f);
		}
		float HitTime = -1.0f;
		const UCapsuleComponent* HitHurtbox = Fighter->GetOpponent() ? Fighter->GetOpponent()->GetLastHitHurtbox(HitTime) : nullptr;
		const bool bRecentlyHit = HitHurtbox != nullptr && Now - HitTime <= HitMarkerSeconds;
		for (const auto& Pair : Fighter->GetHurtboxes())
		{
			const UCapsuleComponent* Hurtbox = Pair.Value;
			if (!IsValid(Hurtbox))
			{
				continue;
			}
			const bool bHit = bRecentlyHit && Hurtbox == HitHurtbox;
			DrawDebugCapsule(GetWorld(), Hurtbox->GetComponentLocation(), Hurtbox->GetScaledCapsuleHalfHeight(), Hurtbox->GetScaledCapsuleRadius(),
				Hurtbox->GetComponentQuat(), bHit ? FColor::Red : FColor::Turquoise, false, 0.0f, 0, bHit ? 3.0f : 1.0f);
			if (bHit)
			{
				const FVector LabelLocation = Hurtbox->GetComponentLocation() + FVector(0.0f, 0.0f, Hurtbox->GetScaledCapsuleHalfHeight() + 10.0f);
				DrawDebugString(GetWorld(), LabelLocation, FString::Printf(TEXT("HIT %s"), *Pair.Key.ToString()), nullptr, FColor::Red, 0.0f, false);
			}
		}
		if (const USphereComponent* ActiveHitboxComponent = Fighter->GetActiveHitbox())
		{
			DrawDebugSphere(GetWorld(), ActiveHitboxComponent->GetComponentLocation(), ActiveHitboxComponent->GetScaledSphereRadius(), 12, FColor::Orange, false, 0.0f, 0, 2.0f);
		}
	}

#endif
}

namespace
{
	/**
	 * 把既有「Key Value | Key Value」除錯字串拆成面板欄位，第一個空白前視為 Key；先移除 Prefix。
	 * FirstKey 非空時首欄整段當 Value 並改用 FirstKey（例如 `AI: Approach` 移除前綴後只剩階段名，補上 `Stage`）；
	 * 沒有空白的欄位（例如 `PAUSED`）Key 為空。共用字串維持原格式，Log 與自動測試仍比對同一段文字；這裡只改變呈現。
	 */
	TArray<FFightingDebugField> ParseDebugFields(FString Line, const TCHAR* Prefix, const TCHAR* FirstKey = nullptr)
	{
		Line.RemoveFromStart(Prefix);
		TArray<FString> Parts;
		Line.ParseIntoArray(Parts, TEXT(" | "), true);
		TArray<FFightingDebugField> Fields;
		for (int32 Index = 0; Index < Parts.Num(); ++Index)
		{
			FFightingDebugField Field;
			if (Index == 0 && FirstKey)
			{
				Field.Key = FirstKey;
				Field.Value = Parts[Index];
			}
			else if (!Parts[Index].Split(TEXT(" "), &Field.Key, &Field.Value))
			{
				Field.Key.Reset();
				Field.Value = Parts[Index];
			}
			Fields.Add(Field);
		}
		return Fields;
	}

#if !UE_BUILD_SHIPPING
	/**
	 * 依值的語意挑文字色：開啟／可用為綠、關閉／空值為暗灰、阻擋原因與暫停為黃。
	 * 戰鬥狀態與攻擊階段沿用 Frame Bar 的色系（Startup 綠、Active 紅、後搖黃、硬直紫），面板與 Bar 可直接對照。
	 */
	FLinearColor GetDebugValueColor(const FString& Key, const FString& Value)
	{
		if (Value == TEXT("OPEN") || Value == TEXT("yes") || Value == TEXT("on") || Value == TEXT("Ready") || Value == TEXT("Startup"))
		{
			return FLinearColor(0.35f, 0.9f, 0.4f);
		}
		if (Value == TEXT("closed") || Value == TEXT("no") || Value == TEXT("off") || Value == TEXT("Idle")
			|| Value.Equals(TEXT("none"), ESearchCase::IgnoreCase) || Value.StartsWith(TEXT("None ")))
		{
			return FLinearColor(0.45f, 0.45f, 0.45f);
		}
		// Reason 走到這裡代表不是 Ready／None，也就是有東西正在阻擋防禦或 AI。
		if (Value == TEXT("PAUSED") || Value == TEXT("Link") || Value == TEXT("Recovery") || Key == TEXT("Reason"))
		{
			return FLinearColor(1.0f, 0.82f, 0.25f);
		}
		if (Value == TEXT("Attacking") || Value == TEXT("Active") || Value == TEXT("Knocked Out") || Value == TEXT("KnockedOut"))
		{
			return FLinearColor(1.0f, 0.4f, 0.35f);
		}
		if (Value == TEXT("Hitstun")) { return FLinearColor(0.75f, 0.45f, 1.0f); }
		if (Value == TEXT("Blockstun")) { return FLinearColor(0.82f, 0.72f, 1.0f); }
		if (Value == TEXT("Defending")) { return FLinearColor(0.4f, 0.8f, 1.0f); }
		return FLinearColor::White;
	}
#endif
}

void AFightingPlayerCharacter::BuildCombatDebugRows(TArray<FFightingDebugRow>& OutPlayerRows, TArray<FFightingDebugRow>& OutCpuRows) const
{
	OutPlayerRows.Reset();
	OutCpuRows.Reset();
	// 以唯讀快照呈現四階段與兩個窗口；素材幀可含小數，Buffer 剩餘秒數則使用遊戲時間。
	const auto AppendAttackRows = [](const AFightingCharacter* Fighter, const TCHAR* Label, TArray<FFightingDebugRow>& OutRows)
	{
		FName Pending;
		TArray<int32> Directions;
		float Remaining = 0.0f;
		Fighter->GetCommandBufferStatus(Pending, Directions, Remaining);
		FString Input;
		for (const int32 Direction : Directions) { Input += FString::Printf(TEXT("%d,"), Direction); }
		Input += Pending.ToString();
		const UFightingHealthComponent* Health = Fighter->GetHealthComponent();
		// 戰鬥狀態放在每名角色第一段；它是唯一真相來源，階段與窗口都只是 Attacking 的子資訊。
		// 擊倒時附上成因，讓 HP 歸零與出界在畫面上可以分辨。
		FString State = UEnum::GetDisplayValueAsText(Fighter->GetCombatState()).ToString();
		if (Fighter->GetKnockOutCause() != EFightingKnockOutCause::None)
		{
			State += FString::Printf(TEXT(" (%s)"), *UEnum::GetDisplayValueAsText(Fighter->GetKnockOutCause()).ToString());
		}
		OutRows.Add(FFightingDebugRow{ Label, {
			{ TEXT("State"), State },
			{ TEXT("Stun"), FString::Printf(TEXT("%.3f s"), Fighter->GetStunRemainingSeconds()) },
			{ TEXT("HP"), FString::Printf(TEXT("%d/%d"), Health ? Health->CurrentHealth : 0, Health ? Health->MaxHealth : 0) } } });
		OutRows.Add(FFightingDebugRow{ TEXT("Attack"), {
			{ TEXT("Phase"), UEnum::GetDisplayValueAsText(Fighter->AttackPhase).ToString() },
			{ TEXT("ID"), FString::Printf(TEXT("%d %s"), Fighter->CurrentAttack.Id, *Fighter->CurrentCommand.ToString()) },
			{ TEXT("Frame"), FString::Printf(TEXT("%.2f"), Fighter->GetAttackPosition() * 60.0f) } } });
		// 越頂的窗口多一層「越過」閘門（ADR-0009）；只有本招帶離地段才顯示 yes／no，其他招式顯示 n/a，讓學生看得出窗口為何沒開。
		const TCHAR* Crossed = Fighter->GetAttackTiming().HasAirborne() ? (Fighter->HasCrossedOpponent() ? TEXT("yes") : TEXT("no")) : TEXT("n/a");
		OutRows.Add(FFightingDebugRow{ TEXT("Link"), {
			{ TEXT("Crossed"), Crossed },
			{ TEXT("Preorder"), Fighter->IsCommandPreorderOpen() ? TEXT("OPEN") : TEXT("closed") },
			{ TEXT("Window"), Fighter->IsCommandLinkOpen() ? TEXT("OPEN") : TEXT("closed") },
			{ TEXT("Buffer"), FString::Printf(TEXT("%s %.3f s"), *Input, Remaining) } } });
	};
	const AFightingCharacter* CurrentOpponent = GetOpponent();
	AppendAttackRows(this, TEXT("1P"), OutPlayerRows);
	if (const AFightingGameMode* Mode = GetWorld()->GetAuthGameMode<AFightingGameMode>())
	{
		OutPlayerRows.Add(FFightingDebugRow{ TEXT("Round Flow"), ParseDebugFields(Mode->GetRoundDebugText(), TEXT("")) });
	}
	OutPlayerRows.Add(FFightingDebugRow{ TEXT("Input"), {
		{ TEXT("Relative"), UEnum::GetDisplayValueAsText(GetLiveInputRelativeDirection()).ToString() },
		{ TEXT("Desired Yaw"), FString::Printf(TEXT("%.1f"), DesiredFacingYaw) } } });
	OutPlayerRows.Add(FFightingDebugRow{ TEXT("Guard"), ParseDebugFields(GetBackwardGuardDebugText(), TEXT("1P Guard: ")) });
	if (!IsValid(CurrentOpponent))
	{
		OutCpuRows.Add(FFightingDebugRow{ TEXT("CPU"), { { TEXT("State"), TEXT("no opponent") } } });
		return;
	}
	AppendAttackRows(CurrentOpponent, TEXT("CPU"), OutCpuRows);
	// CPU 提供唯讀控制觀察；繪圖端不選招，也不重新執行距離遲滯或控制仲裁。AI 文字第一行是 AI 階段、第二行是 Defense。
	if (const AFightingCpuCharacter* Cpu = Cast<AFightingCpuCharacter>(CurrentOpponent))
	{
		TArray<FString> AiLines;
		Cpu->GetAIDebugText().ParseIntoArrayLines(AiLines);
		if (AiLines.IsValidIndex(0))
		{
			OutCpuRows.Add(FFightingDebugRow{ TEXT("AI"), ParseDebugFields(AiLines[0], TEXT("AI: "), TEXT("Stage")) });
		}
		if (AiLines.IsValidIndex(1))
		{
			OutCpuRows.Add(FFightingDebugRow{ TEXT("Defense"), ParseDebugFields(AiLines[1], TEXT("Defense "), TEXT("Phase")) });
		}
	}
}

void AFightingPlayerCharacter::DrawCombatDebugCanvas(UCanvas* Canvas, APlayerController* PlayerController)
{
#if !UE_BUILD_SHIPPING
	// 只替自己所在 World 的 viewport 畫；PIE 多個 World 時不把別局的文字畫到這個畫面。
	if (!bShowCombatDebug || !IsValid(Canvas) || !IsValid(GetWorld()) || !GetWorld()->IsGameWorld()
		|| !IsValid(PlayerController) || PlayerController->GetWorld() != GetWorld() || !GEngine)
	{
		return;
	}
	TArray<FFightingDebugRow> PlayerRows;
	TArray<FFightingDebugRow> CpuRows;
	BuildCombatDebugRows(PlayerRows, CpuRows);

	// 兩個直式面板貼齊畫面左右兩側並靠底：左 1P、右 CPU，中間留給角色與 Hurtbox；一個欄位一行，
	// 欄位名與值各成一欄對齊。DebugCanvas 在 PIE 視窗帶 DPI 縮放（例如 125%），SizeX／SizeY 是實體像素、
	// 繪製座標是邏輯像素，不換算會把貼底的面板畫到畫面外。
	UFont* Font = GEngine->GetSmallFont();
	UFont* TitleFont = GEngine->GetMediumFont();
	const float DpiScale = FMath::Max(Canvas->GetDPIScale(), KINDA_SMALL_NUMBER);
	const float LogicalWidth = Canvas->SizeX / DpiScale;
	const float LogicalHeight = Canvas->SizeY / DpiScale;
	constexpr float MarginPx = 16.0f;
	constexpr float PaddingPx = 8.0f;
	constexpr float IndentPx = 10.0f;
	constexpr float KeyValueGapPx = 12.0f;
	constexpr float BoxGapPx = 4.0f;
	const FLinearColor KeyColor(0.55f, 0.55f, 0.55f);
	// DPI-aware 量測以 DPI 縮放後的字型計算，回傳實體像素；繪製座標是邏輯像素，必須除回 DPI，
	// 否則 125% 縮放時每段文字多算 25%，欄位被撐寬。
	const auto MeasureText = [&](UFont* InFont, const FString& Text)
	{
		float Width = 0.0f;
		float Height = 0.0f;
		Canvas->StrLen(InFont, Text, Width, Height, true);
		return FVector2f(Width, Height) / DpiScale;
	};
	const auto DrawLabel = [&](UFont* InFont, float X, float Y, const FString& Text, const FLinearColor& Color)
	{
		FCanvasTextItem Item(FVector2D(X, Y), FText::FromString(Text), InFont, Color);
		Item.EnableShadow(FLinearColor::Black);
		Canvas->DrawItem(Item);
	};
	const float LineHeight = MeasureText(Font, TEXT("Ag")).Y;
	const float TitleHeight = MeasureText(TitleFont, TEXT("Ag")).Y;
	// 分段之間多留半行，讓 Attack／Link／Guard 等區塊一眼分開。
	const float SectionGap = LineHeight * 0.5f;
	const auto DrawBackground = [&](float X, float Y, float Width, float Height)
	{
		FCanvasTileItem Background(FVector2D(X, Y), FVector2D(Width, Height), FLinearColor(0.0f, 0.0f, 0.0f, 0.6f));
		Background.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Background);
	};
	// 畫一個貼齊 BottomY 的直式面板並回傳頂端 Y，讓時間方塊能疊在 1P 面板上方。
	// 第一段標題（1P／CPU）用大字與標題色，其餘分段標題用標題色小字；欄位縮排在分段標題下。
	const auto DrawPanel = [&](int32 PanelId, const TArray<FFightingDebugRow>& Rows, bool bAlignRight, float BottomY, const FLinearColor& TitleColor)
	{
		float KeyWidth = 0.0f;
		float ValueWidth = 0.0f;
		float HeaderWidth = 0.0f;
		float ContentHeight = 0.0f;
		for (int32 RowIndex = 0; RowIndex < Rows.Num(); ++RowIndex)
		{
			const FFightingDebugRow& Row = Rows[RowIndex];
			HeaderWidth = FMath::Max(HeaderWidth, MeasureText(RowIndex == 0 ? TitleFont : Font, Row.Label).X);
			ContentHeight += (RowIndex == 0 ? TitleHeight : SectionGap + LineHeight) + LineHeight * Row.Fields.Num();
			for (const FFightingDebugField& Field : Row.Fields)
			{
				KeyWidth = FMath::Max(KeyWidth, MeasureText(Font, Field.Key).X);
				ValueWidth = FMath::Max(ValueWidth, MeasureText(Font, Field.Value).X);
			}
		}
		// 值欄寬只增不減：數值變短時面板不縮回，避免每幀左右抖動；高度只由列數決定，本來就固定。
		float& StickyValueWidth = CombatDebugPanelValueWidths.FindOrAdd(PanelId);
		StickyValueWidth = FMath::Max(StickyValueWidth, ValueWidth);
		const float ContentWidth = FMath::Max(HeaderWidth, IndentPx + KeyWidth + KeyValueGapPx + StickyValueWidth);
		const float PanelWidth = ContentWidth + PaddingPx * 2.0f;
		const float PanelHeight = ContentHeight + PaddingPx * 2.0f;
		const float PanelX = bAlignRight ? LogicalWidth - MarginPx - PanelWidth : MarginPx;
		const float PanelY = BottomY - PanelHeight;
		DrawBackground(PanelX, PanelY, PanelWidth, PanelHeight);
		const float KeyX = PanelX + PaddingPx + IndentPx;
		const float ValueX = KeyX + KeyWidth + KeyValueGapPx;
		float LineY = PanelY + PaddingPx;
		for (int32 RowIndex = 0; RowIndex < Rows.Num(); ++RowIndex)
		{
			const FFightingDebugRow& Row = Rows[RowIndex];
			if (RowIndex == 0)
			{
				DrawLabel(TitleFont, PanelX + PaddingPx, LineY, Row.Label, TitleColor);
				LineY += TitleHeight;
			}
			else
			{
				LineY += SectionGap;
				DrawLabel(Font, PanelX + PaddingPx, LineY, Row.Label, TitleColor);
				LineY += LineHeight;
			}
			for (const FFightingDebugField& Field : Row.Fields)
			{
				DrawLabel(Font, KeyX, LineY, Field.Key, KeyColor);
				DrawLabel(Font, ValueX, LineY, Field.Value, GetDebugValueColor(Field.Key, Field.Value));
				LineY += LineHeight;
			}
		}
		return PanelY;
	};
	const float PanelBottomY = LogicalHeight - MarginPx;
	const float PlayerPanelTopY = DrawPanel(0, PlayerRows, false, PanelBottomY, FLinearColor(0.4f, 1.0f, 0.4f));
	DrawPanel(1, CpuRows, true, PanelBottomY, FLinearColor(1.0f, 0.7f, 0.3f));
	// 時間狀態由 Controller 提供，與除錯熱鍵回饋同一格式；橫向一行貼在 1P 面板上方，截圖本身就帶有倍率與暫停條件。
	if (const AFightingPlayerController* FightingController = Cast<AFightingPlayerController>(GetController()))
	{
		const TArray<FFightingDebugField> TimeFields = ParseDebugFields(FightingController->GetDebugTimeText(), TEXT(""));
		float TimeWidth = 0.0f;
		for (const FFightingDebugField& Field : TimeFields)
		{
			TimeWidth += (Field.Key.IsEmpty() ? 0.0f : MeasureText(Font, Field.Key + TEXT(" ")).X) + MeasureText(Font, Field.Value).X + KeyValueGapPx;
		}
		const float BoxHeight = LineHeight + PaddingPx * 2.0f;
		const float BoxY = PlayerPanelTopY - BoxGapPx - BoxHeight;
		DrawBackground(MarginPx, BoxY, TimeWidth - KeyValueGapPx + PaddingPx * 2.0f, BoxHeight);
		float X = MarginPx + PaddingPx;
		for (const FFightingDebugField& Field : TimeFields)
		{
			if (!Field.Key.IsEmpty())
			{
				DrawLabel(Font, X, BoxY + PaddingPx, Field.Key, KeyColor);
				X += MeasureText(Font, Field.Key + TEXT(" ")).X;
			}
			DrawLabel(Font, X, BoxY + PaddingPx, Field.Value, GetDebugValueColor(Field.Key, Field.Value));
			X += MeasureText(Font, Field.Value).X + KeyValueGapPx;
		}
	}
	DrawFrameBars(Canvas);
#endif
}

FString AFightingPlayerCharacter::GetFrameBarTrackText(int32 Index) const
{
	FString Text;
#if !UE_BUILD_SHIPPING
	for (const EFightingFrameBarCell Cell : FrameBarRecorder.GetTrack(Index))
	{
		switch (Cell)
		{
		case EFightingFrameBarCell::Startup: Text.AppendChar(TEXT('S')); break;
		case EFightingFrameBarCell::Active: Text.AppendChar(TEXT('A')); break;
		case EFightingFrameBarCell::Recovery: Text.AppendChar(TEXT('R')); break;
		case EFightingFrameBarCell::LinkWindow: Text.AppendChar(TEXT('L')); break;
		case EFightingFrameBarCell::Hitstun: Text.AppendChar(TEXT('H')); break;
		case EFightingFrameBarCell::Blockstun: Text.AppendChar(TEXT('B')); break;
		default: Text.AppendChar(TEXT('.')); break;
		}
	}
#endif
	return Text;
}

#if !UE_BUILD_SHIPPING
void AFightingPlayerCharacter::HandleWorldTickEndForFrameBar(UWorld* World, ELevelTick TickType, float DeltaSeconds)
{
	// 全域委派；PIE 可能同時有多個 World，只取樣自己的。
	if (World == GetWorld())
	{
		SampleFrameBar();
	}
}

void AFightingPlayerCharacter::SampleFrameBar()
{
	const AFightingCharacter* Other = GetOpponent();
	if (!IsValid(Other) || !IsValid(GetWorld()))
	{
		FrameBarRecorder.Reset();
		return;
	}
	const auto Cell = [](const AFightingCharacter* Fighter)
	{
		return FightingFrameBar::ClassifyCell(Fighter->GetCombatState(), Fighter->AttackPhase, Fighter->IsCommandLinkOpen());
	};
	// 終態也視為「不在攻防中」，讓擊倒後序列結束而不是一直記到上限。
	const auto Free = [](const AFightingCharacter* Fighter)
	{
		return IsCombatStateActionable(Fighter->GetCombatState()) || IsCombatStateEnded(Fighter->GetCombatState());
	};
	// World Tick 結束時雙方同時取樣，時間軸對齊；暫停時遊戲時間不前進，重複取樣不會新增格子。
	const double Now = GetWorld()->GetTimeSeconds();
	const double Previous = LastFrameBarSampleTime >= 0.0 ? LastFrameBarSampleTime : Now;
	LastFrameBarSampleTime = Now;
	FrameBarRecorder.Sample(Now, Previous, Cell(this), Cell(Other), Free(this) && Free(Other));
}

void AFightingPlayerCharacter::DrawFrameBars(UCanvas* Canvas) const
{
	const UWorld* World = GetWorld();
	const AFightingCharacter* Other = GetOpponent();
	if (!IsValid(Canvas) || !IsValid(World) || !IsValid(Other) || !GEngine)
	{
		return;
	}
	// Canvas->Project 已回傳邏輯繪製座標（與面板排版同一座標系），不再除以 DPI。
	const AFightingCharacter* Fighters[2] = { this, Other };
	FVector HeadScreen[2];
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const float HalfHeight = IsValid(Fighters[Index]->GetCapsuleComponent()) ? Fighters[Index]->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.0f;
		HeadScreen[Index] = Canvas->Project(Fighters[Index]->GetActorLocation() + FVector(0.0f, 0.0f, HalfHeight + 30.0f));
	}
	constexpr float BarWidth = 240.0f;
	constexpr float MaxCellWidth = 8.0f;
	constexpr float BarHeight = 10.0f;
	constexpr float RowGap = 6.0f;
	constexpr float TopMarginPx = 24.0f;
	constexpr float LabelWidth = 34.0f;
	const int32 Frames = FrameBarRecorder.NumFrames();
	if (Frames > 0)
	{
		// 兩條 Bar 固定在畫面上方置中並上下堆疊（1P 在上、對手在下），同一個 X 起點才能逐格比較誰先恢復；
		// 錨在腳下時會壓到畫面底部的雙方 Debug 面板。
		const float CellWidth = FightingFrameBar::CellWidth(Frames, BarWidth, MaxCellWidth);
		const float TrackWidth = CellWidth * Frames;
		const float LogicalWidth = Canvas->SizeX / FMath::Max(Canvas->GetDPIScale(), KINDA_SMALL_NUMBER);
		const float BarX = LogicalWidth * 0.5f - TrackWidth * 0.5f;
		const float BarY = TopMarginPx;
		FCanvasTileItem Background(FVector2D(BarX - LabelWidth - 4.0f, BarY - 6.0f),
			FVector2D(TrackWidth + LabelWidth + 60.0f, BarHeight * 2.0f + RowGap + 12.0f), FLinearColor(0.0f, 0.0f, 0.0f, 0.85f));
		Background.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Background);
		UFont* SmallFont = GEngine->GetSmallFont();
		UFont* NumberFont = GEngine->GetMediumFont();
		// 格寬夠時留 1 px 間隔，讓學生能數格；格數多到縮窄後改為連續色帶。
		const float DrawWidth = CellWidth >= 3.0f ? CellWidth - 1.0f : CellWidth;
		const TCHAR* RowLabels[2] = { TEXT("1P"), TEXT("CPU") };
		for (int32 Row = 0; Row < 2; ++Row)
		{
			const float RowY = BarY + (BarHeight + RowGap) * Row;
			FCanvasTextItem Label(FVector2D(BarX - LabelWidth, RowY - 2.0f), FText::FromString(RowLabels[Row]), SmallFont, FLinearColor::White);
			Canvas->DrawItem(Label);
			const TArray<EFightingFrameBarCell>& Track = FrameBarRecorder.GetTrack(Row);
			for (int32 Cell = 0; Cell < Track.Num(); ++Cell)
			{
				const float CellX = BarX + CellWidth * Cell;
				FCanvasTileItem Tile(FVector2D(CellX, RowY), FVector2D(DrawWidth, BarHeight), FightingFrameBar::CellColor(Track[Cell]));
				Tile.BlendMode = SE_BLEND_Translucent;
				Canvas->DrawItem(Tile);
				if (FightingFrameBar::HasLinkMarker(Track[Cell]))
				{
					// 接招窗口：黃色格上緣加一條白色標記，後搖本身仍是黃色。
					FCanvasTileItem Marker(FVector2D(CellX, RowY), FVector2D(DrawWidth, 2.0f), FLinearColor::White);
					Canvas->DrawItem(Marker);
				}
			}
			// 只顯示屬於目前序列的定案結果；連段中尚未定案時，上一段的數字不會殘留。
			const FFightingFrameAdvantage& Advantage = Fighters[Row]->LastFrameAdvantage;
			if (Advantage.bValid && Advantage.WorldTime >= FrameBarRecorder.GetSequenceStartTime() - UE_KINDA_SMALL_NUMBER)
			{
				const FLinearColor NumberColor = Advantage.Frames > 0 ? FLinearColor(0.3f, 0.6f, 1.0f)
					: Advantage.Frames < 0 ? FLinearColor(1.0f, 0.3f, 0.3f) : FLinearColor::White;
				const FString Number = Advantage.Frames == 0 ? FString(TEXT("0")) : FString::Printf(TEXT("%+d"), Advantage.Frames);
				FCanvasTextItem Text(FVector2D(BarX + TrackWidth + 8.0f, RowY - 4.0f), FText::FromString(Number), NumberFont, NumberColor);
				Text.EnableShadow(FLinearColor::Black);
				Canvas->DrawItem(Text);
			}
		}
	}
	// 命中分類標籤畫在受擊方頭頂約 1 秒，沿用既有 HIT 提示的位置概念。
	UFont* LabelFont = GEngine->GetMediumFont();
	for (int32 Index = 0; Index < 2; ++Index)
	{
		const AFightingCharacter* Fighter = Fighters[Index];
		const EFightingHitClassification Classification = Fighter->LastReceivedHitClassification;
		const double Age = World->GetTimeSeconds() - Fighter->LastReceivedHitClassificationTime;
		if (Classification == EFightingHitClassification::None || Fighter->LastReceivedHitClassificationTime < 0.0 || Age > 1.0 || HeadScreen[Index].Z <= 0.0)
		{
			continue;
		}
		const TCHAR* Label = Classification == EFightingHitClassification::CounterHit ? TEXT("破招 COUNTER HIT")
			: Classification == EFightingHitClassification::Interrupt ? TEXT("截擊 INTERRUPT") : TEXT("確反 PUNISH COUNTER");
		const FLinearColor LabelColor = Classification == EFightingHitClassification::CounterHit ? FLinearColor(1.0f, 0.6f, 0.1f)
			: Classification == EFightingHitClassification::Interrupt ? FLinearColor(0.2f, 0.9f, 1.0f) : FLinearColor(1.0f, 0.2f, 0.2f);
		float Width = 0.0f;
		float Height = 0.0f;
		Canvas->StrLen(LabelFont, Label, Width, Height, true);
		// DPI-aware 量測回傳實體像素，繪製座標是邏輯像素；不除回 DPI，125% 縮放時標籤會往左上偏移。
		const float DpiScale = FMath::Max(Canvas->GetDPIScale(), KINDA_SMALL_NUMBER);
		Width /= DpiScale;
		Height /= DpiScale;
		FCanvasTextItem Text(FVector2D(HeadScreen[Index].X - Width * 0.5f, HeadScreen[Index].Y - Height), FText::FromString(Label), LabelFont, LabelColor);
		Text.EnableShadow(FLinearColor::Black);
		Canvas->DrawItem(Text);
	}
}
#endif

void AFightingPlayerCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
#if !UE_BUILD_SHIPPING
	if (CombatDebugDrawHandle.IsValid())
	{
		UDebugDrawService::Unregister(CombatDebugDrawHandle);
		CombatDebugDrawHandle.Reset();
	}
	FWorldDelegates::OnWorldTickEnd.Remove(FrameBarTickHandle);
	FrameBarTickHandle.Reset();
	FrameBarRecorder.Reset();
#endif
	// 攻擊委派、播放身分及 Root Motion 約束回呼由共同父類統一清理，玩家此處沿用同一套結束流程。
	Super::EndPlay(EndPlayReason);
}

void AFightingPlayerCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	// 只有 Enhanced Input Component 才能綁定 Input Action；其他元件類型交由父類處理。
	if (UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(PlayerInputComponent))
	{
		// 使用 Triggered 讓按住輸入時每幀持續更新移動向量。
		EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AFightingPlayerCharacter::Move);
		// Input Action 結束或被觸發條件取消時，立即停止被動推擠，不能依賴 CharacterMovement 已消耗的加速度。
		EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Completed, this, &AFightingPlayerCharacter::StopMove);
		EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Canceled, this, &AFightingPlayerCharacter::StopMove);
		// 攻擊使用 Started，只在每次按下時嘗試一次，長按不連發；X／Y 是招式語意，實體按鍵由 IMC 映射。
		// 各事件仍依回呼順序競爭共同攻擊鎖定，未配置的可選 Action 不建立綁定。
		if (IsValid(AttackAction))
		{
			EnhancedInputComponent->BindAction(AttackAction, ETriggerEvent::Started, this, &AFightingPlayerCharacter::Attack, FName(TEXT("X")));
		}
		if (IsValid(AttackAction2))
		{
			EnhancedInputComponent->BindAction(AttackAction2, ETriggerEvent::Started, this, &AFightingPlayerCharacter::Attack, FName(TEXT("Y")));
		}
	}
}
