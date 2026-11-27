// (c) 2026 Kentron Cowboys. All rights reserved.

#include "TheNotePath.h"

#include "PrimitiveSceneProxy.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "Components/BillboardComponent.h"
#include "Engine/World.h"

#include "TheNotesModule.h"
#include "TheNotesSettings.h"

namespace TheNotePathLocal
{
// How far apart the points the arrow is drawn through are. Fine enough that a curve reads as a curve.
static constexpr double SampleStep = 25.0;

// The arrow is a band lying on the floor: as wide as a person's shoulders, so it reads as a way to walk.
static constexpr double BodyWidth = 50.0;

// The head at the end: wider than the band and long enough to read the direction from across a room.
static constexpr double HeadWidth = 130.0;
static constexpr double HeadLength = 140.0;

// How much of a short path the head may take, so a short arrow is still mostly band.
static constexpr double HeadShareOfShortPath = 0.45;

// How many narrowing slices the head is drawn in: enough that its sides read as straight.
static constexpr int32 HeadSlices = 12;

// Dashes of the other way, along the band.
static constexpr double DashLength = 80.0;

/**
 * Draws the path as an arrow standing in the scene: a red band half a metre wide through its corners and a wide head at
 * its end, drawn as wide lines in front of the world, so it needs no asset and nothing hides it. Clicking the band
 * selects the path - it is the path, there is no separate mark.
 */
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

            // Wide lines, world units across, in front of the world: the line batch is the one way an editor drawing
            // is filled in reliably in front of everything - a mesh in the foreground group got only its selection
            // outline drawn, never its colour.
            FPrimitiveDrawInterface* PDI = Collector.GetPDI(ViewIndex);
            const auto Band = [PDI, &Drawn](const FVector& A, const FVector& B, const double Width) { PDI->DrawLine(A, B, Drawn, SDPG_Foreground, static_cast<float>(Width), 0.0f, false); };
            DrawArrow(Band);
        }
    }

private:
    template<typename BandType>
    void DrawArrow(const BandType& Band) const
    {
        // Where along the walk each sample stands.
        TArray<double> Along;
        Along.Reserve(Points.Num());
        Along.Add(0.0);
        for(int32 Index = 1; Index < Points.Num(); ++Index)
        {
            Along.Add(Along.Last() + FVector::Dist(Points[Index - 1], Points[Index]));
        }
        const double Total = Along.Last();
        const double Head = FMath::Min(HeadLength, Total * HeadShareOfShortPath);
        const double BodyEnd = Total - Head;

        // The band, stretch by stretch up to the head's base; a dashed band leaves every other dash out.
        for(int32 Index = 1; Index < Points.Num() && Along[Index - 1] < BodyEnd; ++Index)
        {
            const double Middle = (Along[Index - 1] + FMath::Min(Along[Index], BodyEnd)) * 0.5;
            if(bDashed && FMath::Fmod(Middle, DashLength * 2.0) >= DashLength)
            {
                continue;
            }
            FVector End = Points[Index];
            if(Along[Index] > BodyEnd)
            {
                const double Share = (BodyEnd - Along[Index - 1]) / FMath::Max(Along[Index] - Along[Index - 1], UE_KINDA_SMALL_NUMBER);
                End = FMath::Lerp(Points[Index - 1], End, Share);
            }
            Band(Points[Index - 1], End, BodyWidth);
        }

        // The head: from its base to the last point, in slices that narrow to the tip.
        int32 BaseIndex = Points.Num() - 1;
        while(BaseIndex > 0 && Along[BaseIndex - 1] > BodyEnd)
        {
            --BaseIndex;
        }
        const double BaseShare = BaseIndex > 0 ? (BodyEnd - Along[BaseIndex - 1]) / FMath::Max(Along[BaseIndex] - Along[BaseIndex - 1], UE_KINDA_SMALL_NUMBER) : 0.0;
        const FVector Base = BaseIndex > 0 ? FMath::Lerp(Points[BaseIndex - 1], Points[BaseIndex], BaseShare) : Points[0];
        const FVector Tip = Points.Last();
        for(int32 Slice = 0; Slice < HeadSlices; ++Slice)
        {
            const double From = static_cast<double>(Slice) / HeadSlices;
            const double To = static_cast<double>(Slice + 1) / HeadSlices;
            Band(FMath::Lerp(Base, Tip, From), FMath::Lerp(Base, Tip, To), FMath::Max(HeadWidth * (1.0 - (From + To) * 0.5), 2.0));
        }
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

    // A corner moved on the spline itself moves its handle too.
    if(ATheNotePath* Path = Cast<ATheNotePath>(GetOwner()))
    {
        Path->SyncCornersFromSpline();
    }
}

ATheNotePath::ATheNotePath()
{
    Spline = CreateDefaultSubobject<UTheNotePathSpline>(TEXT("Path"));
    Spline->SetupAttachment(RootComponent);
    Spline->ClearSplinePoints(true);
}

TArray<FVector> ATheNotePath::CornerLocations() const
{
    TArray<FVector> InWorld;
    const int32 Count = Spline->GetNumberOfSplinePoints();
    InWorld.Reserve(Count);
    for(int32 Index = 0; Index < Count; ++Index)
    {
        InWorld.Add(Spline->GetLocationAtSplinePoint(Index, ESplineCoordinateSpace::World));
    }
    return InWorld;
}

FTheNoteRecord ATheNotePath::ToRecord() const
{
    FTheNoteRecord Out = Super::ToRecord();
    const TArray<FVector> InWorld = CornerLocations();

    // The labels belong to stretches, and the spline knows nothing about them: a corner added or removed in the
    // viewport would shift every label after it by one. Same count keeps them by index; a different count gives
    // each corner the label of the old corner standing where it stands, and a new corner none.
    TArray<FTheNotePathPoint> Path;
    Path.Reserve(InWorld.Num());
    for(int32 Index = 0; Index < InWorld.Num(); ++Index)
    {
        FTheNotePathPoint Point;
        Point.Location = InWorld[Index];
        if(InWorld.Num() == Record.Path.Num())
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

    TArray<FVector> World;
    World.Reserve(Record.Path.Num());
    for(const FTheNotePathPoint& Point : Record.Path)
    {
        World.Add(Point.Location);
    }
    {
        TGuardValue<bool> Syncing(bSyncing, true);
        Spline->SetSplinePoints(World, ESplineCoordinateSpace::World, true);
    }
    SyncCornersFromSpline();
}

void ATheNotePath::ApplyCornersToSpline()
{
    if(Corners.Num() < 2 || bSyncing)
    {
        return;
    }
    TArray<FVector> World;
    World.Reserve(Corners.Num());
    for(const FVector& Corner : Corners)
    {
        World.Add(GetActorTransform().TransformPosition(Corner));
    }
    TGuardValue<bool> Syncing(bSyncing, true);
    Spline->SetSplinePoints(World, ESplineCoordinateSpace::World, true);
}

void ATheNotePath::SyncCornersFromSpline()
{
    if(bSyncing)
    {
        return;
    }
    const FTransform Transform = GetActorTransform();
    Corners.Reset();
    for(const FVector& Corner : CornerLocations())
    {
        Corners.Add(Transform.InverseTransformPosition(Corner));
    }
}

void ATheNotePath::ApplyLook()
{
    const FTheNoteKind* Kind = UTheNotesSettings::FindKind(Record.Kind);
    Spline->Colour = Record.bOverrideIconTint ? Record.IconTint : Kind ? Kind->Tint : FColor(230, 40, 40);
    Spline->bDashed = Record.PathStyle == ETheNotePathStyle::Dashed;
    Spline->MarkRenderStateDirty();
}

void ATheNotePath::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    ApplyLook();

#if WITH_EDITORONLY_DATA
    // A path is the arrow on the floor and nothing else: a mark at its start would stand in front of what it draws.
    // The band itself is what is clicked and hovered.
    if(UBillboardComponent* Sprite = GetSprite())
    {
        Sprite->SetVisibility(false);
    }
#endif
}

#if WITH_EDITOR
void ATheNotePath::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
    const FName Member = Event.MemberProperty ? Event.MemberProperty->GetFName() : NAME_None;
    const FName Changed = Event.GetPropertyName();

    if(Member == GET_MEMBER_NAME_CHECKED(ATheNotePath, Corners))
    {
        // A handle dragged, or a corner typed in: the spline follows, and the corner stays exactly where it was put.
        ApplyCornersToSpline();
    }
    else if(Changed == GET_MEMBER_NAME_CHECKED(FTheNotePathPoint, Location))
    {
        // A corner's coordinates typed into the record.
        ApplyPathToSpline();
    }
    // Anything else - the title, the text, a label, the style - leaves the corners where the viewport put them: the
    // record's corners are only written at the next save, and applying them here would undo a drag not yet saved.
    Super::PostEditChangeProperty(Event);
}
#endif
