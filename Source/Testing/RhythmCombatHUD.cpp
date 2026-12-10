#include "RhythmCombatHUD.h"

#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "HAL/PlatformTime.h"
#include "RhythmCombatController.h"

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

	// Backdrop so the track reads against any level.
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.55f), 0.f, 0.f, W, H);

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

	// Track.
	const float TrackY = H * 0.5f;
	const float TrackH = 90.f * UI;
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
	const float NoteSize = 64.f * UI;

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
				DrawCentredText(TEXT("ALTERED!"), FLinearColor(1.f, 0.85f, 0.2f), CentreX, TrackY - TrackH * 0.5f - 120.f * UI, 2.2f * UI);
				const float Border = 6.f * UI;
				DrawRect(FLinearColor::White, X - NoteSize * 0.5f - Border, TrackY - NoteSize * 0.5f - Border,
					NoteSize + Border * 2.f, NoteSize + Border * 2.f);
			}
			DrawRect(ButtonColour(Button), X - NoteSize * 0.5f, TrackY - NoteSize * 0.5f, NoteSize, NoteSize);
			DrawCentredText(ButtonLabel(Button), FLinearColor::White, X, TrackY - 16.f * UI, 2.f * UI);
		}
	}

	// Enemy attack: each hit waits at the far end while it winds up, then flies to the hit line.
	if (PC->GetState() == ERhythmState::EnemyTurn)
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
			DrawCentredText(TEXT("!"), FLinearColor::White, X, TrackY - 16.f * UI, 2.f * UI);
		}
		DrawCentredText(TEXT("S / RB: parry (yellow band)      A / gamepad B: dodge (blue band)"),
			FLinearColor(0.85f, 0.85f, 0.85f), CentreX, TrackY - TrackH * 0.5f - 34.f * UI, 1.2f * UI);
	}

	// Hero health and the last defence result.
	{
		const float BarW = W * 0.3f, BarH = 18.f * UI;
		const float BarX = CentreX - BarW * 0.5f, BarY = H - 172.f * UI;
		const float Pct = static_cast<float>(PC->GetHeroHealth()) / FMath::Max(1, PC->GetHeroMaxHealth());
		DrawRect(FLinearColor(0.15f, 0.15f, 0.15f), BarX, BarY, BarW, BarH);
		DrawRect(FLinearColor(0.15f, 0.70f, 0.25f), BarX, BarY, BarW * Pct, BarH);
		DrawText(FString::Printf(TEXT("Hero  %d / %d"), PC->GetHeroHealth(), PC->GetHeroMaxHealth()),
			FLinearColor::White, BarX + BarW + 14.f * UI, BarY - 3.f * UI, GEngine->GetLargeFont(), 1.1f * UI);
		if (!PC->GetDefenceText().IsEmpty())
		{
			DrawCentredText(PC->GetDefenceText(), FLinearColor(1.f, 0.85f, 0.2f), CentreX, BarY - 40.f * UI, 1.5f * UI);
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
		const float RowY = TrackY + TrackH * 0.5f + 40.f * UI;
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
			DrawCentredText(ButtonLabel(Button), Colour, X, RowY, 2.f * UI);
			DrawCentredText(Detail, Colour, X, RowY + 40.f * UI, 1.1f * UI);
		}
	}

	// Message and prompts.
	DrawCentredText(PC->GetStatusText(), FLinearColor::White, CentreX, TrackY - TrackH * 0.5f - 70.f * UI, 1.8f * UI);
	if (PC->IsCalibrating())
	{
		DrawCentredText(TEXT("Timing test: tap any combo key as each marker reaches the line. The first 4 taps are warm-up and are not counted."),
			FLinearColor(0.85f, 0.85f, 0.85f), CentreX, H - 130.f * UI, 1.2f * UI);
	}
	else
	{
		DrawCentredText(
			FString::Printf(TEXT("Attack: %s   (%d presses, %d ms a beat)   Full combo: %d damage   One short: %d"),
				*Attack.Name, Attack.Notes.Num(), FMath::RoundToInt(Attack.BeatMs),
				Attack.FullDamage, Attack.DamageFor(Attack.Notes.Num() - 1)),
			FLinearColor(0.85f, 0.85f, 0.85f), CentreX, H - 130.f * UI, 1.3f * UI);
	}
	if (!PC->IsBusy())
	{
		DrawCentredText(PC->IsCalibrating()
				? TEXT("Start / Space: back to the fight     C: run the timing test again")
				: TEXT("Start / Space: attack     Arrows left/right: change attack     G: change enemy     C: timing test"),
			FLinearColor(0.75f, 0.75f, 0.75f), CentreX, H - 90.f * UI, 1.1f * UI);
		DrawCentredText(TEXT("Keyboard: Q W E R D F = combo presses     S = parry     A = dodge"),
			FLinearColor(0.6f, 0.6f, 0.6f), CentreX, H - 62.f * UI, 1.0f * UI);
	}
	DrawCentredText(
		FString::Printf(TEXT("Hit window: %d ms either side      Timing allowance: %d ms      Combos: %d (%d full)"),
			FMath::RoundToInt(ARhythmCombatController::HitWindowMs()), FMath::RoundToInt(ARhythmCombatController::InputOffsetMs()),
			PC->GetCombosUsed(), PC->GetFullCombos()),
		FLinearColor(0.6f, 0.6f, 0.6f), CentreX, H - 34.f * UI, 1.0f * UI);

	// Win or lose screen.
	if (!PC->IsBusy() && !PC->IsCalibrating() && (PC->IsEnemyDefeated() || PC->IsHeroDefeated()))
	{
		const bool bWon = !PC->IsHeroDefeated();
		const float PanelW = W * 0.6f, PanelH = 300.f * UI;
		const float PanelX = CentreX - PanelW * 0.5f, PanelY = H * 0.5f - PanelH * 0.5f;
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.92f), PanelX, PanelY, PanelW, PanelH);
		DrawRect(bWon ? FLinearColor(0.3f, 0.9f, 0.3f) : FLinearColor(0.9f, 0.2f, 0.2f), PanelX, PanelY, PanelW, 6.f * UI);

		DrawCentredText(bWon ? TEXT("VICTORY") : TEXT("DEFEATED"),
			bWon ? FLinearColor(0.3f, 0.9f, 0.3f) : FLinearColor(0.95f, 0.3f, 0.3f), CentreX, PanelY + 28.f * UI, 4.f * UI);
		DrawCentredText(
			bWon ? FString::Printf(TEXT("%s beaten with %d of %d health left"), *PC->GetEnemyName(), PC->GetHeroHealth(), PC->GetHeroMaxHealth())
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
