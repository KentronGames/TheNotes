// (c) 2026 Kentron Cowboys. All rights reserved.

#include "TheNotePath.h"

#include "DynamicMeshBuilder.h"
#include "MaterialShared.h"
#include "PrimitiveSceneProxy.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "Components/BillboardComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Materials/Material.h"
#include "Materials/MaterialRenderProxy.h"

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

// Dashes of the other way, along the band.
static constexpr double DashLength = 80.0;

// The band floats this far over the points it is drawn through, which sit on the floor already.
static constexpr double BandLift = 2.0;

// Opaque enough to read over any floor, clear enough to see what it lies on.
static constexpr float BandOpacity = 0.85f;

// How far above the floor a snapped corner sits, so the band does not flicker into the ground.
static constexpr double FloorClearance = 6.0;

// How far up from a corner the floor search starts and how far down it looks.
static constexpr double SnapAbove = 150.0;
static constexpr double SnapBelow = 5000.0;

/** The flat direction from one point to another; zero when one stands over the other. */
FVector FlatDirection(const FVector& From, const FVector& To)
{
    FVector Direction = To - From;
    Direction.Z = 0.0;
    return Direction.GetSafeNormal();
}

/**
 * Draws the path as an arrow lying on the floor: a flat band along the walk, a wide head at its end. Built as a mesh
 * every frame the way the engine's own debug shapes are, in their translucent debug material, so it needs no asset.
 * Clicking the band selects the path - it is the path, there is no separate mark.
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
        // The debug material is translucent; said here because a dynamic mesh does not report it itself.
        Result.bSeparateTranslucency = Result.bNormalTranslucency = true;
        return Result;
    }

    virtual void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& ViewFamily, uint32 VisibilityMap, FMeshElementCollector& Collector) const override
    {
        if(Points.Num() < 2 || !GEngine || !GEngine->DebugMeshMaterial)
        {
            return;
        }

        FLinearColor Drawn = FLinearColor(Colour);
        Drawn.A = BandOpacity;

        for(int32 ViewIndex = 0; ViewIndex < Views.Num(); ++ViewIndex)
        {
            if(!(VisibilityMap & (1 << ViewIndex)))
            {
                continue;
            }

            FDynamicMeshBuilder Builder(Views[ViewIndex]->GetFeatureLevel());
            BuildArrow(Builder);

            FColoredMaterialRenderProxy* Material = new FColoredMaterialRenderProxy(GEngine->DebugMeshMaterial->GetRenderProxy(), Drawn);
            Collector.RegisterOneFrameMaterialProxy(Material);
            // In front of the world: the arrow is a note about the level, and a note that sinks into grass and
            // uneven floor is a note nobody reads. Following the floor below keeps its shape honest from above.
            Builder.GetMesh(FMatrix::Identity, Material, SDPG_Foreground, true, false, ViewIndex, Collector);
        }
    }

private:
    static void AddQuad(FDynamicMeshBuilder& Builder, const FVector& A, const FVector& B, const FVector& C, const FVector& D)
    {
        const int32 First = AddCorner(Builder, A);
        AddCorner(Builder, B);
        AddCorner(Builder, C);
        AddCorner(Builder, D);
        Builder.AddTriangle(First, First + 1, First + 2);
        Builder.AddTriangle(First, First + 2, First + 3);
    }

    static int32 AddCorner(FDynamicMeshBuilder& Builder, const FVector& Where)
    {
        return Builder.AddVertex(FVector3f(Where + FVector::UpVector * BandLift), FVector2f::ZeroVector, FVector3f(1.0f, 0.0f, 0.0f), FVector3f(0.0f, 1.0f, 0.0f), FVector3f(0.0f, 0.0f, 1.0f), FColor::White);
    }

    /** The sideways direction at a sample: across the band, averaged over the stretches on both sides of it. */
    FVector SideAt(const int32 Index) const
    {
        const FVector Along = FlatDirection(Points[FMath::Max(0, Index - 1)], Points[FMath::Min(Points.Num() - 1, Index + 1)]);
        return FVector::CrossProduct(FVector::UpVector, Along.IsNearlyZero() ? FVector::ForwardVector : Along);
    }

    void BuildArrow(FDynamicMeshBuilder& Builder) const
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
        const double Half = BodyWidth * 0.5;
        for(int32 Index = 1; Index < Points.Num() && Along[Index - 1] < BodyEnd; ++Index)
        {
            const double Middle = (Along[Index - 1] + FMath::Min(Along[Index], BodyEnd)) * 0.5;
            if(bDashed && FMath::Fmod(Middle, DashLength * 2.0) >= DashLength)
            {
                continue;
            }

            FVector Start = Points[Index - 1];
            FVector End = Points[Index];
            if(Along[Index] > BodyEnd)
            {
                const double Share = (BodyEnd - Along[Index - 1]) / FMath::Max(Along[Index] - Along[Index - 1], UE_KINDA_SMALL_NUMBER);
                End = FMath::Lerp(Start, End, Share);
            }
            const FVector SideStart = SideAt(Index - 1) * Half;
            const FVector SideEnd = SideAt(Index) * Half;
            AddQuad(Builder, Start - SideStart, Start + SideStart, End + SideEnd, End - SideEnd);
        }

        // The head: from its base on the band to the last point, pointing the way the last stretch goes.
        int32 BaseIndex = Points.Num() - 1;
        while(BaseIndex > 0 && Along[BaseIndex - 1] > BodyEnd)
        {
            --BaseIndex;
        }
        const double BaseShare = BaseIndex > 0 ? (BodyEnd - Along[BaseIndex - 1]) / FMath::Max(Along[BaseIndex] - Along[BaseIndex - 1], UE_KINDA_SMALL_NUMBER) : 0.0;
        const FVector Base = BaseIndex > 0 ? FMath::Lerp(Points[BaseIndex - 1], Points[BaseIndex], BaseShare) : Points[0];
        const FVector Tip = Points.Last();
        FVector Direction = FlatDirection(Base, Tip);
        if(Direction.IsNearlyZero())
        {
            Direction = FlatDirection(Points[0], Tip);
        }
        if(Direction.IsNearlyZero())
        {
            return;
        }
        const FVector Side = FVector::CrossProduct(FVector::UpVector, Direction) * (HeadWidth * 0.5);
        const int32 First = AddCorner(Builder, Base - Side);
        AddCorner(Builder, Base + Side);
        AddCorner(Builder, Tip);
        Builder.AddTriangle(First, First + 1, First + 2);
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
    UWorld* World = GetWorld();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(TheNotePathFloor), true, GetOwner());
    for(int32 Step = 0; Step <= Steps; ++Step)
    {
        FVector Point = GetLocationAtDistanceAlongSpline(Length * Step / Steps, ESplineCoordinateSpace::World);

        // Between two corners on the floor the straight line runs under a hump and over a dip; each sample is put on
        // the floor under it instead, so the band lies on the ground the way the walk does.
        FHitResult Hit;
        if(bFollowFloor && World && World->LineTraceSingleByChannel(Hit, Point + FVector::UpVector * TheNotePathLocal::SnapAbove, Point - FVector::UpVector * TheNotePathLocal::SnapAbove * 2.0, ECC_Visibility, Query))
        {
            Point.Z = Hit.ImpactPoint.Z + TheNotePathLocal::FloorClearance;
        }
        Points.Add(Point);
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
    Spline->bFollowFloor = !Record.bPathFree;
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
        // A handle dragged, or a corner typed in: the spline follows, and a finished drag puts the corner on the floor.
        ApplyCornersToSpline();
        if(Event.ChangeType != EPropertyChangeType::Interactive)
        {
            SnapToGround();
        }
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
