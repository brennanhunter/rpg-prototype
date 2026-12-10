// Grey-box combat prototype: rhythm attacks against enemies that alter presses and attack back.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "UObject/StrongObjectPtr.h"
#include "RhythmCombatController.generated.h"

enum class EComboButton : uint8 { X, Y, A, B, LT, RT };
enum class ERhythmState : uint8 { Idle, Playing, EnemyTurn, Result };
enum class EDefenceOutcome : uint8 { Pending, Parried, Dodged, Taken };

// One hit of an enemy attack. The marker waits at the far end until launch, then travels to the hit line.
struct FEnemyHit
{
	double LaunchOffset = 0.0; // seconds from the start of the enemy turn
	double HitOffset = 0.0;
	double TravelSec = 0.5;    // launch to hit line; differs per hit so attacks can change speed
	int32 Damage = 0;
	EDefenceOutcome Outcome = EDefenceOutcome::Pending;
};
enum class EEnemyMode : uint8 { Grunt, Trickster, Brute, Dummy, AlwaysAlter, Count };

struct FComboNote
{
	EComboButton Button;
	float Beat; // position in beats from the start of the combo
};

struct FAttackDef
{
	FString Name;
	TArray<FComboNote> Notes;
	float BeatMs = 600.f;
	int32 Difficulty = 0;
	int32 FullDamage = 0;    // damage for landing every press
	float PartialPct = 0.f;  // share of FullDamage a failed combo can earn, spread evenly over the presses
	int32 Reach = 6;         // furthest distance, in squares, the combo can be started from
	int32 CloseAtPress = 0;  // landing this press moves the hero one square closer; 0 = the combo does not move

	// Damage for a combo that ended after this many landed presses.
	int32 DamageFor(int32 Landed) const
	{
		const int32 N = Notes.Num();
		if (N <= 0) { return 0; }
		if (Landed >= N) { return FullDamage; }
		return FMath::RoundToInt(FullDamage * (PartialPct / 100.f) * Landed / N);
	}
};

// One press of the combo being played, after any enemy alteration.
struct FLiveNote
{
	EComboButton OrigButton = EComboButton::X;
	EComboButton Button = EComboButton::X;
	double OrigOffset = 0.0;   // seconds from combo start, as written
	double Offset = 0.0;       // seconds from combo start, after alteration
	double RevealOffset = 0.0; // when the alteration becomes visible
	bool bAltered = false;
	bool bFreezeDone = false;  // the freeze for this press's button swap has already played
};

struct FNoteResult
{
	bool bHit = false;
	bool bJudged = false;
	float ErrorMs = 0.f; // negative = early, positive = late
};

UCLASS()
class TESTING_API ARhythmCombatController : public APlayerController
{
	GENERATED_BODY()

public:
	ARhythmCombatController();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupInputComponent() override;

	// Read by the HUD.
	ERhythmState GetState() const { return State; }
	const FAttackDef& GetAttack() const { return bCalibrating ? CalibAttack : Attacks[AttackIndex]; }
	// True while the tap-along timing test is running or its result is on screen.
	bool IsCalibrating() const { return bCalibrating; }
	static float InputOffsetMs();

	// Spacing: the hero and the enemy stand 1 to 6 squares apart on a line.
	static bool SpacingOn();
	static constexpr int32 MaxDistance = 6;
	int32 GetDistance() const { return Distance; }
	int32 GetEnemyReach() const;
	bool DidEnemyFlee() const { return bEnemyFled; }
	bool DidHeroFlee() const { return bHeroFled; }
	bool CanHeroFlee() const { return bFleeOffered; }
	bool IsFightOver() const { return IsEnemyDefeated() || IsHeroDefeated() || bEnemyFled || bHeroFled; }
	int32 GetXP() const { return XPEarned; }
	int32 GetTurns() const { return Turns; }
	const TArray<FLiveNote>& GetLiveNotes() const { return Live; }
	const TArray<FNoteResult>& GetResults() const { return Results; }
	int32 GetNextNote() const { return NextNote; }
	double GetComboStartTime() const { return ComboStartTime; }
	// Seconds since the combo started, not counting time spent frozen.
	double GetComboElapsed() const;
	bool IsComboFrozen() const { return bFrozen; }
	int32 GetEnemyHealth() const { return EnemyHealth; }
	int32 GetEnemyMaxHealth() const { return EnemyMaxHealth; }
	int32 GetCombosUsed() const { return CombosUsed; }
	int32 GetFullCombos() const { return FullCombos; }
	const FString& GetStatusText() const { return StatusText; }
	FString GetEnemyName() const;
	EEnemyMode GetEnemyMode() const { return EnemyMode; }
	const TArray<FAttackDef>& GetAttacks() const { return Attacks; }
	int32 GetAttackIndex() const { return AttackIndex; }
	bool IsEnemyDefeated() const { return EnemyHealth <= 0; }
	bool IsHeroDefeated() const { return HeroHealth <= 0; }
	bool IsBusy() const { return State == ERhythmState::Playing || State == ERhythmState::EnemyTurn; }
	const TArray<FEnemyHit>& GetEnemyHits() const { return EnemyHits; }
	double GetEnemyTurnStart() const { return EnemyTurnStart; }
	int32 GetHeroHealth() const { return HeroHealth; }
	int32 GetHeroMaxHealth() const { return HeroMaxHealth; }
	const FString& GetDefenceText() const { return DefenceText; }
	int32 GetNextHit() const { return NextHit; }
	int32 GetMeter() const { return Meter; }
	int32 GetMeterMax() const { return MeterMax; }
	int32 GetInterruptPool() const { return InterruptPool; }
	int32 GetParries() const { return Parries; }
	int32 GetDodges() const { return Dodges; }
	int32 GetHitsTaken() const { return HitsTaken; }
	static bool ShowPool();
	static bool KeyboardLabels();

	static float ParryWindowMs();
	static float DodgeWindowMs();
	static float EnemyTravelMs();
	static float HitWindowMs();
	static float LeadInMs();
	static float ScrollSeconds();

private:
	void BindKeyPress(FKey Key, TFunction<void()> Handler);
	void OnComboButton(EComboButton Button);
	void OnStart();
	void CycleAttack(int32 Direction);
	void CycleEnemy();
	void StartCombo();
	void BuildLiveNotes(int32 Alterations);
	void FinishCombo(bool bFull, const FString& Reason);
	void ResetEnemy();
	double GetNoteTime(int32 Index) const;
	float GetPressWindowMs(int32 Index) const;
	void BeginEnemyTurn();
	void OnDefend(bool bParry);
	void ResolveHit(EDefenceOutcome Outcome, const FString& Detail);
	void FinishEnemyTurn();
	void OnMove(int32 Direction);
	void EnemyAct();
	void AwardXP(bool bKilled);
	void LogFightOver(const TCHAR* Outcome);
	void StartCalibration();
	void FinishCalibration();

	ERhythmState State = ERhythmState::Idle;
	EEnemyMode EnemyMode = EEnemyMode::Dummy;
	TArray<FAttackDef> Attacks;
	int32 AttackIndex = 0;
	TArray<FLiveNote> Live;
	TArray<FNoteResult> Results;
	int32 NextNote = 0;
	double ComboStartTime = 0.0;
	int32 ComboDamage = 0;
	int32 EnemyHealth = 0;
	int32 EnemyMaxHealth = 0;
	int32 InterruptPool = 0;
	int32 RefillTimer = 0;
	int32 CombosUsed = 0;
	int32 FullCombos = 0;
	FString StatusText;

	TArray<FEnemyHit> EnemyHits;
	int32 NextHit = 0;
	double EnemyTurnStart = 0.0;
	int32 HeroHealth = 0;
	int32 HeroMaxHealth = 0;
	FString DefenceText;

	int32 Meter = 0;
	int32 MeterMax = 100;
	int32 Parries = 0;
	int32 Dodges = 0;
	int32 HitsTaken = 0;
	int32 LastClickBeat = 0;
	bool bFrozen = false;
	double FrozenElapsed = 0.0;
	double FreezeEnd = 0.0;
	TStrongObjectPtr<class USoundBase> ClickSound;

	// Tap-along timing test: a plain run of presses on a steady beat, used to measure the player's delay.
	FAttackDef CalibAttack;
	bool bCalibrating = false;

	int32 Distance = 3;
	int32 Turns = 0;
	int32 XPEarned = 0;
	bool bEnemyFled = false;
	bool bHeroFled = false;
	bool bFleeOffered = false; // the hero has backed off to the limit and may flee with one more step
};
