#include "RhythmCombatStage.h"

#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/SkeletalMeshActor.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"
#include "RhythmCombatController.h"
#include "UObject/StrongObjectPtr.h"

static TAutoConsoleVariable<int32> CVarStage(
	TEXT("combat.Stage"), 1, TEXT("1 = show the 3D characters, 0 = HUD only"));
static TAutoConsoleVariable<float> CVarSquareCm(
	TEXT("combat.SquareCm"), 160.f, TEXT("World size of one distance square, in cm"));
static TAutoConsoleVariable<float> CVarEnemyImpactSec(
	TEXT("combat.EnemyImpactSec"), -1.f, TEXT("Seconds into the enemy attack animation at which the blow lands; -1 = per-enemy default"));
static TAutoConsoleVariable<float> CVarHeroImpactSec(
	TEXT("combat.HeroImpactSec"), -1.f, TEXT("Seconds into the hero attack animation at which the blow lands; -1 = default"));

static TAutoConsoleVariable<float> CVarCamDist(
	TEXT("combat.CamDist"), 950.f, TEXT("Closest the fight camera comes, in cm"));
static TAutoConsoleVariable<float> CVarCamHeight(
	TEXT("combat.CamHeight"), 130.f, TEXT("Fight camera height above the floor, in cm"));
static TAutoConsoleVariable<float> CVarCamPitch(
	TEXT("combat.CamPitch"), -7.5f, TEXT("Fight camera pitch in degrees; more negative lifts the characters up the screen"));

static TAutoConsoleVariable<int32> CVarTell(
	TEXT("combat.Tell"), 1, TEXT("1 = the enemy raises its weapon and holds it before its first swing, 0 = it idles until the swing"));
static TAutoConsoleVariable<float> CVarTellHoldFrac(
	TEXT("combat.TellHoldFrac"), 0.6f, TEXT("How far through its wind-up the enemy holds while threatening, 0 to 1"));
static TAutoConsoleVariable<float> CVarTellRaiseSec(
	TEXT("combat.TellRaiseSec"), 0.35f, TEXT("Seconds the enemy takes to raise its weapon into the threatening pose"));
static TAutoConsoleVariable<int32> CVarCamMode(
	TEXT("combat.CamMode"), 1, TEXT("Fight camera: 0 = side-on, 1 = behind the hero's shoulder"));
static TAutoConsoleVariable<float> CVarShoulderBack(
	TEXT("combat.ShoulderBack"), 260.f, TEXT("Shoulder camera: cm behind the hero"));
static TAutoConsoleVariable<float> CVarShoulderSide(
	TEXT("combat.ShoulderSide"), 170.f, TEXT("Shoulder camera: cm to the hero's right"));
static TAutoConsoleVariable<float> CVarShoulderLookSide(
	TEXT("combat.ShoulderLookSide"), 70.f, TEXT("Shoulder camera: how far to the hero's right the look point sits, cm; larger pushes the hero left"));
static TAutoConsoleVariable<float> CVarShoulderUp(
	TEXT("combat.ShoulderUp"), 170.f, TEXT("Shoulder camera: cm above the floor"));
static TAutoConsoleVariable<float> CVarShoulderLookZ(
	TEXT("combat.ShoulderLookZ"), 110.f, TEXT("Shoulder camera: height of the point it looks at, cm"));

namespace
{
	// Which assets a character uses. ImpactSec is how far into each attack animation the blow lands.
	struct FCharDef
	{
		const TCHAR* Mesh = nullptr;
		const TCHAR* Idle = nullptr;
		TArray<const TCHAR*> Attacks;
		const TCHAR* HitReact = nullptr;
		const TCHAR* Death = nullptr;
		float ImpactSec = 0.4f;
		float Scale = 1.f;
	};

	// ASSET TABLE: filled in from the installed packs.
	FCharDef HeroDef()
	{
#define KWANG "/Game/ParagonKwang/Characters/Heroes/Kwang/"
		const FCharDef D = {
			TEXT(KWANG "Meshes/Kwang_GDC.Kwang_GDC"),
			TEXT(KWANG "Animations/Idle.Idle"),
			{ TEXT(KWANG "Animations/PrimaryAttack_A_Slow.PrimaryAttack_A_Slow"),
			  TEXT(KWANG "Animations/PrimaryAttack_B_Slow.PrimaryAttack_B_Slow"),
			  TEXT(KWANG "Animations/PrimaryAttack_C_Slow.PrimaryAttack_C_Slow"),
			  TEXT(KWANG "Animations/PrimaryAttack_D_Slow.PrimaryAttack_D_Slow") },
			TEXT(KWANG "Animations/HitReact_Front.HitReact_Front"),
			TEXT(KWANG "Animations/Death.Death"),
			0.3f, 1.f };
#undef KWANG
		return D;
	}

	FCharDef EnemyDef(EEnemyMode Mode)
	{
#define MINION "/Game/ParagonMinions/Characters/Minions/Down_Minions/"
		const FCharDef Grunt = {
			TEXT(MINION "Meshes/Minion_Lane_Melee_Dawn.Minion_Lane_Melee_Dawn"),
			TEXT(MINION "Animations/Melee/NonCombat_Idle.NonCombat_Idle"),
			{ TEXT(MINION "Animations/Melee/Attack_A.Attack_A"), TEXT(MINION "Animations/Melee/Attack_B.Attack_B"),
			  TEXT(MINION "Animations/Melee/Attack_C.Attack_C") },
			TEXT(MINION "Animations/Melee/HitReact_Front.HitReact_Front"),
			TEXT(MINION "Animations/Melee/Death_A.Death_A"), 0.55f, 1.f }; // 0.4 looked 150 ms early: seven marker-less parries on 2026-12-10 were 110 to 199 ms late
		const FCharDef Trickster = {
			TEXT(MINION "Meshes/Minion_Lane_Ranged_Dawn.Minion_Lane_Ranged_Dawn"),
			TEXT(MINION "Animations/Ranged/Idle_A.Idle_A"),
			{ TEXT(MINION "Animations/Ranged/Fire_A.Fire_A"), TEXT(MINION "Animations/Ranged/Fire_B.Fire_B") },
			TEXT(MINION "Animations/Ranged/HitReact_Front_A.HitReact_Front_A"),
			TEXT(MINION "Animations/Ranged/Death_Front_A.Death_Front_A"), 0.3f, 1.f };
		const FCharDef Brute = {
			TEXT(MINION "Meshes/Minion_Lane_Super_Dawn.Minion_Lane_Super_Dawn"),
			TEXT(MINION "Animations/Super/Idle.Idle"),
			{ TEXT(MINION "Animations/Super/Attack_A.Attack_A"), TEXT(MINION "Animations/Super/Attack_B.Attack_B"),
			  TEXT(MINION "Animations/Super/Attack_C.Attack_C") },
			TEXT(MINION "Animations/Super/Hit_React_Front.Hit_React_Front"),
			TEXT(MINION "Animations/Super/Death_Front.Death_Front"), 0.5f, 1.f };
#undef MINION
		switch (Mode)
		{
		case EEnemyMode::Trickster: return Trickster;
		case EEnemyMode::Brute: return Brute;
		default: return Grunt;
		}
	}

	struct FCharacter
	{
		TWeakObjectPtr<ASkeletalMeshActor> Actor;
		TStrongObjectPtr<USkeletalMesh> Mesh;
		TStrongObjectPtr<UAnimSequenceBase> Idle;
		TStrongObjectPtr<UAnimSequenceBase> HitReact;
		TStrongObjectPtr<UAnimSequenceBase> Death;
		TArray<TStrongObjectPtr<UAnimSequenceBase>> Attacks;
		float ImpactSec = 0.4f;

		TWeakObjectPtr<UAnimSequenceBase> Current;
		bool bLooping = false;
		bool bDead = false;
		double OneShotEnd = 0.0; // a one-shot animation owns the character until this time
		float Along = 0.f;       // position on the fight line, cm
		int32 LastHealth = -1;

		void ReleaseAssets()
		{
			Mesh.Reset(); Idle.Reset(); HitReact.Reset(); Death.Reset(); Attacks.Reset();
			Current.Reset();
		}
	};

	struct FStage
	{
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<ACameraActor> Camera;
		FCharacter Hero;
		FCharacter Enemy;
		EEnemyMode EnemyMode = EEnemyMode::Count;
		float FloorZ = 0.f;
		float CamDist = 500.f;
		float CamMid = 200.f;
		int32 LastLanded = 0;
		int32 LastResolvedHits = 0;
		double LastEnemyTurnStart = 0.0;
		bool bCleanupHooked = false;
	};

	// Never destroyed: its strong references are dropped in OnWorldCleanup instead, which avoids
	// touching the object system during static destruction at exit.
	// A plain pointer, not a function-local static: under a Live Coding patch the local static's
	// init guard was already set and this came back null, which crashed the editor.
	FStage* GStage = nullptr;

	FStage& Stage()
	{
		if (!GStage) { GStage = new FStage(); }
		return *GStage;
	}

	// Only ask the loader for packages that exist on disk: a missing or malformed path must never
	// reach LoadObject (a bad one crashed the editor on 2026-12-10).
	bool AssetExists(const TCHAR* Path)
	{
		if (!Path || Path[0] != TEXT('/')) { return false; }
		const FString Package = FPackageName::ObjectPathToPackageName(FString(Path));
		return FPackageName::IsValidLongPackageName(Package) && FPackageName::DoesPackageExist(Package);
	}

	UAnimSequenceBase* LoadAnim(const TCHAR* Path)
	{
		if (!AssetExists(Path))
		{
			UE_LOG(LogTemp, Warning, TEXT("RhythmCombat: stage animation not on disk: %s"), Path ? Path : TEXT("(none)"));
			return nullptr;
		}
		UAnimSequenceBase* Anim = LoadObject<UAnimSequenceBase>(nullptr, Path);
		if (!Anim) { UE_LOG(LogTemp, Warning, TEXT("RhythmCombat: stage animation not found: %s"), Path); }
		return Anim;
	}

	void LoadCharacter(FCharacter& C, const FCharDef& Def, const TCHAR* Who)
	{
		C.ReleaseAssets();
		C.Mesh.Reset(AssetExists(Def.Mesh) ? LoadObject<USkeletalMesh>(nullptr, Def.Mesh) : nullptr);
		if (!C.Mesh.IsValid()) { UE_LOG(LogTemp, Warning, TEXT("RhythmCombat: stage mesh not found: %s"), Def.Mesh); }
		C.Idle.Reset(LoadAnim(Def.Idle));
		C.HitReact.Reset(LoadAnim(Def.HitReact));
		C.Death.Reset(LoadAnim(Def.Death));
		for (const TCHAR* Path : Def.Attacks)
		{
			if (UAnimSequenceBase* A = LoadAnim(Path))
			{
				C.Attacks.Emplace(A);
				// The notifies are the best clue to where the blow lands; list them for tuning.
				FString Notes;
				for (const FAnimNotifyEvent& N : A->Notifies)
				{
					Notes += FString::Printf(TEXT(" %s@%.2f"), *N.NotifyName.ToString(), N.GetTriggerTime());
				}
				UE_LOG(LogTemp, Display, TEXT("RhythmCombat: stage %s attack '%s' length %.2fs, notifies:%s"),
					Who, *A->GetName(), A->GetPlayLength(), Notes.IsEmpty() ? TEXT(" none") : *Notes);
			}
		}
		C.ImpactSec = Def.ImpactSec;
		C.bDead = false;
		C.OneShotEnd = 0.0;
		C.LastHealth = -1;
		if (ASkeletalMeshActor* A = C.Actor.Get())
		{
			USkeletalMeshComponent* Comp = A->GetSkeletalMeshComponent();
			Comp->SetSkeletalMeshAsset(C.Mesh.Get());
			A->SetActorScale3D(FVector(Def.Scale));
		}
	}

	USkeletalMeshComponent* Comp(FCharacter& C)
	{
		ASkeletalMeshActor* A = C.Actor.Get();
		return A ? A->GetSkeletalMeshComponent() : nullptr;
	}

	void PlayLoop(FCharacter& C, UAnimSequenceBase* Anim)
	{
		USkeletalMeshComponent* M = Comp(C);
		if (!M || !Anim) { return; }
		if (C.Current.Get() == Anim && C.bLooping) { return; }
		M->PlayAnimation(Anim, true);
		C.Current = Anim;
		C.bLooping = true;
	}

	void PlayOnce(FCharacter& C, UAnimSequenceBase* Anim, double Now, float Rate = 1.f)
	{
		USkeletalMeshComponent* M = Comp(C);
		if (!M || !Anim) { return; }
		M->PlayAnimation(Anim, false);
		M->SetPlayRate(Rate);
		C.Current = Anim;
		C.bLooping = false;
		C.OneShotEnd = Now + Anim->GetPlayLength() / FMath::Max(0.1f, Rate);
	}

	// Hold the animation at an exact time, so the blow lands on the frame the rules say it does.
	void Scrub(FCharacter& C, UAnimSequenceBase* Anim, float Pos)
	{
		USkeletalMeshComponent* M = Comp(C);
		if (!M || !Anim) { return; }
		if (C.Current.Get() != Anim || C.bLooping)
		{
			M->SetAnimationMode(EAnimationMode::AnimationSingleNode);
			M->SetAnimation(Anim);
			C.Current = Anim;
			C.bLooping = false;
		}
		M->SetPlayRate(1.f);
		M->Stop();
		M->SetPosition(FMath::Clamp(Pos, 0.f, Anim->GetPlayLength()), false);
	}

	// Blows land at Times[i] (same clock as Now). Shows the wind-up to the next blow, or the follow-through
	// of the one before it. Returns false when there is nothing to show and the character should idle.
	// TellStart, when set, is when the attacker starts to show that an attack is coming: it raises its
	// weapon part-way through the wind-up and holds there until the real swing takes over. How long it
	// holds is the part the player cannot count.
	bool ScrubBlows(FCharacter& C, const TArray<double>& Times, double Now, float Impact, double TellStart = -1.0)
	{
		if (C.Attacks.Num() == 0 || Times.Num() == 0) { return false; }
		if (TellStart >= 0.0 && Now >= TellStart && Now < Times[0] - Impact)
		{
			if (UAnimSequenceBase* First = C.Attacks[0].Get())
			{
				const float Raise = FMath::SmoothStep(0.f, 1.f, static_cast<float>((Now - TellStart) / FMath::Max(0.05f, CVarTellRaiseSec.GetValueOnGameThread())));
				// A small tremble keeps the held pose alive; without it the enemy reads as frozen.
				const float Tremble = 0.012f * Raise * FMath::Sin(static_cast<float>(Now - TellStart) * 16.f);
				Scrub(C, First, Impact * CVarTellHoldFrac.GetValueOnGameThread() * Raise + Tremble);
				return true;
			}
		}
		int32 Next = 0;
		while (Next < Times.Num() && Now > Times[Next]) { ++Next; }
		int32 Use = INDEX_NONE;
		if (Next < Times.Num() && Now >= Times[Next] - Impact) { Use = Next; }
		else if (Next > 0) { Use = Next - 1; }
		if (Use == INDEX_NONE) { return false; }
		UAnimSequenceBase* Anim = C.Attacks[Use % C.Attacks.Num()].Get();
		if (!Anim) { return false; }
		float Pos = Impact + static_cast<float>(Now - Times[Use]);
		if (TellStart >= 0.0 && Use == 0 && Now <= Times[0])
		{
			// The swing picks up from the held pose instead of dropping back to the start.
			Pos = FMath::Max(Pos, Impact * CVarTellHoldFrac.GetValueOnGameThread());
		}
		if (Pos < 0.f || Pos >= Anim->GetPlayLength()) { return false; }
		Scrub(C, Anim, Pos);
		return true;
	}

	void OnWorldCleanup(UWorld* World, bool, bool)
	{
		FStage& S = Stage();
		if (S.World.Get() == World || !S.World.IsValid())
		{
			S.Hero.ReleaseAssets();
			S.Enemy.ReleaseAssets();
			S.World.Reset();
			S.EnemyMode = EEnemyMode::Count;
		}
	}

	ASkeletalMeshActor* SpawnCharacter(UWorld* World, float Yaw)
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ASkeletalMeshActor* A = World->SpawnActor<ASkeletalMeshActor>(FVector::ZeroVector, FRotator(0.f, Yaw, 0.f), P);
		if (A)
		{
			USkeletalMeshComponent* M = A->GetSkeletalMeshComponent();
			M->SetMobility(EComponentMobility::Movable);
			M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			M->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
		}
		return A;
	}

	void Build(FStage& S, ARhythmCombatController& PC)
	{
		UWorld* World = PC.GetWorld();
		const bool bHooked = S.bCleanupHooked;
		S = FStage();
		S.bCleanupHooked = bHooked;
		S.World = World;
		// Live Coding keeps a console variable's old default until the editor restarts, so push the new one.
		CVarShoulderSide.AsVariable()->Set(170.f, ECVF_SetByCode);
		CVarSquareCm.AsVariable()->Set(160.f, ECVF_SetByCode);
		if (!S.bCleanupHooked)
		{
			FWorldDelegates::OnWorldCleanup.AddStatic(&OnWorldCleanup);
			S.bCleanupHooked = true;
		}

		// Stand on whatever floor the level has; lay one down if it has none.
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, FVector(0, 300, 2000), FVector(0, 300, -2000), ECC_Visibility))
		{
			S.FloorZ = Hit.ImpactPoint.Z;
		}
		else
		{
			S.FloorZ = 0.f;
			if (UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane")))
			{
				AStaticMeshActor* Floor = World->SpawnActor<AStaticMeshActor>(FVector(0, 300, 0), FRotator::ZeroRotator);
				Floor->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
				Floor->GetStaticMeshComponent()->SetStaticMesh(Plane);
				Floor->SetActorScale3D(FVector(60.f));
			}
		}
		bool bHasLight = false;
		for (TActorIterator<ADirectionalLight> It(World); It; ++It) { bHasLight = true; break; }
		if (!bHasLight)
		{
			if (ADirectionalLight* Key = World->SpawnActor<ADirectionalLight>(FVector(0, 0, 500), FRotator(-45.f, 30.f, 0.f)))
			{
				Key->GetLightComponent()->SetMobility(EComponentMobility::Movable);
				Key->GetLightComponent()->SetIntensity(6.f);
			}
			if (ADirectionalLight* Fill = World->SpawnActor<ADirectionalLight>(FVector(0, 0, 500), FRotator(-20.f, -140.f, 0.f)))
			{
				Fill->GetLightComponent()->SetMobility(EComponentMobility::Movable);
				Fill->GetLightComponent()->SetIntensity(2.f);
				Fill->GetLightComponent()->SetCastShadows(false);
			}
		}

		// Paragon meshes face +Y. The hero looks along the line, the enemy looks back.
		S.Hero.Actor = SpawnCharacter(World, 0.f);
		S.Enemy.Actor = SpawnCharacter(World, 180.f);
		LoadCharacter(S.Hero, HeroDef(), TEXT("hero"));

		S.Camera = World->SpawnActor<ACameraActor>(FVector(-500, 200, S.FloorZ + 120), FRotator::ZeroRotator);
		if (ACameraActor* Cam = S.Camera.Get())
		{
			Cam->GetCameraComponent()->bConstrainAspectRatio = false;
			Cam->GetCameraComponent()->SetFieldOfView(70.f);
			PC.SetViewTarget(Cam);
		}
		S.Enemy.Along = PC.GetDistance() * CVarSquareCm.GetValueOnGameThread();
		UE_LOG(LogTemp, Display, TEXT("RhythmCombat: stage built, floor at %.0f"), S.FloorZ);
	}

	// Health went down: flinch, or fall. Health went back up: the fight was reset.
	void TrackHealth(FCharacter& C, int32 Health, bool bMayFlinch, double Now)
	{
		if (C.LastHealth >= 0 && Health < C.LastHealth)
		{
			if (Health <= 0)
			{
				C.bDead = true;
				PlayOnce(C, C.Death.Get(), Now);
				C.OneShotEnd = DBL_MAX; // stay down
			}
			else if (bMayFlinch)
			{
				PlayOnce(C, C.HitReact.Get(), Now);
			}
		}
		else if (Health > C.LastHealth && C.bDead)
		{
			C.bDead = false;
			C.OneShotEnd = 0.0;
		}
		C.LastHealth = Health;
	}
}

bool RhythmCombatStage::GetEnemyHead(FVector& OutLocation)
{
	if (!GStage || !GStage->Enemy.Actor.IsValid() || CVarStage.GetValueOnGameThread() == 0) { return false; }
	const ASkeletalMeshActor* A = GStage->Enemy.Actor.Get();
	// A fixed height: the mesh bounds grow when the weapon is raised, which threw the marker off screen.
	OutLocation = A->GetActorLocation() + FVector(0.f, 0.f, 215.f * A->GetActorScale3D().Z);
	return true;
}

void RhythmCombatStage::Update(ARhythmCombatController& PC, float DeltaSeconds)
{
	if (CVarStage.GetValueOnGameThread() == 0) { return; }
	UWorld* World = PC.GetWorld();
	if (!World) { return; }
	FStage& S = Stage();
	if (S.World.Get() != World || !S.Hero.Actor.IsValid() || !S.Enemy.Actor.IsValid())
	{
		Build(S, PC);
	}
	if (!S.Hero.Actor.IsValid() || !S.Enemy.Actor.IsValid()) { return; }

	const double Now = FPlatformTime::Seconds();
	const float Square = CVarSquareCm.GetValueOnGameThread();

	if (S.EnemyMode != PC.GetEnemyMode())
	{
		S.EnemyMode = PC.GetEnemyMode();
		LoadCharacter(S.Enemy, EnemyDef(S.EnemyMode), TEXT("enemy"));
	}

	const ERhythmState State = PC.GetState();
	const bool bEnemyTurn = State == ERhythmState::EnemyTurn;

	// Landed presses and resolved enemy hits since last frame.
	int32 Landed = 0;
	if (State == ERhythmState::Playing && !PC.IsCalibrating())
	{
		for (const FNoteResult& R : PC.GetResults()) { Landed += R.bHit ? 1 : 0; }
	}
	const bool bNewLanded = Landed > S.LastLanded;
	S.LastLanded = Landed;

	TrackHealth(S.Enemy, PC.GetEnemyHealth(), !bEnemyTurn, Now);
	TrackHealth(S.Hero, PC.GetHeroHealth(), true, Now);
	if (bNewLanded && !S.Enemy.bDead && PC.GetEnemyHealth() > 0)
	{
		// Damage is only applied when the combo ends, so flinch on each landed press here.
		PlayOnce(S.Enemy, S.Enemy.HitReact.Get(), Now);
	}

	// Enemy: death, then a flinch in progress, then its attack, then idle.
	if (!S.Enemy.bDead && Now >= S.Enemy.OneShotEnd)
	{
		bool bShown = false;
		const TArray<FEnemyHit>& Hits = PC.GetEnemyHits();
		if (Hits.Num() > 0 && State != ERhythmState::Playing)
		{
			TArray<double> Times;
			for (const FEnemyHit& H : Hits) { Times.Add(PC.GetEnemyTurnStart() + H.HitOffset); }
			const float Override = CVarEnemyImpactSec.GetValueOnGameThread();
			bShown = ScrubBlows(S.Enemy, Times, Now, Override >= 0.f ? Override : S.Enemy.ImpactSec,
				CVarTell.GetValueOnGameThread() != 0 ? PC.GetEnemyTurnStart() : -1.0);
		}
		if (!bShown) { PlayLoop(S.Enemy, S.Enemy.Idle.Get()); }
	}

	// Hero: death, then a flinch, then the swing for the next press of the combo, then idle.
	if (!S.Hero.bDead && Now >= S.Hero.OneShotEnd)
	{
		bool bShown = false;
		if (State == ERhythmState::Playing && !PC.IsCalibrating())
		{
			// Combo time stops during a freeze, and so does the swing.
			TArray<double> Times;
			for (const FLiveNote& L : PC.GetLiveNotes()) { Times.Add(L.Offset); }
			const float Override = CVarHeroImpactSec.GetValueOnGameThread();
			bShown = ScrubBlows(S.Hero, Times, PC.GetComboElapsed(), Override >= 0.f ? Override : S.Hero.ImpactSec);
		}
		if (!bShown) { PlayLoop(S.Hero, S.Hero.Idle.Get()); }
	}

	// Places on the line. A character that fled walks off the far end.
	float EnemyTarget = PC.GetDistance() * Square;
	float HeroTarget = 0.f;
	if (PC.DidEnemyFlee()) { EnemyTarget = (ARhythmCombatController::MaxDistance + 6) * Square; }
	if (PC.DidHeroFlee()) { HeroTarget = -6.f * Square; }
	S.Enemy.Along = FMath::FInterpTo(S.Enemy.Along, EnemyTarget, DeltaSeconds, 8.f);
	S.Hero.Along = FMath::FInterpTo(S.Hero.Along, HeroTarget, DeltaSeconds, 8.f);
	S.Hero.Actor->SetActorLocation(FVector(0.f, S.Hero.Along, S.FloorZ));
	S.Enemy.Actor->SetActorLocation(FVector(0.f, S.Enemy.Along, S.FloorZ));

	// Camera: side-on, far enough back to hold both.
	if (ACameraActor* Cam = S.Camera.Get())
	{
		const float Sep = FMath::Clamp(S.Enemy.Along - S.Hero.Along, Square, ARhythmCombatController::MaxDistance * Square);
		if (CVarCamMode.GetValueOnGameThread() == 1)
		{
			// Behind the hero's right shoulder: the hero's back fills the lower left, the enemy faces the player.
			// No smoothing of its own: it rides on the characters' already-smoothed positions.
			const FVector HeroPos(0.f, S.Hero.Along, S.FloorZ);
			const FVector EnemyPos(0.f, S.Hero.Along + Sep, S.FloorZ);
			// Up close the hero's body would cover the enemy, so the camera swings wider and a little higher
			// as the two come together.
			const float Close = 1.f - FMath::Clamp((Sep - Square) / (3.f * Square), 0.f, 1.f);
			const FVector CamPos = HeroPos + FVector(
				-(CVarShoulderSide.GetValueOnGameThread() + 150.f * Close),
				-(CVarShoulderBack.GetValueOnGameThread() - 30.f * Close),
				CVarShoulderUp.GetValueOnGameThread() + 30.f * Close);
			const FVector Look = FMath::Lerp(HeroPos, EnemyPos, 0.8f) + FVector(-(CVarShoulderLookSide.GetValueOnGameThread() - 30.f * Close), 0.f, CVarShoulderLookZ.GetValueOnGameThread());
			Cam->SetActorLocation(CamPos);
			Cam->SetActorRotation((Look - CamPos).Rotation());
			if (PC.GetViewTarget() != Cam) { PC.SetViewTarget(Cam); }
			return;
		}
		// The HUD covers the top strip and the lower half, so the camera sits far enough back to fit the
		// characters into the clear band between them, and looks down a little to lift them into it.
		const float WantDist = FMath::Max(CVarCamDist.GetValueOnGameThread(), (Sep * 0.5f + 170.f) / 0.7f);
		const float WantMid = S.Hero.Along + Sep * 0.5f;
		S.CamDist = FMath::FInterpTo(S.CamDist, WantDist, DeltaSeconds, 3.f);
		S.CamMid = FMath::FInterpTo(S.CamMid, WantMid, DeltaSeconds, 3.f);
		Cam->SetActorLocation(FVector(-S.CamDist, S.CamMid, S.FloorZ + CVarCamHeight.GetValueOnGameThread()));
		Cam->SetActorRotation(FRotator(CVarCamPitch.GetValueOnGameThread(), 0.f, 0.f));
		if (PC.GetViewTarget() != Cam) { PC.SetViewTarget(Cam); }
	}
}
