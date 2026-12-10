#include "RhythmCombatController.h"

#include "Components/InputComponent.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"

// Test values from the GDD "Stats, Damage and Balance" page. Change them live from the console.
static TAutoConsoleVariable<float> CVarHitWindowMs(
	TEXT("combat.HitWindowMs"), 100.f,
	TEXT("Timing window either side of a press, in milliseconds."));
static TAutoConsoleVariable<float> CVarLeadInMs(
	TEXT("combat.LeadInMs"), 1500.f,
	TEXT("Delay between starting a combo and its first press, in milliseconds."));
static TAutoConsoleVariable<float> CVarScrollSeconds(
	TEXT("combat.ScrollSeconds"), 2.f,
	TEXT("How long a press takes to slide across the track to the hit line."));
static TAutoConsoleVariable<float> CVarRevealMs(
	TEXT("combat.RevealMs"), 650.f,
	TEXT("How long before the press an alteration becomes visible, in milliseconds."));
static TAutoConsoleVariable<float> CVarShiftBeats(
	TEXT("combat.ShiftBeats"), 0.5f,
	TEXT("How far a speed-up or slow-down moves a press, in beats."));

static TAutoConsoleVariable<float> CVarParryWindowMs(
	TEXT("combat.ParryWindowMs"), 100.f,
	TEXT("Parry window either side of an enemy hit, in milliseconds."));
static TAutoConsoleVariable<float> CVarDodgeWindowMs(
	TEXT("combat.DodgeWindowMs"), 200.f,
	TEXT("Dodge window either side of an enemy hit, in milliseconds."));
static TAutoConsoleVariable<float> CVarEnemyTravelMs(
	TEXT("combat.EnemyTravelMs"), 500.f,
	TEXT("How long an enemy hit takes to reach the hit line once it launches."));
static TAutoConsoleVariable<int32> CVarHeroHealth(
	TEXT("combat.HeroHealth"), 100,
	TEXT("Hero health. Applied the next time the fight resets."));
static TAutoConsoleVariable<int32> CVarCounterDamage(
	TEXT("combat.CounterDamage"), 8,
	TEXT("Counterattack damage for each hit of a fully parried attack."));
static TAutoConsoleVariable<float> CVarEnemyHealthScale(
	TEXT("combat.EnemyHealthScale"), 1.f,
	TEXT("Multiplier on every enemy's health. Applied the next time the fight resets."));
static TAutoConsoleVariable<float> CVarEnemyDamageScale(
	TEXT("combat.EnemyDamageScale"), 1.f,
	TEXT("Multiplier on every enemy hit's damage."));
static TAutoConsoleVariable<int32> CVarMeterMax(
	TEXT("combat.MeterMax"), 100,
	TEXT("Transformation meter size. Applied the next time the fight resets."));
static TAutoConsoleVariable<int32> CVarMeterPerHit(
	TEXT("combat.MeterPerHit"), 2,
	TEXT("Transformation meter gained for each landed press."));
static TAutoConsoleVariable<int32> CVarMeterFullCombo(
	TEXT("combat.MeterFullCombo"), 10,
	TEXT("Transformation meter gained for a full combo."));
static TAutoConsoleVariable<int32> CVarBeatClick(
	TEXT("combat.BeatClick"), 1,
	TEXT("1 = play a click on every beat of the combo, as written. 0 = silent."));
static TAutoConsoleVariable<float> CVarAlteredWindowMs(
	TEXT("combat.AlteredWindowMs"), 150.f,
	TEXT("Timing window either side of an altered press. Never narrower than combat.HitWindowMs."));
static TAutoConsoleVariable<float> CVarInputOffsetMs(
	TEXT("combat.InputOffsetMs"), 20.f,
	TEXT("Delay between what the player sees and when a press registers (display plus input lag). Taken off every press before it is judged."));
static TAutoConsoleVariable<float> CVarFreezeMs(
	TEXT("combat.FreezeMs"), 250.f,
	TEXT("How long the combo freezes when a button swap is revealed, in milliseconds. 0 = no freeze."));
static TAutoConsoleVariable<float> CVarDelayOverFreeze(
	TEXT("combat.DelayOverFreeze"), 1.2f,
	TEXT("A slow-down alteration lasts at least the freeze length times this."));
static TAutoConsoleVariable<int32> CVarFreezeOnShift(
	TEXT("combat.FreezeOnShift"), 0,
	TEXT("1 = also freeze when a press is sped up or slowed down. 0 = button swaps only."));
static TAutoConsoleVariable<int32> CVarCounterCap(
	TEXT("combat.CounterCap"), 12,
	TEXT("Most damage one counterattack can do. 0 = no cap."));
static TAutoConsoleVariable<int32> CVarKeyboardLabels(
	TEXT("combat.KeyboardLabels"), 1,
	TEXT("1 = show keyboard letters (Q W E R D F) on the track. 0 = show gamepad labels."));
static TAutoConsoleVariable<int32> CVarShowPool(
	TEXT("combat.ShowPool"), 0,
	TEXT("1 = show the enemy's hidden interrupt pool, for debugging."));

namespace
{
	struct FEnemyDef
	{
		const TCHAR* Name;
		int32 Health;
		int32 PoolMax;
		bool bAttacks;
	};

	// Test values from the GDD "Stats, Damage and Balance" and "Enemy Design" pages.
	FEnemyDef GetEnemyDef(EEnemyMode Mode)
	{
		switch (Mode)
		{
		case EEnemyMode::Grunt: return { TEXT("Grunt"), 150, 1, true };
		case EEnemyMode::Trickster: return { TEXT("Trickster"), 90, 3, true };
		case EEnemyMode::Brute: return { TEXT("Brute"), 220, 3, true };
		case EEnemyMode::AlwaysAlter: return { TEXT("Practice: alters every combo, never attacks"), 150, 0, false };
		default: return { TEXT("Dummy: never alters, never attacks"), 150, 0, false };
		}
	}
}

bool ARhythmCombatController::KeyboardLabels() { return CVarKeyboardLabels.GetValueOnGameThread() != 0; }
bool ARhythmCombatController::ShowPool() { return CVarShowPool.GetValueOnGameThread() != 0; }

float ARhythmCombatController::ParryWindowMs() { return FMath::Max(1.f, CVarParryWindowMs.GetValueOnGameThread()); }
float ARhythmCombatController::DodgeWindowMs() { return FMath::Max(1.f, CVarDodgeWindowMs.GetValueOnGameThread()); }
float ARhythmCombatController::EnemyTravelMs() { return FMath::Max(50.f, CVarEnemyTravelMs.GetValueOnGameThread()); }
float ARhythmCombatController::HitWindowMs() { return FMath::Max(1.f, CVarHitWindowMs.GetValueOnGameThread()); }
float ARhythmCombatController::LeadInMs() { return FMath::Max(0.f, CVarLeadInMs.GetValueOnGameThread()); }
float ARhythmCombatController::ScrollSeconds() { return FMath::Max(0.25f, CVarScrollSeconds.GetValueOnGameThread()); }

ARhythmCombatController::ARhythmCombatController()
{
	PrimaryActorTick.bCanEverTick = true;

	const EComboButton X = EComboButton::X, Y = EComboButton::Y, A = EComboButton::A, B = EComboButton::B;
	const EComboButton LT = EComboButton::LT, RT = EComboButton::RT;

	// Presses 3, rhythm 1, speed 1 (600 ms).
	FAttackDef Quick;
	Quick.Name = TEXT("Quick Strike");
	Quick.BeatMs = 600.f;
	Quick.Difficulty = 5;
	Quick.FullDamage = 28;
	Quick.PartialPct = 10.f;
	Quick.Notes = { { X, 0.f }, { X, 1.f }, { A, 2.f } };
	Attacks.Add(Quick);

	// Presses 5, rhythm 3, speed 2 (450 ms). One rest after the second press.
	FAttackDef Broken;
	Broken.Name = TEXT("Broken Beat");
	Broken.BeatMs = 450.f;
	Broken.Difficulty = 10;
	Broken.FullDamage = 54;
	Broken.PartialPct = 45.f;
	Broken.Notes = { { X, 0.f }, { Y, 1.f }, { X, 3.f }, { B, 4.f }, { RT, 5.f } };
	Attacks.Add(Broken);

	// Presses 7, rhythm 4, speed 4 (300 ms). One rest after the third press.
	FAttackDef Storm;
	Storm.Name = TEXT("Storm Chain");
	Storm.BeatMs = 300.f;
	Storm.Difficulty = 15;
	Storm.FullDamage = 72;
	Storm.PartialPct = 55.f;
	Storm.Notes = { { A, 0.f }, { A, 1.f }, { X, 2.f }, { Y, 4.f }, { B, 5.f }, { LT, 6.f }, { RT, 7.f } };
	Attacks.Add(Storm);
}

void ARhythmCombatController::BeginPlay()
{
	Super::BeginPlay();
	SetInputMode(FInputModeGameOnly());
	EnemyMode = EEnemyMode::Grunt;
	// Live Coding keeps a console variable's old default until the editor restarts, so push the new one.
	// A value typed in the console still wins over this.
	CVarRevealMs.AsVariable()->Set(650.f, ECVF_SetByCode);
	ClickSound.Reset(LoadObject<USoundBase>(nullptr, TEXT("/Engine/VREditor/Sounds/VR_click1.VR_click1")));
	if (!ClickSound.IsValid())
	{
		UE_LOG(LogTemp, Warning, TEXT("RhythmCombat: beat click sound not found, combos will be silent"));
	}
	ResetEnemy();
	UE_LOG(LogTemp, Display, TEXT("RhythmCombat: started with enemy '%s'"), *GetEnemyName());
	StatusText = TEXT("Press Start or Space to attack");
}

void ARhythmCombatController::SetupInputComponent()
{
	Super::SetupInputComponent();

	auto BindButton = [this](FKey Key, EComboButton Button)
	{
		BindKeyPress(Key, [this, Button]() { OnComboButton(Button); });
	};

	BindButton(EKeys::Gamepad_FaceButton_Left, EComboButton::X);
	BindButton(EKeys::Gamepad_FaceButton_Top, EComboButton::Y);
	BindButton(EKeys::Gamepad_FaceButton_Bottom, EComboButton::A);
	// Gamepad B is a combo press on the hero's turn and the dodge on the enemy's.
	BindKeyPress(EKeys::Gamepad_FaceButton_Right, [this]()
	{
		if (State == ERhythmState::EnemyTurn) { OnDefend(false); }
		else { OnComboButton(EComboButton::B); }
	});
	BindButton(EKeys::Gamepad_LeftTrigger, EComboButton::LT);
	BindButton(EKeys::Gamepad_RightTrigger, EComboButton::RT);

	// Keyboard: the six combo buttons sit together on Q W E R D F.
	BindButton(EKeys::Q, EComboButton::X);
	BindButton(EKeys::W, EComboButton::Y);
	BindButton(EKeys::E, EComboButton::A);
	BindButton(EKeys::R, EComboButton::B);
	BindButton(EKeys::D, EComboButton::LT);
	BindButton(EKeys::F, EComboButton::RT);

	BindKeyPress(EKeys::Gamepad_Special_Right, [this]() { OnStart(); });
	BindKeyPress(EKeys::SpaceBar, [this]() { OnStart(); });

	// Defence on the enemy's turn: S parries, A dodges.
	BindKeyPress(EKeys::Gamepad_RightShoulder, [this]() { OnDefend(true); });
	BindKeyPress(EKeys::S, [this]() { OnDefend(true); });
	BindKeyPress(EKeys::A, [this]() { OnDefend(false); });

	BindKeyPress(EKeys::Gamepad_DPad_Left, [this]() { CycleAttack(-1); });
	BindKeyPress(EKeys::Gamepad_DPad_Right, [this]() { CycleAttack(1); });
	BindKeyPress(EKeys::Left, [this]() { CycleAttack(-1); });
	BindKeyPress(EKeys::Right, [this]() { CycleAttack(1); });

	BindKeyPress(EKeys::Gamepad_Special_Left, [this]() { CycleEnemy(); });
	BindKeyPress(EKeys::Tab, [this]() { CycleEnemy(); });
	BindKeyPress(EKeys::G, [this]() { CycleEnemy(); });
	BindKeyPress(EKeys::Gamepad_LeftShoulder, [this]() { CycleEnemy(); });
}

void ARhythmCombatController::BindKeyPress(FKey Key, TFunction<void()> Handler)
{
	FInputKeyBinding Binding(FInputChord(Key), IE_Pressed);
	Binding.KeyDelegate.GetDelegateForManualSet().BindLambda([Handler]() { Handler(); });
	InputComponent->KeyBindings.Add(Binding);
}

FString ARhythmCombatController::GetEnemyName() const
{
	return GetEnemyDef(EnemyMode).Name;
}

double ARhythmCombatController::GetNoteTime(int32 Index) const
{
	return Live.IsValidIndex(Index) ? ComboStartTime + Live[Index].Offset : 0.0;
}

float ARhythmCombatController::GetPressWindowMs(int32 Index) const
{
	// An altered press gets a wider window: the player has had to react, not just keep time.
	const bool bAltered = Live.IsValidIndex(Index) && Live[Index].bAltered;
	return bAltered ? FMath::Max(HitWindowMs(), CVarAlteredWindowMs.GetValueOnGameThread()) : HitWindowMs();
}

double ARhythmCombatController::GetComboElapsed() const
{
	return bFrozen ? FrozenElapsed : FPlatformTime::Seconds() - ComboStartTime;
}

void ARhythmCombatController::ResetEnemy()
{
	const FEnemyDef Def = GetEnemyDef(EnemyMode);
	EnemyMaxHealth = FMath::Max(1, FMath::RoundToInt(Def.Health * CVarEnemyHealthScale.GetValueOnGameThread()));
	EnemyHealth = EnemyMaxHealth;
	MeterMax = FMath::Max(1, CVarMeterMax.GetValueOnGameThread());
	Meter = 0;
	Parries = Dodges = HitsTaken = 0;
	HeroMaxHealth = FMath::Max(1, CVarHeroHealth.GetValueOnGameThread());
	HeroHealth = HeroMaxHealth;
	EnemyHits.Reset();
	DefenceText.Reset();
	InterruptPool = Def.PoolMax;
	RefillTimer = 0;
	CombosUsed = 0;
	FullCombos = 0;
}

void ARhythmCombatController::CycleAttack(int32 Direction)
{
	if (IsBusy())
	{
		return;
	}
	AttackIndex = (AttackIndex + Direction + Attacks.Num()) % Attacks.Num();
	Live.Reset();
	Results.Reset();
	StatusText = TEXT("Press Start or Space to attack");
}

void ARhythmCombatController::CycleEnemy()
{
	if (IsBusy())
	{
		return;
	}
	EnemyMode = static_cast<EEnemyMode>((static_cast<int32>(EnemyMode) + 1) % static_cast<int32>(EEnemyMode::Count));
	ResetEnemy();
	Live.Reset();
	Results.Reset();
	StatusText = TEXT("Press Start or Space to attack");
	UE_LOG(LogTemp, Display, TEXT("RhythmCombat: enemy changed to '%s'"), *GetEnemyName());
}

void ARhythmCombatController::OnStart()
{
	if (IsBusy())
	{
		return;
	}
	if (IsEnemyDefeated() || IsHeroDefeated())
	{
		// Leave the win or lose screen and set up a fresh fight; the next Start attacks.
		ResetEnemy();
		Live.Reset();
		Results.Reset();
		State = ERhythmState::Idle;
		StatusText = TEXT("New fight. Press Start or Space to attack");
		UE_LOG(LogTemp, Display, TEXT("RhythmCombat: fight restarted against '%s'"), *GetEnemyName());
		return;
	}
	StartCombo();
}

void ARhythmCombatController::StartCombo()
{
	// Alteration limit by combo length: none on 1 press, 1 on 2-4, 2 on 5-7, 3 on 8+.
	const int32 Presses = GetAttack().Notes.Num();
	const int32 Cap = Presses <= 1 ? 0 : Presses <= 4 ? 1 : Presses <= 7 ? 2 : 3;

	int32 Alterations = 0;
	if (EnemyMode == EEnemyMode::Grunt)
	{
		// Spends whatever it has.
		Alterations = FMath::Min(InterruptPool, Cap);
		InterruptPool -= Alterations;
	}
	else if (EnemyMode == EEnemyMode::Trickster)
	{
		// Spends 1 or 2 charges per combo.
		Alterations = FMath::Min3(FMath::RandRange(1, 2), InterruptPool, Cap);
		InterruptPool -= Alterations;
	}
	else if (EnemyMode == EEnemyMode::Brute)
	{
		// Burns the whole pool at once; charges the combo's length does not allow are wasted.
		Alterations = FMath::Min(InterruptPool, Cap);
		InterruptPool = 0;
	}
	else if (EnemyMode == EEnemyMode::AlwaysAlter)
	{
		Alterations = Cap;
	}

	BuildLiveNotes(Alterations);
	for (int32 i = 0; i < Live.Num(); ++i)
	{
		if (Live[i].bAltered)
		{
			UE_LOG(LogTemp, Display, TEXT("RhythmCombat: press %d altered, button %d -> %d, shift %.0f ms"),
				i + 1, static_cast<int32>(Live[i].OrigButton), static_cast<int32>(Live[i].Button),
				(Live[i].Offset - Live[i].OrigOffset) * 1000.0);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("RhythmCombat: combo '%s' vs '%s', %d alteration(s), pool now %d"),
		*GetAttack().Name, *GetEnemyName(), Alterations, InterruptPool);
	LastClickBeat = MIN_int32;
	bFrozen = false;

	State = ERhythmState::Playing;
	ComboStartTime = FPlatformTime::Seconds();
	NextNote = 0;
	ComboDamage = 0;
	Results.Reset();
	Results.SetNum(Live.Num());
	EnemyHits.Reset();
	DefenceText.Reset();
	StatusText = GetAttack().Name;
}

void ARhythmCombatController::BuildLiveNotes(int32 Alterations)
{
	const FAttackDef& Attack = GetAttack();
	const double BeatSec = Attack.BeatMs / 1000.0;
	const double LeadSec = LeadInMs() / 1000.0;
	const double RevealSec = FMath::Max(0.f, CVarRevealMs.GetValueOnGameThread()) / 1000.0;
	const double ShiftSec = CVarShiftBeats.GetValueOnGameThread() * BeatSec;
	// A slow-down must always be longer than the freeze, so the two cannot be mistaken for each other.
	const double FreezeSec = FMath::Max(0.f, CVarFreezeMs.GetValueOnGameThread()) / 1000.0;
	const double DelaySec = FMath::Max(ShiftSec, FreezeSec * FMath::Max(1.f, CVarDelayOverFreeze.GetValueOnGameThread()));

	TArray<FLiveNote> Base;
	for (const FComboNote& Note : Attack.Notes)
	{
		FLiveNote L;
		L.OrigButton = L.Button = Note.Button;
		L.OrigOffset = L.Offset = LeadSec + Note.Beat * BeatSec;
		Base.Add(L);
	}

	Alterations = FMath::Clamp(Alterations, 0, Base.Num());

	// Try random alterations until the presses stay in order with room between them.
	// On the last attempt only button swaps are used, which always fit.
	const int32 MaxAttempts = 20;
	for (int32 Attempt = 0; Attempt < MaxAttempts; ++Attempt)
	{
		Live = Base;
		const bool bSwapsOnly = Attempt == MaxAttempts - 1;

		TArray<int32> Indices;
		while (Indices.Num() < Alterations)
		{
			Indices.AddUnique(FMath::RandRange(0, Live.Num() - 1));
		}

		for (int32 Index : Indices)
		{
			FLiveNote& L = Live[Index];
			L.bAltered = true;
			const int32 Type = bSwapsOnly ? 2 : FMath::RandRange(0, 2);
			if (Type == 0)
			{
				L.Offset -= ShiftSec; // sped up
			}
			else if (Type == 1)
			{
				L.Offset += DelaySec; // slowed down
			}
			else
			{
				const int32 Step = FMath::RandRange(1, 5);
				L.Button = static_cast<EComboButton>((static_cast<int32>(L.OrigButton) + Step) % 6);
			}
			L.RevealOffset = FMath::Min(L.OrigOffset, L.Offset) - RevealSec;
		}

		bool bValid = true;
		for (int32 i = 0; i < Live.Num() && bValid; ++i)
		{
			if (Live[i].bAltered && Live[i].RevealOffset < 0.2)
			{
				bValid = false;
			}
			if (i > 0 && Live[i].Offset - Live[i - 1].Offset < 0.45 * BeatSec)
			{
				bValid = false;
			}
		}
		if (bValid || bSwapsOnly)
		{
			break;
		}
	}
}

void ARhythmCombatController::OnComboButton(EComboButton Button)
{
	// A press during a freeze is judged like any other, so a panic press ends the combo as too early.
	if (State != ERhythmState::Playing || !Live.IsValidIndex(NextNote))
	{
		return;
	}

	const float ErrorMs = static_cast<float>((GetComboElapsed() - Live[NextNote].Offset) * 1000.0) - CVarInputOffsetMs.GetValueOnGameThread();
	Results[NextNote].ErrorMs = ErrorMs;
	Results[NextNote].bJudged = true;

	if (Button != Live[NextNote].Button)
	{
		FinishCombo(false, TEXT("Wrong button"));
		return;
	}
	if (FMath::Abs(ErrorMs) > GetPressWindowMs(NextNote))
	{
		FinishCombo(false, ErrorMs < 0.f
			? FString::Printf(TEXT("Too early by %d ms"), FMath::RoundToInt(-ErrorMs))
			: FString::Printf(TEXT("Too late by %d ms"), FMath::RoundToInt(ErrorMs)));
		return;
	}

	Results[NextNote].bHit = true;
	Meter = FMath::Min(MeterMax, Meter + CVarMeterPerHit.GetValueOnGameThread());
	++NextNote;
	const int32 Before = ComboDamage;
	ComboDamage = GetAttack().DamageFor(NextNote);

	if (NextNote >= Live.Num())
	{
		Meter = FMath::Min(MeterMax, Meter + CVarMeterFullCombo.GetValueOnGameThread());
		FinishCombo(true, FString::Printf(TEXT("Full combo! Final hit +%d"), ComboDamage - Before));
	}
}

void ARhythmCombatController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// Freeze: when a button swap is revealed, the whole combo stops briefly so the player can adjust.
	if (State == ERhythmState::Playing)
	{
		const double Now = FPlatformTime::Seconds();
		if (bFrozen)
		{
			if (Now >= FreezeEnd)
			{
				// Resume from where the clock stopped.
				ComboStartTime = Now - FrozenElapsed;
				bFrozen = false;
			}
		}
		else
		{
			const double FreezeSec = FMath::Max(0.f, CVarFreezeMs.GetValueOnGameThread()) / 1000.0;
			const bool bShiftsToo = CVarFreezeOnShift.GetValueOnGameThread() != 0;
			const double Elapsed = Now - ComboStartTime;
			// Only the press the player has to make next can freeze the combo. If an earlier press is
			// still due when the swap is revealed, the freeze waits until that press has been made.
			if (Live.IsValidIndex(NextNote) && FreezeSec > 0.0)
			{
				FLiveNote& L = Live[NextNote];
				const bool bSwap = L.Button != L.OrigButton;
				if (L.bAltered && !L.bFreezeDone && (bSwap || bShiftsToo) && Elapsed >= L.RevealOffset)
				{
					L.bFreezeDone = true;
					bFrozen = true;
					FrozenElapsed = Elapsed;
					FreezeEnd = Now + FreezeSec;
				}
			}
		}
	}

	// Beat click: one on every beat of the combo as written, counting in through the lead-in.
	// An altered press therefore falls off the click.
	if (State == ERhythmState::Playing && ClickSound.IsValid() && CVarBeatClick.GetValueOnGameThread() != 0)
	{
		const FAttackDef& Attack = GetAttack();
		const double BeatSec = Attack.BeatMs / 1000.0;
		const double SinceFirst = GetComboElapsed() - LeadInMs() / 1000.0;
		const int32 Beat = FMath::FloorToInt32(SinceFirst / BeatSec);
		const int32 LastBeat = Attack.Notes.Num() > 0 ? FMath::RoundToInt32(Attack.Notes.Last().Beat) : 0;
		if (Beat != LastClickBeat && Beat <= LastBeat)
		{
			// Skip the partial beat at the very start of the lead-in.
			if (LastClickBeat != MIN_int32)
			{
				UGameplayStatics::PlaySound2D(this, ClickSound.Get(), 0.6f, Beat >= 0 ? 1.f : 0.75f);
			}
			LastClickBeat = Beat;
		}
	}

	if (State == ERhythmState::Playing && Live.IsValidIndex(NextNote))
	{
		const double LateBy = (GetComboElapsed() - Live[NextNote].Offset) * 1000.0 - CVarInputOffsetMs.GetValueOnGameThread();
		if (LateBy > GetPressWindowMs(NextNote))
		{
			Results[NextNote].ErrorMs = static_cast<float>(LateBy);
			Results[NextNote].bJudged = true;
			FinishCombo(false, TEXT("Missed: no press in time"));
		}
	}
	else if (State == ERhythmState::EnemyTurn && EnemyHits.IsValidIndex(NextHit))
	{
		const double LateBy = (FPlatformTime::Seconds() - (EnemyTurnStart + EnemyHits[NextHit].HitOffset)) * 1000.0 - CVarInputOffsetMs.GetValueOnGameThread();
		if (LateBy > DodgeWindowMs())
		{
			ResolveHit(EDefenceOutcome::Taken, TEXT("No defence"));
		}
	}
}

void ARhythmCombatController::BeginEnemyTurn()
{
	State = ERhythmState::EnemyTurn;
	EnemyTurnStart = FPlatformTime::Seconds();
	NextHit = 0;
	EnemyHits.Reset();
	DefenceText = TEXT("Enemy attack!");

	// combat.EnemyTravelMs is the Grunt's travel time; the other attacks scale with it.
	const double Speed = EnemyTravelMs() / 500.0;
	const float DamageScale = CVarEnemyDamageScale.GetValueOnGameThread();
	auto AddHit = [this, Speed, DamageScale](double Launch, double TravelMs, int32 Damage)
	{
		FEnemyHit Hit;
		Hit.LaunchOffset = Launch;
		Hit.TravelSec = TravelMs * Speed / 1000.0;
		Hit.HitOffset = Launch + Hit.TravelSec;
		Hit.Damage = FMath::Max(1, FMath::RoundToInt(Damage * DamageScale));
		EnemyHits.Add(Hit);
	};

	// Wind-up lengths vary so they cannot be counted.
	if (EnemyMode == EEnemyMode::Trickster)
	{
		// Two quick jabs, a pause, then a third: 3, 3, 2.
		const double First = 1.0 + FMath::FRandRange(0.5, 1.5);
		AddHit(First, 400.0, 3);
		AddHit(First + 0.4, 400.0, 3);
		AddHit(First + 0.4 + FMath::FRandRange(0.8, 1.3), 400.0, 2);
	}
	else if (EnemyMode == EEnemyMode::Brute)
	{
		// A slow overhead, then a fast follow-up: 7, 8.
		const double First = 1.0 + FMath::FRandRange(1.0, 2.0);
		AddHit(First, 900.0, 7);
		AddHit(EnemyHits[0].HitOffset + FMath::FRandRange(0.05, 0.25), 300.0, 8);
	}
	else
	{
		// Grunt: one heavy swing after a long wind-up.
		AddHit(1.0 + FMath::FRandRange(1.0, 2.2), 500.0, 12);
	}
}

void ARhythmCombatController::OnDefend(bool bParry)
{
	if (State != ERhythmState::EnemyTurn || !EnemyHits.IsValidIndex(NextHit))
	{
		return;
	}

	// A press before the hit has launched is ignored, so a leftover press from the combo costs nothing.
	// Once it is on its way, a mistimed press takes the hit in full.
	if (FPlatformTime::Seconds() < EnemyTurnStart + EnemyHits[NextHit].LaunchOffset)
	{
		return;
	}

	const float ErrorMs = static_cast<float>((FPlatformTime::Seconds() - (EnemyTurnStart + EnemyHits[NextHit].HitOffset)) * 1000.0) - CVarInputOffsetMs.GetValueOnGameThread();
	const float Window = bParry ? ParryWindowMs() : DodgeWindowMs();
	const TCHAR* Verb = bParry ? TEXT("Parry") : TEXT("Dodge");
	const int32 Ms = FMath::RoundToInt(FMath::Abs(ErrorMs));

	if (FMath::Abs(ErrorMs) <= Window)
	{
		ResolveHit(bParry ? EDefenceOutcome::Parried : EDefenceOutcome::Dodged,
			FString::Printf(TEXT("%s (%s%d ms)"), bParry ? TEXT("Parried") : TEXT("Dodged"), ErrorMs < 0.f ? TEXT("-") : TEXT("+"), Ms));
	}
	else
	{
		ResolveHit(EDefenceOutcome::Taken,
			FString::Printf(TEXT("%s too %s by %d ms"), Verb, ErrorMs < 0.f ? TEXT("early") : TEXT("late"), Ms));
	}
}

void ARhythmCombatController::ResolveHit(EDefenceOutcome Outcome, const FString& Detail)
{
	FEnemyHit& Hit = EnemyHits[NextHit];
	Hit.Outcome = Outcome;
	if (Outcome == EDefenceOutcome::Taken)
	{
		HeroHealth = FMath::Max(0, HeroHealth - Hit.Damage);
		++HitsTaken;
		DefenceText = FString::Printf(TEXT("%s  -  took %d damage"), *Detail, Hit.Damage);
	}
	else
	{
		++(Outcome == EDefenceOutcome::Parried ? Parries : Dodges);
		DefenceText = Detail;
	}
	UE_LOG(LogTemp, Display, TEXT("RhythmCombat: enemy hit %d of %d: %s"), NextHit + 1, EnemyHits.Num(), *DefenceText);

	++NextHit;
	if (NextHit >= EnemyHits.Num() || IsHeroDefeated())
	{
		FinishEnemyTurn();
	}
}

void ARhythmCombatController::FinishEnemyTurn()
{
	State = ERhythmState::Result;

	bool bAllParried = EnemyHits.Num() > 0;
	for (const FEnemyHit& Hit : EnemyHits)
	{
		bAllParried &= Hit.Outcome == EDefenceOutcome::Parried;
	}
	if (bAllParried)
	{
		// Per-hit counter damage, capped so multi-hit attacks are not worth far more than single ones.
		const int32 Cap = CVarCounterCap.GetValueOnGameThread();
		int32 Counter = CVarCounterDamage.GetValueOnGameThread() * EnemyHits.Num();
		if (Cap > 0)
		{
			Counter = FMath::Min(Counter, Cap);
		}
		EnemyHealth = FMath::Max(0, EnemyHealth - Counter);
		DefenceText += FString::Printf(TEXT("  -  Counterattack for %d"), Counter);
	}

	if (IsHeroDefeated() || IsEnemyDefeated())
	{
		UE_LOG(LogTemp, Display, TEXT("RhythmCombat: fight over vs '%s': %s, %d combos (%d full), hero %d/%d, parried %d, dodged %d, taken %d, meter %d"),
			*GetEnemyName(), IsHeroDefeated() ? TEXT("LOST") : TEXT("WON"), CombosUsed, FullCombos,
			HeroHealth, HeroMaxHealth, Parries, Dodges, HitsTaken, Meter);
	}
}

void ARhythmCombatController::FinishCombo(bool bFull, const FString& Reason)
{
	State = ERhythmState::Result;
	bFrozen = false;
	EnemyHealth = FMath::Max(0, EnemyHealth - ComboDamage);
	++CombosUsed;
	if (bFull)
	{
		++FullCombos;
	}

	// Refill rules. The turn a pool is emptied counts as the first turn of the wait.
	if (EnemyMode == EEnemyMode::Trickster)
	{
		// One charge back every turn.
		InterruptPool = FMath::Min(3, InterruptPool + 1);
	}
	else if (InterruptPool == 0 && (EnemyMode == EEnemyMode::Grunt || EnemyMode == EEnemyMode::Brute))
	{
		// Grunt: one charge every two turns. Brute: three turns empty, then the whole pool.
		const bool bBrute = EnemyMode == EEnemyMode::Brute;
		if (++RefillTimer >= (bBrute ? 4 : 2))
		{
			InterruptPool = bBrute ? 3 : 1;
			RefillTimer = 0;
		}
	}

	StatusText = FString::Printf(TEXT("%s  -  %d damage"), *Reason, ComboDamage);
	{
		// Timing of every judged press, so a playtest can be read back from the log.
		FString Presses;
		for (const FNoteResult& R : Results)
		{
			if (R.bJudged)
			{
				Presses += FString::Printf(TEXT(" %s%+d"), R.bHit ? TEXT("") : TEXT("MISS"), FMath::RoundToInt(R.ErrorMs));
			}
		}
		UE_LOG(LogTemp, Display, TEXT("RhythmCombat: combo result '%s': %d of %d presses landed, %d damage, enemy %d/%d, meter %d. %s. Press errors ms:%s"),
			*GetAttack().Name, NextNote, Live.Num(), ComboDamage, EnemyHealth, EnemyMaxHealth, Meter, *Reason, *Presses);
	}
	if (IsEnemyDefeated())
	{
		UE_LOG(LogTemp, Display, TEXT("RhythmCombat: fight over vs '%s': WON, %d combos (%d full), hero %d/%d, parried %d, dodged %d, taken %d, meter %d"),
			*GetEnemyName(), CombosUsed, FullCombos, HeroHealth, HeroMaxHealth, Parries, Dodges, HitsTaken, Meter);
	}
	else if (GetEnemyDef(EnemyMode).bAttacks)
	{
		BeginEnemyTurn();
	}
}
