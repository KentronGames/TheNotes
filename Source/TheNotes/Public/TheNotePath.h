// (c) 2026 Kentron Cowboys. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/SplineComponent.h"

#include "TheNote.h"

#include "TheNotePath.generated.h"

/**
 * The spline a path note is edited by, drawn as a thick arrow instead of the engine's thin editor line.
 *
 * Its corners are the engine's own spline points, so moving them, Alt-dragging a new one out and deleting one is
 * the spline editing every level designer already knows. Drawn in the editor only.
 */
UCLASS(NotPlaceable, ClassGroup = "TheNotes", meta = (DisplayName = "DEV Note Path"))
class THENOTES_API UTheNotePathSpline : public USplineComponent
{
    GENERATED_BODY()

public:
    UTheNotePathSpline(const FObjectInitializer& ObjectInitializer);

    /** The arrow's colour. */
    UPROPERTY(Transient)
    FColor Colour = FColor(230, 40, 40);

    /** Whether the arrow is drawn dashed: another way the walk may go. */
    UPROPERTY(Transient)
    bool bDashed = false;

    virtual FPrimitiveSceneProxy* CreateSceneProxy() override;
    virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
    virtual void UpdateSpline() override;

    /** Points along the spline, a few centimetres apart, in world space - what the arrow is drawn through. */
    TArray<FVector> SampleWorld() const;
};

/**
 * A note that draws a route on the ground: a red arrow along the corners of its path, labels over its stretches.
 *
 * Stored like every note - its corners are part of its record - so it is never written into the map and two
 * people drawing paths merge as text.
 */
UCLASS(NotPlaceable, meta = (DisplayName = "DEV Note Path"))
class THENOTES_API ATheNotePath : public ATheNote
{
    GENERATED_BODY()

public:
    ATheNotePath();

    virtual FTheNoteRecord ToRecord() const override;
    virtual void ApplyRecord(const FTheNoteRecord& InRecord) override;

    /**
     * Puts every corner on the floor under it, a little above, unless the path is free. Answers whether anything
     * moved. A corner with no floor under it stays where it is.
     */
    bool SnapToGround();

    UTheNotePathSpline* GetSpline() const { return Spline; }

    /** The corners as the spline holds them now, in world space. */
    TArray<FVector> CornerLocations() const;

protected:
    virtual void OnConstruction(const FTransform& Transform) override;

#if WITH_EDITOR
    virtual void PostEditChangeProperty(struct FPropertyChangedEvent& Event) override;
#endif

private:
    /** Rebuilds the spline from the record's corners. */
    void ApplyPathToSpline();

    /** Takes the arrow's colour and style from the record and its kind. */
    void ApplyLook();

    UPROPERTY(VisibleAnywhere, Category = "Note")
    TObjectPtr<UTheNotePathSpline> Spline;
};
