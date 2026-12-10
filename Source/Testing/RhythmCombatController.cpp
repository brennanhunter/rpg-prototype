#include "RhythmCombatController.h"

#include "Components/InputComponent.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ConfigCacheIni.h"
#include "RhythmCombatStage.h"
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
static TAutoConsoleVariable<float> CVarLateGraceMs(
	TEXT("combat.LateGraceMs"), 250.f,
	TEXT("After an enemy hit is taken, a defence press this soon afterwards is ignored instead of being judged as an early press on the next hit."));
static TAutoConsoleVariable<int32> CVarSpacing(
	TEXT("combat.Spacing"), 1,
	TEXT("1 = distance is in play: moving, reach, fleeing. 0 = the fight ignores distance."));
static TAutoConsoleVariable<int32> CVarStartDistance(
	TEXT("combat.StartDistance"), 3,
	TEXT("Squares between the hero and the enemy when a fight starts (1 to 6)."));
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
		int32 Reach;         // furthest distance its attacks can hit from
		float RetreatChance; // chance each turn that it backs away instead of acting
		int32 RetreatStep;   // squares it covers when it backs away
		float FleeChance;    // chance it flees once its own retreat reaches the distance limit
		int32 BaseXP;
	};

	// Test values from the GDD "Stats, Damage and Balance", "Enemy Design" and "Spacing and Range" pages.
	FEnemyDef GetEnemyDef(EEnemyMode Mode)
	{
		switch (Mode)
		{
		case EEnemyMode::Grunt: return { TEXT("Grunt"), 150, 1, true, 2, 0.f, 1, 0.f, 20 };
		case EEnemyMode::Trickster: return { TEXT("Trickster"), 90, 3, true, 5, 0.3f, 2, 0.7f, 30 };
		case EEnemyMode::Brute: return { TEXT("Brute"), 220, 3, true, 1, 0.f, 1, 0.f, 50 };
		case EEnemyMode::AlwaysAlter: return { TEXT("Practice: alters every combo, never attacks"), 150, 0, false, 6, 0.f, 1, 0.f, 0 };
		default: return { TEXT("Dummy: never alters, never attacks"), 150, 0, false, 6, 0.f, 1, 0.f, 0 };
		}
	}
}

bool ARhythmCombatController::SpacingOn() { return CVarSpacing.GetValueOnGameThread() != 0; }
int32 ARhythmCombatController::GetEnemyReach() const { return GetEnemyDef(EnemyMode).Reach; }

bool ARhythmCombatController::KeyboardLabels() { return CVarKeyboardLabels.GetValueOnGameThread() != 0; }
bool ARhythmCombatController::ShowPool() { return CVarShowPool.GetValueOnGameThread() != 0; }

float ARhythmCombatController::InputOffsetMs() { return CVarInputOffsetMs.GetValueOnGameThread(); }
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
	Quick.Reach = 2;
	Quick.Notes = { { X, 0.f }, { X, 1.f }, { A, 2.f } };
	Attacks.Add(Quick);

	// Presses 5, rhythm 3, speed 2 (450 ms). One rest after the second press.
	FAttackDef Broken;
	Broken.Name = TEXT("Broken Beat");
	Broken.BeatMs = 450.f;
	Broken.Difficulty = 10;
	Broken.FullDamage = 54;
	Broken.PartialPct = 45.f;
	Broken.Reach = 3;
	Broken.CloseAtPress = 3; // a lunge: landing the third press carries the hero one square in
	Broken.Notes = { { X, 0.f }, { Y, 1.f }, { X, 3.f }, { B, 4.f }, { RT, 5.f } };
	Attacks.Add(Broken);

	// Presses 7, rhythm 4, speed 4 (300 ms). One rest after the third press.
	FAttackDef Storm;
	Storm.Name = TEXT("Storm Chain");
	Storm.BeatMs = 300.f;
	Storm.Difficulty = 15;
	Storm.FullDamage = 72;
	Storm.PartialPct = 55.f;
	Storm.Reach = 1;
	Storm.Notes = { { A, 0.f }, { A, 1.f }, { X, 2.f }, { Y, 4.f }, { B, 5.f }, { LT, 6.f }, { RT, 7.f } };
	Attacks.Add(Storm);

	// Timing test: 16 identical presses on a steady beat. The first 4 let the player find the beat.
	CalibAttack.Name = TEXT("Timing test");
	CalibAttack.BeatMs = 500.f;
	for (int32 i = 0; i < 16; ++i)
	{
		CalibAttack.Notes.Add({ X, static_cast<float>(i) });
	}
}

void ARhythmCombatController::BeginPlay()
{
	Super::BeginPlay();
	SetInputMode(FInputModeGameOnly());
	EnemyMode = EEnemyMode::Grunt;
	// Live Coding keeps a console variable's old default until the editor restarts, so push the new one.
	// A value typed in the console still wins over this.
	CVarRevealMs.AsVariable()->Set(650.f, ECVF_SetByCode);
	// A delay measured by an earlier timing test replaces the default guess.
	float SavedOffset = 0.f;
	if (GConfig && GConfig->GetFloat(TEXT("RhythmCombat"), TEXT("InputOffsetMs"), SavedOffset, GGameUserSettingsIni))
	{
		CVarInputOffsetMs.AsVariable()->Set(SavedOffset, ECVF_SetByCode);
		UE_LOG(LogTemp, Display, TEXT("RhythmCombat: using saved timing allowance of %.0f ms"), SavedOffset);
	}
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

	// Moving: up steps toward the enemy, down steps away.
	BindKeyPress(EKeys::Up, [this]() { OnMove(-1); });
	BindKeyPress(EKeys::Down, [this]() { OnMove(1); });
	BindKeyPress(EKeys::Gamepad_DPad_Up, [this]() { OnMove(-1); });
	BindKeyPress(EKeys::Gamepad_DPad_Down, [this]() { OnMove(1); });

	BindKeyPress(EKeys::C, [this]() { StartCalibration(); });
	BindKeyPress(EKeys::Gamepad_RightThumbstick, [this]() { StartCalibration(); });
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
	Distance = FMath::Clamp(CVarStartDistance.GetValueOnGameThread(), 1, MaxDistance);
	Turns = 0;
	XPEarned = 0;
	bEnemyFled = bHeroFled = bFleeOffered = false;
}

void ARhythmCombatController::CycleAttack(int32 Direction)
{
	if (IsBusy())
	{
		return;
	}
	bCalibrating = false;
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
	bCalibrating = false;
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
	if (bCalibrating)
	{
		// Leave the timing test's result; the next Start attacks.
		bCalibrating = false;
		Live.Reset();
		Results.Reset();
		StatusText = TEXT("Press Start or Space to attack");
		return;
	}
	if (IsFightOver())
	{
		// Leave the end-of-fight screen and set up a fresh fight; the next Start attacks.
		ResetEnemy();
		Live.Reset();
		Results.Reset();
		State = ERhythmState::Idle;
		StatusText = TEXT("New fight. Press Start or Space to attack");
		UE_LOG(LogTemp, Display, TEXT("RhythmCombat: fight restarted against '%s'"), *GetEnemyName());
		return;
	}
	if (SpacingOn() && Distance > GetAttack().Reach)
	{
		StatusText = FString::Printf(TEXT("Out of reach: %s needs distance %d or less, you are at %d. Up arrow steps closer"),
			*GetAttack().Name, GetAttack().Reach, Distance);
		return;
	}
	bFleeOffered = false;
	StartCombo();
}

void ARhythmCombatController::OnMove(int32 Direction)
{
	if (IsBusy() || bCalibrating || IsFightOver() || !SpacingOn())
	{
		return;
	}
	Live.Reset();
	Results.Reset();
	DefenceText.Reset();
	State = ERhythmState::Result;

	if (Direction > 0 && Distance >= MaxDistance)
	{
		// Already at the limit: one more step away is the decision to flee.
		bHeroFled = true;
		AwardXP(false);
		StatusText = TEXT("You fled");
		LogFightOver(TEXT("HERO FLED"));
		return;
	}
	if (Direction < 0 && Distance <= 1)
	{
		StatusText = TEXT("Already next to the enemy");
		return;
	}

	Distance += Direction > 0 ? 1 : -1;
	++Turns;
	bFleeOffered = false;
	UE_LOG(LogTemp, Display, TEXT("RhythmCombat: hero steps %s, distance now %d"), Direction > 0 ? TEXT("back") : TEXT("closer"), Distance);

	if (Direction > 0 && Distance >= MaxDistance)
	{
		// The side moving away decides whether to flee, so the enemy does not act until the hero has chosen.
		bFleeOffered = true;
		StatusText = TEXT("Distance 6. Down arrow again: flee the fight. Up arrow: step back in");
		return;
	}
	StatusText = FString::Printf(TEXT("You step %s. Distance %d"), Direction > 0 ? TEXT("back") : TEXT("closer"), Distance);
	EnemyAct();
}

void ARhythmCombatController::EnemyAct()
{
	const FEnemyDef Def = GetEnemyDef(EnemyMode);
	if (!Def.bAttacks)
	{
		return;
	}
	if (!SpacingOn())
	{
		BeginEnemyTurn();
		return;
	}

	// An enemy that likes to run backs away some turns instead of acting.
	if (Def.RetreatChance > 0.f && Distance < MaxDistance && FMath::FRand() < Def.RetreatChance)
	{
		// A runner covers more ground than a chaser's single step, or it could never get away.
		Distance = FMath::Min(MaxDistance, Distance + FMath::Max(1, Def.RetreatStep));
		UE_LOG(LogTemp, Display, TEXT("RhythmCombat: enemy '%s' backs away, distance now %d"), Def.Name, Distance);
		if (Distance >= MaxDistance)
		{
			// It was the one moving away, so the choice to flee is its own.
			if (FMath::FRand() < Def.FleeChance)
			{
				bEnemyFled = true;
				AwardXP(false);
				DefenceText = FString::Printf(TEXT("%s reaches 6 squares and flees"), Def.Name);
				LogFightOver(TEXT("ENEMY FLED"));
				return;
			}
			DefenceText = FString::Printf(TEXT("%s backs away to 6 squares but stays in the fight"), Def.Name);
			return;
		}
		DefenceText = FString::Printf(TEXT("%s backs away. Distance %d"), Def.Name, Distance);
		return;
	}

	// Out of reach: it spends the turn closing in.
	if (Distance > Def.Reach)
	{
		--Distance;
		DefenceText = FString::Printf(TEXT("%s closes in. Distance %d"), Def.Name, Distance);
		UE_LOG(LogTemp, Display, TEXT("RhythmCombat: enemy '%s' closes in, distance now %d"), Def.Name, Distance);
		return;
	}

	BeginEnemyTurn();
}

void ARhythmCombatController::AwardXP(bool bKilled)
{
	// A kill pays in full. If either side flees, experience depends on the enemy's difficulty, how much
	// of its health was removed and how long the fight went on (full length credit at 10 turns).
	const int32 Base = GetEnemyDef(EnemyMode).BaseXP;
	if (bKilled)
	{
		XPEarned = Base;
		return;
	}
	const float DamageShare = static_cast<float>(EnemyMaxHealth - EnemyHealth) / FMath::Max(1, EnemyMaxHealth);
	const float LengthShare = 0.5f + 0.05f * FMath::Min(Turns, 10);
	XPEarned = FMath::RoundToInt(Base * DamageShare * LengthShare);
}

void ARhythmCombatController::LogFightOver(const TCHAR* Outcome)
{
	UE_LOG(LogTemp, Display, TEXT("RhythmCombat: fight over vs '%s': %s, %d combos (%d full), hero %d/%d, parried %d, dodged %d, taken %d, meter %d, turns %d, distance %d, enemy %d/%d, xp %d"),
		*GetEnemyName(), Outcome, CombosUsed, FullCombos, HeroHealth, HeroMaxHealth, Parries, Dodges, HitsTaken, Meter,
		Turns, Distance, EnemyHealth, EnemyMaxHealth, XPEarned);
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
		// Spends as much as the combo's length allows and keeps the rest. Once empty it stays empty for
		// three turns, then the whole pool returns. (Burning the whole pool is reserved for a special enemy.)
		Alterations = FMath::Min(InterruptPool, Cap);
		InterruptPool -= Alterations;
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
	if (State != ERhythmState::Playing)
	{
		return;
	}

	if (bCalibrating)
	{
		// Any button counts. Each tap is matched to the nearest beat and its raw error kept, with no
		// allowance taken off, because the allowance is what is being measured.
		const double Elapsed = GetComboElapsed();
		int32 Best = INDEX_NONE;
		double BestAbs = 0.25; // a tap further than this from every beat is ignored
		for (int32 i = 0; i < Live.Num(); ++i)
		{
			const double Abs = FMath::Abs(Elapsed - Live[i].Offset);
			if (Abs < BestAbs && !Results[i].bJudged)
			{
				BestAbs = Abs;
				Best = i;
			}
		}
		if (Best != INDEX_NONE)
		{
			Results[Best].ErrorMs = static_cast<float>((Elapsed - Live[Best].Offset) * 1000.0);
			Results[Best].bJudged = true;
			Results[Best].bHit = true;
			NextNote = FMath::Max(NextNote, Best + 1);
		}
		return;
	}

	if (!Live.IsValidIndex(NextNote))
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

	// A combo that closes ground does so the moment the right press lands, even if a later press fails.
	if (SpacingOn() && GetAttack().CloseAtPress == NextNote && Distance > 1)
	{
		--Distance;
		UE_LOG(LogTemp, Display, TEXT("RhythmCombat: combo closes ground at press %d, distance now %d"), NextNote, Distance);
	}

	if (NextNote >= Live.Num())
	{
		Meter = FMath::Min(MeterMax, Meter + CVarMeterFullCombo.GetValueOnGameThread());
		FinishCombo(true, FString::Printf(TEXT("Full combo! Final hit +%d"), ComboDamage - Before));
	}
}

void ARhythmCombatController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	RhythmCombatStage::Update(*this, DeltaSeconds);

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

	if (State == ERhythmState::Playing && bCalibrating)
	{
		// Nothing is missed in the timing test: beats the player skipped just scroll past.
		const double Elapsed = GetComboElapsed();
		while (Live.IsValidIndex(NextNote) && Elapsed - Live[NextNote].Offset > 0.25)
		{
			++NextNote;
		}
		if (Live.Num() == 0 || Elapsed > Live.Last().Offset + 0.4)
		{
			FinishCalibration();
		}
	}
	else if (State == ERhythmState::Playing && Live.IsValidIndex(NextNote))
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

	// Each enemy has three attacks and picks one at random every turn, repeats allowed. Within an enemy
	// every attack does the same total damage, so the choice changes the timing to read, not the threat.
	// Wind-up lengths vary so they cannot be counted.
	const int32 Pick = FMath::RandRange(0, 2);
	const TCHAR* AttackName = TEXT("");
	if (EnemyMode == EEnemyMode::Trickster)
	{
		const double First = 1.0 + FMath::FRandRange(0.5, 1.5);
		if (Pick == 0)
		{
			// Two quick jabs, a pause, then a third: 3, 3, 2.
			AttackName = TEXT("Flurry");
			AddHit(First, 400.0, 3);
			AddHit(First + 0.4, 400.0, 3);
			AddHit(First + 0.4 + FMath::FRandRange(0.8, 1.3), 400.0, 2);
		}
		else if (Pick == 1)
		{
			// One jab, a pause, then two quick ones: 2, 3, 3.
			AttackName = TEXT("Stutter");
			const double Second = First + FMath::FRandRange(0.8, 1.3);
			AddHit(First, 400.0, 2);
			AddHit(Second, 400.0, 3);
			AddHit(Second + 0.4, 400.0, 3);
		}
		else
		{
			// Four even jabs; the gap is the same within the attack but differs from one use to the next.
			AttackName = TEXT("Fan");
			const double Gap = FMath::FRandRange(0.45, 0.7);
			for (int32 i = 0; i < 4; ++i)
			{
				AddHit(First + Gap * i, 400.0, 2);
			}
		}
	}
	else if (EnemyMode == EEnemyMode::Brute)
	{
		const double First = 1.0 + FMath::FRandRange(1.0, 2.0);
		if (Pick == 0)
		{
			// A slow overhead, then a fast follow-up: 7, 8.
			AttackName = TEXT("Overhead");
			AddHit(First, 900.0, 7);
			AddHit(EnemyHits[0].HitOffset + FMath::FRandRange(0.05, 0.25), 300.0, 8);
		}
		else if (Pick == 1)
		{
			// One very slow, very heavy hit: 15.
			AttackName = TEXT("Slam");
			AddHit(First, 1200.0, 15);
		}
		else
		{
			// A fast hit first, then a slow one: 8, 7.
			AttackName = TEXT("Rush");
			AddHit(First, 300.0, 8);
			AddHit(EnemyHits[0].HitOffset + FMath::FRandRange(0.0, 0.2), 900.0, 7);
		}
	}
	else
	{
		const double First = 1.0 + FMath::FRandRange(1.0, 2.2);
		if (Pick == 0)
		{
			// One heavy swing after a long wind-up: 12.
			AttackName = TEXT("Heavy Swing");
			AddHit(First, 500.0, 12);
		}
		else if (Pick == 1)
		{
			// Two medium hits 0.7 seconds apart: 6, 6.
			AttackName = TEXT("Double Chop");
			AddHit(First, 500.0, 6);
			AddHit(First + 0.7, 500.0, 6);
		}
		else
		{
			// A longer wind-up, then one fast hit: 12.
			AttackName = TEXT("Lunge");
			AddHit(First + FMath::FRandRange(0.3, 0.8), 300.0, 12);
		}
	}

	DefenceText = FString::Printf(TEXT("%s: %s"), GetEnemyDef(EnemyMode).Name, AttackName);
	UE_LOG(LogTemp, Display, TEXT("RhythmCombat: enemy attack '%s' by '%s', %d hit(s)"), AttackName, *GetEnemyName(), EnemyHits.Num());
}

void ARhythmCombatController::StartCalibration()
{
	if (IsBusy())
	{
		return;
	}
	bCalibrating = true;
	BuildLiveNotes(0);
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
	StatusText = TEXT("Timing test: tap any combo key on every beat");
	UE_LOG(LogTemp, Display, TEXT("RhythmCombat: timing test started"));
}

void ARhythmCombatController::FinishCalibration()
{
	State = ERhythmState::Result;
	bFrozen = false;

	// The first 4 beats are warm-up. From the rest, drop taps far from the median, then average.
	TArray<float> Errors;
	for (int32 i = 4; i < Results.Num(); ++i)
	{
		if (Results[i].bJudged)
		{
			Errors.Add(Results[i].ErrorMs);
		}
	}
	const float Old = CVarInputOffsetMs.GetValueOnGameThread();
	if (Errors.Num() < 6)
	{
		StatusText = FString::Printf(TEXT("Timing test: only %d of 12 counted taps. Allowance left at %d ms. Press C to try again"),
			Errors.Num(), FMath::RoundToInt(Old));
		UE_LOG(LogTemp, Display, TEXT("RhythmCombat: timing test abandoned, %d counted taps"), Errors.Num());
		return;
	}

	Errors.Sort();
	const float Median = Errors[Errors.Num() / 2];
	float Sum = 0.f, MinKept = 0.f, MaxKept = 0.f;
	int32 Kept = 0;
	for (float E : Errors)
	{
		if (FMath::Abs(E - Median) <= 80.f)
		{
			MinKept = Kept == 0 ? E : FMath::Min(MinKept, E);
			MaxKept = Kept == 0 ? E : FMath::Max(MaxKept, E);
			Sum += E;
			++Kept;
		}
	}
	const float Mean = Sum / FMath::Max(1, Kept);
	const float NewOffset = FMath::Clamp(static_cast<float>(FMath::RoundToInt(Mean)), -50.f, 150.f);

	// Set at console priority so it also replaces a value typed into the console earlier.
	CVarInputOffsetMs.AsVariable()->Set(NewOffset, ECVF_SetByConsole);
	if (GConfig)
	{
		GConfig->SetFloat(TEXT("RhythmCombat"), TEXT("InputOffsetMs"), NewOffset, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}

	StatusText = FString::Printf(TEXT("Timing test: your taps land %+d ms from the beat (%d taps, from %+d to %+d). Allowance set to %d ms, was %d"),
		FMath::RoundToInt(Mean), Kept, FMath::RoundToInt(MinKept), FMath::RoundToInt(MaxKept),
		FMath::RoundToInt(NewOffset), FMath::RoundToInt(Old));
	UE_LOG(LogTemp, Display, TEXT("RhythmCombat: timing test result: mean %+.0f ms over %d taps (range %+.0f to %+.0f, %d dropped), allowance %.0f -> %.0f ms"),
		Mean, Kept, MinKept, MaxKept, Errors.Num() - Kept, Old, NewOffset);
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

	// A press that is too early for this hit, made just after the previous hit was taken, was aimed at
	// that previous hit. It has already cost one hit, so it is ignored instead of costing this one too.
	if (ErrorMs < -Window && NextHit > 0 && EnemyHits[NextHit - 1].Outcome == EDefenceOutcome::Taken)
	{
		const float SincePrevMs = static_cast<float>((FPlatformTime::Seconds() - (EnemyTurnStart + EnemyHits[NextHit - 1].HitOffset)) * 1000.0) - CVarInputOffsetMs.GetValueOnGameThread();
		const bool bSoonAfter = SincePrevMs < DodgeWindowMs() + FMath::Max(0.f, CVarLateGraceMs.GetValueOnGameThread());
		const bool bCloserToPrev = FMath::Abs(SincePrevMs) < FMath::Abs(ErrorMs);
		if (bSoonAfter || bCloserToPrev)
		{
			UE_LOG(LogTemp, Display, TEXT("RhythmCombat: defence press ignored, %d ms after the hit already taken and %d ms before hit %d"),
				FMath::RoundToInt(SincePrevMs), Ms, NextHit + 1);
			return;
		}
	}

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
		DefenceText = FString::Printf(TEXT("%s. You took %d damage"), *Detail, Hit.Damage);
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
		DefenceText += FString::Printf(TEXT(". Counterattack did %d damage"), Counter);
	}

	// A dodge gives ground: one square back for the attack, however many of its hits were dodged.
	// A parry holds the hero where they stand.
	bool bDodged = false;
	for (const FEnemyHit& Hit : EnemyHits)
	{
		bDodged |= Hit.Outcome == EDefenceOutcome::Dodged;
	}
	if (bDodged && SpacingOn() && Distance < MaxDistance && !IsHeroDefeated())
	{
		++Distance;
		DefenceText += FString::Printf(TEXT(". You fall back to distance %d"), Distance);
		UE_LOG(LogTemp, Display, TEXT("RhythmCombat: dodge moves the hero back, distance now %d"), Distance);
	}

	if (IsHeroDefeated() || IsEnemyDefeated())
	{
		if (IsEnemyDefeated() && !IsHeroDefeated())
		{
			AwardXP(true);
		}
		LogFightOver(IsHeroDefeated() ? TEXT("LOST") : TEXT("WON"));
	}
}

void ARhythmCombatController::FinishCombo(bool bFull, const FString& Reason)
{
	State = ERhythmState::Result;
	bFrozen = false;
	EnemyHealth = FMath::Max(0, EnemyHealth - ComboDamage);
	++CombosUsed;
	++Turns;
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

	StatusText = FString::Printf(TEXT("%s. Combo did %d damage"), *Reason, ComboDamage);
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
		AwardXP(true);
		LogFightOver(TEXT("WON"));
	}
	else
	{
		EnemyAct();
	}
}
