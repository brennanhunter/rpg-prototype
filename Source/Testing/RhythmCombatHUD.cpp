#include "RhythmCombatHUD.h"

#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "RhythmCombatController.h"
#include "RhythmCombatStage.h"

static TAutoConsoleVariable<int32> CVarHitMarkers(
	TEXT("combat.HitMarkers"), 0, TEXT("1 = show the enemy's blows as markers on the track with parry and dodge bands, 0 = read the enemy's body instead"));
static TAutoConsoleVariable<int32> CVarHeadWarning(
	TEXT("combat.HeadWarning"), 0, TEXT("1 = show a warning mark over the enemy's head when its turn starts"));

namespace
{
	const TCHAR* ButtonLabel(EComboButton Button)
	{
		if (ARhythmCombatController::KeyboardLabels())
		{
			switch (Button)
			{
			case EComboButton::X: return TEXT("Q");
			case EComboButton::Y: return TEXT("W");
			case EComboButton::A: return TEXT("E");
			case EComboButton::B: return TEXT("R");
			case EComboButton::LT: return TEXT("D");
			default: return TEXT("F");
			}
		}
		switch (Button)
		{
		case EComboButton::X: return TEXT("X");
		case EComboButton::Y: return TEXT("Y");
		case EComboButton::A: return TEXT("A");
		case EComboButton::B: return TEXT("B");
		case EComboButton::LT: return TEXT("LT");
		default: return TEXT("RT");
		}
	}

	FLinearColor ButtonColour(EComboButton Button)
	{
		switch (Button)
		{
		case EComboButton::X: return FLinearColor(0.10f, 0.35f, 0.95f);
		case EComboButton::Y: return FLinearColor(0.95f, 0.75f, 0.05f);
		case EComboButton::A: return FLinearColor(0.15f, 0.75f, 0.20f);
		case EComboButton::B: return FLinearColor(0.90f, 0.15f, 0.15f);
		default: return FLinearColor(0.55f, 0.55f, 0.60f);
		}
	}
}

void ARhythmCombatHUD::DrawCentredText(const FString& Text, const FLinearColor& Colour, float CentreX, float Y, float Scale)
{
	UFont* Font = GEngine->GetLargeFont();
	float TextW = 0.f, TextH = 0.f;
	GetTextSize(Text, TextW, TextH, Font, Scale);
	DrawText(Text, Colour, CentreX - TextW * 0.5f, Y, Font, Scale);
}

void ARhythmCombatHUD::DrawHUD()
{
	Super::DrawHUD();

	const ARhythmCombatController* PC = Cast<ARhythmCombatController>(GetOwningPlayerController());
	if (!PC || !Canvas)
	{
		return;
	}

	const float W = Canvas->ClipX;
	const float H = Canvas->ClipY;
	const float UI = H / 720.f; // scale everything from a 720p layout
	const float CentreX = W * 0.5f;

	// The characters stand in the middle of the screen. The HUD keeps to a strip at the top and a block
	// at the bottom, each on its own backdrop so it reads against any level.
	const float TrackY = H - 196.f * UI;
	const float TrackH = 64.f * UI;
	const float BlockTop = TrackY - TrackH * 0.5f - 120.f * UI;
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.45f), 0.f, 0.f, W, 172.f * UI);
	// With the camera behind the hero the lower half is the hero's back, so the backdrop there is light
	// and only the help text at the very bottom gets a dark strip.
	const IConsoleVariable* CamModeVar = IConsoleManager::Get().FindConsoleVariable(TEXT("combat.CamMode"));
	const bool bShoulderCam = CamModeVar && CamModeVar->GetInt() == 1;
	if (bShoulderCam)
	{
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.22f), 0.f, BlockTop, W, H - BlockTop - 135.f * UI);
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.55f), 0.f, H - 135.f * UI, W, 135.f * UI);
	}
	else
	{
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.55f), 0.f, BlockTop, W, H - BlockTop);
	}

	// Enemy health.
	{
		const float BarW = W * 0.5f, BarH = 26.f * UI;
		const float BarX = CentreX - BarW * 0.5f, BarY = 70.f * UI;
		const float Pct = static_cast<float>(PC->GetEnemyHealth()) / FMath::Max(1, PC->GetEnemyMaxHealth());
		DrawCentredText(PC->GetEnemyName(), FLinearColor::White, CentreX, BarY - 34.f * UI, 1.6f * UI);
		DrawRect(FLinearColor(0.15f, 0.15f, 0.15f), BarX, BarY, BarW, BarH);
		DrawRect(FLinearColor(0.80f, 0.15f, 0.15f), BarX, BarY, BarW * Pct, BarH);
		DrawCentredText(FString::Printf(TEXT("%d / %d"), PC->GetEnemyHealth(), PC->GetEnemyMaxHealth()),
			FLinearColor::White, CentreX, BarY + BarH + 6.f * UI, 1.2f * UI);
		if (ARhythmCombatController::ShowPool())
		{
			DrawText(FString::Printf(TEXT("Pool (debug): %d"), PC->GetInterruptPool()),
				FLinearColor(1.f, 0.6f, 0.2f), BarX + BarW + 14.f * UI, BarY, GEngine->GetLargeFont(), 1.1f * UI);
		}
	}

	// Distance line: the hero on the left, the enemy as many squares away as the distance.
	if (ARhythmCombatController::SpacingOn() && !PC->IsCalibrating())
	{
		const int32 Cells = ARhythmCombatController::MaxDistance + 1;
		const float Cell = 40.f * UI, Gap = 4.f * UI;
		const float LineW = Cells * Cell + (Cells - 1) * Gap;
		const float LineX = CentreX - LineW * 0.5f, LineY = 132.f * UI;
		const int32 Dist = PC->GetDistance();
		const int32 Reach = PC->GetAttack().Reach;
		for (int32 i = 0; i < Cells; ++i)
		{
			const float X = LineX + i * (Cell + Gap);
			FLinearColor Colour(0.16f, 0.16f, 0.18f);
			if (i >= 1 && i <= Reach)
			{
				Colour = FLinearColor(0.12f, 0.32f, 0.16f); // squares the chosen attack can reach
			}
			if (i == 0)
			{
				Colour = FLinearColor(0.15f, 0.70f, 0.25f);
			}
			else if (i == Dist)
			{
				Colour = FLinearColor(0.80f, 0.15f, 0.15f);
			}
			DrawRect(Colour, X, LineY, Cell, Cell * 0.7f);
			if (i == 0 || i == Dist)
			{
				DrawCentredText(i == 0 ? TEXT("You") : TEXT("Foe"), FLinearColor::White, X + Cell * 0.5f, LineY + 4.f * UI, 0.9f * UI);
			}
		}
		const bool bInReach = Dist <= Reach;
		DrawText(FString::Printf(TEXT("Distance %d"), Dist), FLinearColor::White, LineX - 130.f * UI, LineY + 2.f * UI, GEngine->GetLargeFont(), 1.1f * UI);
		DrawText(FString::Printf(TEXT("%s reach %d: %s     Enemy reach %d"), *PC->GetAttack().Name, Reach,
				bInReach ? TEXT("in reach") : TEXT("TOO FAR"), PC->GetEnemyReach()),
			bInReach ? FLinearColor(0.6f, 0.9f, 0.6f) : FLinearColor(1.f, 0.5f, 0.3f),
			LineX + LineW + 14.f * UI, LineY + 2.f * UI, GEngine->GetLargeFont(), 1.0f * UI);
	}

	// Track.
	const float HitX = W * 0.22f;
	const float TrackEndX = W * 0.95f;
	const float PixelsPerSecond = (TrackEndX - HitX) / ARhythmCombatController::ScrollSeconds();
	const float WindowPx = ARhythmCombatController::HitWindowMs() / 1000.f * PixelsPerSecond;

	DrawRect(FLinearColor(0.08f, 0.08f, 0.10f), W * 0.05f, TrackY - TrackH * 0.5f, TrackEndX - W * 0.05f, TrackH);
	DrawRect(FLinearColor(1.f, 1.f, 1.f, 0.18f), HitX - WindowPx, TrackY - TrackH * 0.5f, WindowPx * 2.f, TrackH);
	DrawRect(FLinearColor::White, HitX - 2.f * UI, TrackY - TrackH * 0.65f, 4.f * UI, TrackH * 1.3f);

	const FAttackDef& Attack = PC->GetAttack();
	const TArray<FLiveNote>& Live = PC->GetLiveNotes();
	const TArray<FNoteResult>& Results = PC->GetResults();
	const float NoteSize = 48.f * UI;

	if (PC->GetState() == ERhythmState::Playing)
	{
		const double Elapsed = PC->GetComboElapsed();
		if (PC->IsComboFrozen())
		{
			// Brighten the track while the combo is frozen so the stop reads as deliberate.
			DrawRect(FLinearColor(1.f, 0.85f, 0.2f, 0.12f), W * 0.05f, TrackY - TrackH * 0.5f, TrackEndX - W * 0.05f, TrackH);
		}
		for (int32 i = PC->GetNextNote(); i < Live.Num(); ++i)
		{
			// An altered press looks unaltered until its reveal time, then snaps to its real place.
			const FLiveNote& L = Live[i];
			const bool bRevealed = L.bAltered && Elapsed >= L.RevealOffset;
			const double Offset = bRevealed ? L.Offset : L.OrigOffset;
			const EComboButton Button = bRevealed ? L.Button : L.OrigButton;

			const float X = HitX + static_cast<float>(Offset - Elapsed) * PixelsPerSecond;
			if (X > TrackEndX)
			{
				continue;
			}
			if (bRevealed)
			{
				DrawCentredText(TEXT("ALTERED!"), FLinearColor(1.f, 0.85f, 0.2f), CentreX, BlockTop - 50.f * UI, 2.2f * UI);
				const float Border = 6.f * UI;
				DrawRect(FLinearColor::White, X - NoteSize * 0.5f - Border, TrackY - NoteSize * 0.5f - Border,
					NoteSize + Border * 2.f, NoteSize + Border * 2.f);
			}
			DrawRect(ButtonColour(Button), X - NoteSize * 0.5f, TrackY - NoteSize * 0.5f, NoteSize, NoteSize);
			DrawCentredText(ButtonLabel(Button), FLinearColor::White, X, TrackY - 13.f * UI, 1.6f * UI);
		}
	}

	// Enemy attack: each hit waits at the far end while it winds up, then flies to the hit line.
	if (PC->GetState() == ERhythmState::EnemyTurn && CVarHitMarkers.GetValueOnGameThread() == 0)
	{
		// No markers: the player defends by watching the enemy. Only the key reminder stays.
		DrawCentredText(TEXT("S / RB: parry      A / gamepad B: dodge"),
			FLinearColor(0.85f, 0.85f, 0.85f), CentreX, TrackY - TrackH * 0.5f - 22.f * UI, 1.0f * UI);
	}
	else if (PC->GetState() == ERhythmState::EnemyTurn)
	{
		const double Elapsed = FPlatformTime::Seconds() - PC->GetEnemyTurnStart();
		const TArray<FEnemyHit>& Hits = PC->GetEnemyHits();
		const float TrackLen = TrackEndX - HitX;

		// The bands are sized for the next hit, so they narrow when a faster hit is coming.
		if (Hits.IsValidIndex(PC->GetNextHit()))
		{
			const float NextPxPerSec = TrackLen / static_cast<float>(Hits[PC->GetNextHit()].TravelSec);
			const float DodgePx = ARhythmCombatController::DodgeWindowMs() / 1000.f * NextPxPerSec;
			const float ParryPx = ARhythmCombatController::ParryWindowMs() / 1000.f * NextPxPerSec;
			DrawRect(FLinearColor(0.2f, 0.6f, 1.f, 0.20f), HitX - DodgePx, TrackY - TrackH * 0.5f, DodgePx * 2.f, TrackH);
			DrawRect(FLinearColor(1.f, 0.85f, 0.2f, 0.30f), HitX - ParryPx, TrackY - TrackH * 0.5f, ParryPx * 2.f, TrackH);
		}

		for (const FEnemyHit& Hit : Hits)
		{
			if (Hit.Outcome != EDefenceOutcome::Pending)
			{
				continue;
			}
			float X = TrackEndX - NoteSize;
			float Size = NoteSize;
			if (Elapsed >= Hit.LaunchOffset)
			{
				X = HitX + static_cast<float>(Hit.HitOffset - Elapsed) * TrackLen / static_cast<float>(Hit.TravelSec);
			}
			else
			{
				// Winding up: pulse in place.
				Size *= 1.f + 0.15f * FMath::Sin(static_cast<float>(Elapsed) * 12.f);
			}
			DrawRect(FLinearColor(0.85f, 0.1f, 0.1f), X - Size * 0.5f, TrackY - Size * 0.5f, Size, Size);
			DrawCentredText(TEXT("!"), FLinearColor::White, X, TrackY - 13.f * UI, 1.6f * UI);
		}
		DrawCentredText(TEXT("S / RB: parry (yellow band)      A / gamepad B: dodge (blue band)"),
			FLinearColor(0.85f, 0.85f, 0.85f), CentreX, TrackY - TrackH * 0.5f - 22.f * UI, 1.0f * UI);
	}

	// Hero health and the last defence result.
	{
		const float BarW = W * 0.3f, BarH = 18.f * UI;
		const float BarX = CentreX - BarW * 0.5f, BarY = H - 122.f * UI;
		const float Pct = static_cast<float>(PC->GetHeroHealth()) / FMath::Max(1, PC->GetHeroMaxHealth());
		DrawRect(FLinearColor(0.15f, 0.15f, 0.15f), BarX, BarY, BarW, BarH);
		DrawRect(FLinearColor(0.15f, 0.70f, 0.25f), BarX, BarY, BarW * Pct, BarH);
		DrawText(FString::Printf(TEXT("Hero  %d / %d"), PC->GetHeroHealth(), PC->GetHeroMaxHealth()),
			FLinearColor::White, BarX + BarW + 14.f * UI, BarY - 3.f * UI, GEngine->GetLargeFont(), 1.1f * UI);
		if (!PC->GetDefenceText().IsEmpty())
		{
			DrawCentredText(PC->GetDefenceText(), FLinearColor(1.f, 0.85f, 0.2f), CentreX, BarY - 30.f * UI, 1.2f * UI);
		}

		// Transformation meter. It only fills for now; transforming is not built.
		const float MeterY = BarY + BarH + 4.f * UI, MeterH = 10.f * UI;
		const bool bFull = PC->GetMeter() >= PC->GetMeterMax();
		const float MeterPct = static_cast<float>(PC->GetMeter()) / FMath::Max(1, PC->GetMeterMax());
		DrawRect(FLinearColor(0.15f, 0.15f, 0.15f), BarX, MeterY, BarW, MeterH);
		DrawRect(bFull ? FLinearColor(1.f, 0.85f, 0.2f) : FLinearColor(0.60f, 0.30f, 0.95f), BarX, MeterY, BarW * MeterPct, MeterH);
		DrawText(FString::Printf(TEXT("Meter  %d / %d%s"), PC->GetMeter(), PC->GetMeterMax(), bFull ? TEXT("  FULL") : TEXT("")),
			FLinearColor(0.8f, 0.7f, 1.f), BarX - 150.f * UI, MeterY - 5.f * UI, GEngine->GetLargeFont(), 1.0f * UI);
	}

	// The combo as written, with per-press feedback once each press is judged.
	{
		const float Spacing = FMath::Min(150.f * UI, W * 0.8f / Attack.Notes.Num());
		const float StartX = CentreX - Spacing * (Attack.Notes.Num() - 1) * 0.5f;
		const float RowY = TrackY - TrackH * 0.5f - 78.f * UI; // above the track; the hero bar is below it
		for (int32 i = 0; i < Attack.Notes.Num(); ++i)
		{
			const float X = StartX + Spacing * i;
			const bool bJudged = Results.IsValidIndex(i) && Results[i].bJudged && Live.IsValidIndex(i);
			FLinearColor Colour(0.5f, 0.5f, 0.5f);
			FString Detail = TEXT("-");
			EComboButton Button = Attack.Notes[i].Button;
			if (bJudged)
			{
				Button = Live[i].Button;
				Colour = Results[i].bHit ? FLinearColor(0.3f, 0.9f, 0.3f) : FLinearColor(0.95f, 0.3f, 0.3f);
				const int32 Ms = FMath::RoundToInt(Results[i].ErrorMs);
				Detail = FString::Printf(TEXT("%s %s%d ms%s"), Results[i].bHit ? TEXT("Hit") : TEXT("Miss"),
					Ms > 0 ? TEXT("+") : TEXT(""), Ms, Live[i].bAltered ? TEXT(" (altered)") : TEXT(""));
				if (PC->IsCalibrating())
				{
					// Sixteen results share the row, so show the number only. Warm-up taps are greyed.
					Detail = FString::Printf(TEXT("%+d"), Ms);
					if (i < 4)
					{
						Colour = FLinearColor(0.5f, 0.5f, 0.5f);
					}
				}
			}
			DrawCentredText(ButtonLabel(Button), Colour, X, RowY, 1.5f * UI);
			DrawCentredText(Detail, Colour, X, RowY + 26.f * UI, 1.0f * UI);
		}
	}

	// Message and prompts.
	DrawCentredText(PC->GetStatusText(), FLinearColor::White, CentreX, BlockTop + 6.f * UI, 1.5f * UI);
	if (PC->IsCalibrating())
	{
		DrawCentredText(TEXT("Timing test: tap any combo key as each marker reaches the line. The first 4 taps are warm-up and are not counted."),
			FLinearColor(0.85f, 0.85f, 0.85f), CentreX, H - 84.f * UI, 1.0f * UI);
	}
	else
	{
		DrawCentredText(
			FString::Printf(TEXT("Attack: %s   (%d presses, %d ms a beat)   Full combo: %d damage   One short: %d"),
				*Attack.Name, Attack.Notes.Num(), FMath::RoundToInt(Attack.BeatMs),
				Attack.FullDamage, Attack.DamageFor(Attack.Notes.Num() - 1)),
			FLinearColor(0.85f, 0.85f, 0.85f), CentreX, H - 84.f * UI, 1.1f * UI);
	}
	if (!PC->IsBusy())
	{
		DrawCentredText(PC->IsCalibrating()
				? TEXT("Start / Space: back to the fight     C: run the timing test again")
				: TEXT("Space: attack    Left/right: change attack    Up: step closer    Down: step back (at 6: flee)    G: enemy    C: timing test"),
			FLinearColor(0.75f, 0.75f, 0.75f), CentreX, H - 62.f * UI, 0.9f * UI);
		DrawCentredText(TEXT("Keyboard: Q W E R D F = combo presses     S = parry (hold your ground)     A = dodge (fall back one square)"),
			FLinearColor(0.6f, 0.6f, 0.6f), CentreX, H - 42.f * UI, 0.9f * UI);
	}
	DrawCentredText(
		FString::Printf(TEXT("Hit window: %d ms either side      Timing allowance: %d ms      Combos: %d (%d full)"),
			FMath::RoundToInt(ARhythmCombatController::HitWindowMs()), FMath::RoundToInt(ARhythmCombatController::InputOffsetMs()),
			PC->GetCombosUsed(), PC->GetFullCombos()),
		FLinearColor(0.6f, 0.6f, 0.6f), CentreX, H - 22.f * UI, 0.9f * UI);

	// Command menu: what the hero can do this turn. Only Attack exists so far, so it is the one lit
	// entry; the others are listed unlit to show where they will go.
	if (PC->GetState() != ERhythmState::Playing && PC->GetState() != ERhythmState::EnemyTurn
		&& !PC->IsCalibrating() && !PC->IsFightOver())
	{
		UFont* Font = GEngine->GetLargeFont();
		const float MenuX = W * 0.60f, MenuY = 188.f * UI;
		const float RowW = 210.f * UI, RowH = 34.f * UI, RowGap = 6.f * UI;
		const float Pulse = 0.5f + 0.5f * FMath::Sin(static_cast<float>(FPlatformTime::Seconds()) * 5.f);
		const TCHAR* Rows[] = { TEXT("Attack"), TEXT("Transform"), TEXT("Item") };
		for (int32 i = 0; i < UE_ARRAY_COUNT(Rows); ++i)
		{
			const float Y = MenuY + i * (RowH + RowGap);
			const bool bLit = i == 0;
			if (bLit)
			{
				// A soft glow behind the lit entry, breathing so the eye goes to it.
				const float Glow = 5.f * UI * (0.5f + Pulse);
				DrawRect(FLinearColor(1.f, 0.78f, 0.2f, 0.25f + 0.25f * Pulse), MenuX - Glow, Y - Glow, RowW + Glow * 2.f, RowH + Glow * 2.f);
				DrawRect(FLinearColor(1.f, 0.78f, 0.2f, 0.95f), MenuX, Y, RowW, RowH);
				DrawText(Rows[i], FLinearColor(0.08f, 0.06f, 0.02f), MenuX + 14.f * UI, Y + 5.f * UI, Font, 1.4f * UI);
			}
			else
			{
				DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.40f), MenuX, Y, RowW, RowH);
				DrawText(Rows[i], FLinearColor(0.42f, 0.42f, 0.42f), MenuX + 14.f * UI, Y + 5.f * UI, Font, 1.4f * UI);
			}
		}

		// The attacks under the lit entry, with the chosen one marked.
		const TArray<FAttackDef>& All = PC->GetAttacks();
		const float SubX = MenuX + RowW + 16.f * UI, SubW = 250.f * UI, SubH = 28.f * UI;
		for (int32 i = 0; i < All.Num(); ++i)
		{
			const float Y = MenuY + i * (SubH + 4.f * UI);
			const bool bChosen = i == PC->GetAttackIndex();
			const bool bReach = !ARhythmCombatController::SpacingOn() || PC->GetDistance() <= All[i].Reach;
			DrawRect(FLinearColor(0.f, 0.f, 0.f, bChosen ? 0.70f : 0.35f), SubX, Y, SubW, SubH);
			if (bChosen)
			{
				DrawRect(FLinearColor(1.f, 0.78f, 0.2f), SubX, Y, 4.f * UI, SubH);
			}
			const FLinearColor Colour = !bChosen ? FLinearColor(0.5f, 0.5f, 0.5f)
				: bReach ? FLinearColor::White : FLinearColor(1.f, 0.5f, 0.3f);
			DrawText(FString::Printf(TEXT("%s%s"), *All[i].Name, bReach ? TEXT("") : TEXT("  (too far)")),
				Colour, SubX + 14.f * UI, Y + 4.f * UI, Font, 1.1f * UI);
		}
		DrawText(TEXT("Space: use     Left / Right: choose"), FLinearColor(0.8f, 0.8f, 0.8f),
			MenuX, MenuY + 3.f * (RowH + RowGap) + 2.f * UI, Font, 0.9f * UI);
	}

	// Warning over the enemy's head from the start of its turn until its first blow is settled.
	if (CVarHeadWarning.GetValueOnGameThread() != 0 && PC->GetState() == ERhythmState::EnemyTurn && PC->GetNextHit() == 0)
	{
		FVector Head;
		if (RhythmCombatStage::GetEnemyHead(Head))
		{
			const FVector Screen = Project(Head);
			if (Screen.Z > 0.f)
			{
				const float Since = static_cast<float>(FPlatformTime::Seconds() - PC->GetEnemyTurnStart());
				const float Pop = 1.f + 0.6f * FMath::Max(0.f, 1.f - Since / 0.25f); // lands big, settles
				const float Beat = 0.75f + 0.25f * FMath::Sin(Since * 14.f);
				// Kept below the top strip so it cannot hide behind the enemy's health bar.
				const float MarkY = FMath::Max(178.f * UI, Screen.Y - 46.f * UI * Pop);
				DrawCentredText(TEXT("!"), FLinearColor(1.f, 0.15f, 0.1f, Beat), Screen.X, MarkY, 4.f * UI * Pop);
			}
		}
	}

	// Win or lose screen.
	if (!PC->IsBusy() && !PC->IsCalibrating() && PC->IsFightOver())
	{
		const bool bFled = PC->DidEnemyFlee() || PC->DidHeroFlee();
		const bool bWon = !PC->IsHeroDefeated() && !bFled;
		const float PanelW = W * 0.6f, PanelH = 300.f * UI;
		const float PanelX = CentreX - PanelW * 0.5f, PanelY = H * 0.5f - PanelH * 0.5f;
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.92f), PanelX, PanelY, PanelW, PanelH);
		const FLinearColor Accent = bWon ? FLinearColor(0.3f, 0.9f, 0.3f) : bFled ? FLinearColor(1.f, 0.85f, 0.2f) : FLinearColor(0.95f, 0.3f, 0.3f);
		DrawRect(Accent, PanelX, PanelY, PanelW, 6.f * UI);

		DrawCentredText(bWon ? TEXT("VICTORY") : PC->DidEnemyFlee() ? TEXT("ENEMY FLED") : PC->DidHeroFlee() ? TEXT("YOU FLED") : TEXT("DEFEATED"),
			Accent, CentreX, PanelY + 28.f * UI, 4.f * UI);
		DrawCentredText(
			bWon ? FString::Printf(TEXT("%s beaten with %d of %d health left.  Experience %d, plus loot"),
					*PC->GetEnemyName(), PC->GetHeroHealth(), PC->GetHeroMaxHealth(), PC->GetXP())
				: bFled ? FString::Printf(TEXT("%s had %d of %d health left.  Experience %d, no loot"),
					*PC->GetEnemyName(), PC->GetEnemyHealth(), PC->GetEnemyMaxHealth(), PC->GetXP())
				: FString::Printf(TEXT("%s had %d of %d health left"), *PC->GetEnemyName(), PC->GetEnemyHealth(), PC->GetEnemyMaxHealth()),
			FLinearColor::White, CentreX, PanelY + 112.f * UI, 1.5f * UI);
		DrawCentredText(
			FString::Printf(TEXT("Combos: %d (%d full)      Parried: %d   Dodged: %d   Hits taken: %d      Meter: %d / %d"),
				PC->GetCombosUsed(), PC->GetFullCombos(), PC->GetParries(), PC->GetDodges(), PC->GetHitsTaken(),
				PC->GetMeter(), PC->GetMeterMax()),
			FLinearColor(0.85f, 0.85f, 0.85f), CentreX, PanelY + 160.f * UI, 1.2f * UI);
		DrawCentredText(TEXT("Start / Space: fight again        Back / LB / G: change enemy"),
			FLinearColor(1.f, 0.85f, 0.2f), CentreX, PanelY + 230.f * UI, 1.4f * UI);
	}
}
