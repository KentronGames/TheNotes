// (c) 2026 Kentron Cowboys. All rights reserved.

#include "TheNotePath.h"

#include "PrimitiveSceneProxy.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "Engine/World.h"

#include "TheNotesModule.h"
#include "TheNotesSettings.h"

namespace TheNotePathLocal
{
// How far apart the points the arrow is drawn through are. Fine enough that a curve reads as a curve.
static constexpr double SampleStep = 25.0;

// The arrow's line, in screen pixels, so it reads from across a level and does not swallow a corridor up close.
static constexpr float LineThickness = 4.0f;

// The head at the end, in world units: long enough to read the direction from a distance.
static constexpr double HeadLength = 90.0;
static constexpr double HeadHalfAngleDegrees = 28.0;

// The small chevrons along the way that say which way the walk goes on a long stretch.
static constexpr double ChevronSpacing = 450.0;
static constexpr double ChevronLength = 45.0;

// Dashes of the other way.
static constexpr double DashLength = 70.0;

// How far above the floor a snapped corner sits, so the line does not flicker into the ground.
static constexpr double FloorClearance = 8.0;

// How far up from a corner the floor search starts and how far down it looks.
static constexpr double SnapAbove = 150.0;
static constexpr double SnapBelow = 5000.0;

/** The flat direction of the last stretch, or the spline's own when the path is vertical. */
FVector FlatDirection(const FVector& From, const FVector& To)
{
    FVector Direction = To - From;
    Direction.Z = 0.0;
    return Direction.GetSafeNormal();
}

class FTheNotePathSceneProxy final : public FPrimitiveSceneProxy
{
public:
    FTheNotePathSceneProxy(const UTheNotePathSpline* Component)
        : FPrimitiveSceneProxy(Component)
        , Points(Component->SampleWorld())
        , Colour(Component->Colour)
        , bDashed(Component->bDashed)
    {
        bWillEverBeLit = false;
    }

    virtual SIZE_T GetTypeHash() const override
    {
        static size_t UniquePointer;
        return reinterpret_cast<size_t>(&UniquePointer);
    }

    virtual uint32 GetMemoryFootprint() const override { return sizeof(*this) + GetAllocatedSize(); }

    uint32 GetAllocatedSize() const { return FPrimitiveSceneProxy::GetAllocatedSize() + Points.GetAllocatedSize(); }

    virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override
    {
        FPrimitiveViewRelevance Result;
        Result.bDrawRelevance = IsShown(View);
        Result.bDynamicRelevance = true;
        Result.bShadowRelevance = false;
        Result.bEditorPrimitiveRelevance = UseEditorCompositing(View);
        return Result;
    }

    virtual void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& ViewFamily, uint32 VisibilityMap, FMeshElementCollector& Collector) const override
    {
        if(Points.Num() < 2)
        {
            return;
        }

        const FLinearColor Drawn = FLinearColor(Colour);
        for(int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
        {
            if(!(VisibilityMap & (1 << ViewIndex)))
            {
                continue;
            }

            FPrimitiveDrawInterface* PDI = Collector.GetPDI(ViewIndex);
            const auto Line = [PDI, &Drawn](const FVector& A, const FVector& B) { PDI->DrawLine(A, B, Drawn, SDPG_World, LineThickness, 0.0f, true); };

            double Travelled = 0.0;
            double NextChevron = ChevronSpacing;
            for(int32 PointIndex = 1; PointIndex < Points.Num(); ++PointIndex)
            {
                const FVector& A = Points[PointIndex - 1];
                const FVector& B = Points[PointIndex];
                const double Stretch = FVector::Dist(A, B);

                // Dashing by the distance travelled, not by sample: the samples are not all the same length, and a
                // dash pattern that restarts at every one of them reads as noise.
                const bool bDrawn = !bDashed || FMath::Fmod(Travelled + Stretch * 0.5, DashLength * 2.0) < DashLength;
                if(bDrawn)
                {
                    Line(A, B);
                }

                Travelled += Stretch;
                if(Travelled >= NextChevron && PointIndex < Points.Num() - 1)
                {
                    NextChevron += ChevronSpacing;
                    DrawHead(Line, A, B, ChevronLength);
                }
            }

            DrawHead(Line, Points[Points.Num() - 2], Points.Last(), HeadLength);
        }
    }

private:
    template<typename LineType>
    static void DrawHead(const LineType& Line, const FVector& From, const FVector& Tip, const double Length)
    {
        const FVector Direction = FlatDirection(From, Tip);
        if(Direction.IsNearlyZero())
        {
            return;
        }
        const FVector Back = -Direction * Length;
        Line(Tip, Tip + Back.RotateAngleAxis(HeadHalfAngleDegrees, FVector::UpVector));
        Line(Tip, Tip + Back.RotateAngleAxis(-HeadHalfAngleDegrees, FVector::UpVector));
    }

    TArray<FVector> Points;
    FColor Colour;
    bool bDashed = false;
};
}

UTheNotePathSpline::UTheNotePathSpline(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
    bIsEditorOnly = true;
    SetHiddenInGame(true);
    SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SetGenerateOverlapEvents(false);
    CastShadow = false;
}

TArray<FVector> UTheNotePathSpline::SampleWorld() const
{
    TArray<FVector> Points;
    const double Length = GetSplineLength();
    if(GetNumberOfSplinePoints() < 2 || Length <= UE_KINDA_SMALL_NUMBER)
    {
        return Points;
    }

    const int32 Steps = FMath::Max(1, FMath::CeilToInt(Length / TheNotePathLocal::SampleStep));
    Points.Reserve(Steps + 1);
    for(int32 Step = 0; Step <= Steps; ++Step)
    {
        Points.Add(GetLocationAtDistanceAlongSpline(Length * Step / Steps, ESplineCoordinateSpace::World));
    }
    return Points;
}

FPrimitiveSceneProxy* UTheNotePathSpline::CreateSceneProxy()
{
    return new TheNotePathLocal::FTheNotePathSceneProxy(this);
}

FBoxSphereBounds UTheNotePathSpline::CalcBounds(const FTransform& LocalToWorld) const
{
    // Widened by the arrow head, which reaches past the last corner's own point.
    return Super::CalcBounds(LocalToWorld).ExpandBy(TheNotePathLocal::HeadLength);
}

void UTheNotePathSpline::UpdateSpline()
{
    Super::UpdateSpline();

    // The arrow is baked into the proxy from the spline's points; a corner moved, added or removed has to rebuild it.
    MarkRenderStateDirty();
    UpdateBounds();
}

ATheNotePath::ATheNotePath()
{
    Spline = CreateDefaultSubobject<UTheNotePathSpline>(TEXT("Path"));
    Spline->SetupAttachment(RootComponent);
    Spline->ClearSplinePoints(true);
}

TArray<FVector> ATheNotePath::CornerLocations() const
{
    TArray<FVector> Corners;
    const int32 Count = Spline->GetNumberOfSplinePoints();
    Corners.Reserve(Count);
    for(int32 Index = 0; Index < Count; ++Index)
    {
        Corners.Add(Spline->GetLocationAtSplinePoint(Index, ESplineCoordinateSpace::World));
    }
    return Corners;
}

FTheNoteRecord ATheNotePath::ToRecord() const
{
    FTheNoteRecord Out = Super::ToRecord();
    const TArray<FVector> Corners = CornerLocations();

    // The labels belong to stretches, and the spline knows nothing about them: a corner added or removed in the
    // viewport would shift every label after it by one. Same count keeps them by index; a different count gives
    // each corner the label of the old corner standing where it stands, and a new corner none.
    TArray<FTheNotePathPoint> Path;
    Path.Reserve(Corners.Num());
    for(int32 Index = 0; Index < Corners.Num(); ++Index)
    {
        FTheNotePathPoint Point;
        Point.Location = Corners[Index];
        if(Corners.Num() == Record.Path.Num())
        {
            Point.Label = Record.Path[Index].Label;
        }
        else if(const FTheNotePathPoint* Old = Record.Path.FindByPredicate([&Point](const FTheNotePathPoint& Each) { return FVector::DistSquared(Each.Location, Point.Location) < 50.0 * 50.0; }))
        {
            Point.Label = Old->Label;
        }
        Path.Add(MoveTemp(Point));
    }
    if(Path.Num() > 0)
    {
        Out.Path = MoveTemp(Path);
    }
    return Out;
}

void ATheNotePath::ApplyRecord(const FTheNoteRecord& InRecord)
{
    Super::ApplyRecord(InRecord);
    ApplyPathToSpline();
    ApplyLook();
}

void ATheNotePath::ApplyPathToSpline()
{
    if(Record.Path.Num() == 0)
    {
        return;
    }

    TArray<FVector> Corners;
    Corners.Reserve(Record.Path.Num());
    for(const FTheNotePathPoint& Point : Record.Path)
    {
        Corners.Add(Point.Location);
    }
    Spline->SetSplinePoints(Corners, ESplineCoordinateSpace::World, true);
}

void ATheNotePath::ApplyLook()
{
    const FTheNoteKind* Kind = UTheNotesSettings::FindKind(Record.Kind);
    Spline->Colour = Record.bOverrideIconTint ? Record.IconTint : Kind ? Kind->Tint : FColor(230, 40, 40);
    Spline->bDashed = Record.PathStyle == ETheNotePathStyle::Dashed;
    Spline->MarkRenderStateDirty();
}

bool ATheNotePath::SnapToGround()
{
    UWorld* World = GetWorld();
    if(Record.bPathFree || !World)
    {
        return false;
    }

    FCollisionQueryParams Query(SCENE_QUERY_STAT(TheNotePathSnap), true, this);
    bool bMoved = false;
    const int32 Count = Spline->GetNumberOfSplinePoints();
    for(int32 Index = 0; Index < Count; ++Index)
    {
        const FVector Corner = Spline->GetLocationAtSplinePoint(Index, ESplineCoordinateSpace::World);
        FHitResult Hit;
        const FVector Start = Corner + FVector::UpVector * TheNotePathLocal::SnapAbove;
        const FVector End = Corner - FVector::UpVector * TheNotePathLocal::SnapBelow;
        if(!World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Query))
        {
            continue;
        }

        const double Wanted = Hit.ImpactPoint.Z + TheNotePathLocal::FloorClearance;
        if(FMath::Abs(Wanted - Corner.Z) > 1.0)
        {
            Spline->SetLocationAtSplinePoint(Index, FVector(Corner.X, Corner.Y, Wanted), ESplineCoordinateSpace::World, false);
            bMoved = true;
        }
    }

    if(bMoved)
    {
        Spline->UpdateSpline();
    }
    return bMoved;
}

void ATheNotePath::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    ApplyLook();
}

#if WITH_EDITOR
void ATheNotePath::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
    // A corner typed into the details panel moves the spline; a style or a colour changes the arrow.
    ApplyPathToSpline();
    Super::PostEditChangeProperty(Event);
}
#endif
