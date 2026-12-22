// (c) 2026 Kentron Cowboys. All rights reserved.

#include "TheNoteReport.h"

#include "Dom/JsonObject.h"
#include "Misc/Compression.h"
#include "Misc/Crc.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace TheNoteReportLocal
{
constexpr int32 FormatVersion = 1;
constexpr int32 TitleLength = 80;

TArray<TSharedPtr<FJsonValue>> Numbers(const double X, const double Y, const double Z)
{
    return {MakeShared<FJsonValueNumber>(X), MakeShared<FJsonValueNumber>(Y), MakeShared<FJsonValueNumber>(Z)};
}

/** Three numbers under a name; false when they are not there. */
bool ReadNumbers(const FJsonObject& Object, const TCHAR* Field, double& X, double& Y, double& Z)
{
    const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
    return Object.TryGetArrayField(Field, Values) && Values->Num() == 3 && (*Values)[0]->TryGetNumber(X) && (*Values)[1]->TryGetNumber(Y) && (*Values)[2]->TryGetNumber(Z);
}

bool ReadVector(const FJsonObject& Object, const TCHAR* Field, FVector& Out)
{
    return ReadNumbers(Object, Field, Out.X, Out.Y, Out.Z);
}

bool ReadRotator(const FJsonObject& Object, const TCHAR* Field, FRotator& Out)
{
    return ReadNumbers(Object, Field, Out.Pitch, Out.Yaw, Out.Roll);
}

FString Describe(const FVector& Location)
{
    return FString::Printf(TEXT("X %.0f  Y %.0f  Z %.0f"), Location.X, Location.Y, Location.Z);
}

FString Describe(const FRotator& Rotation)
{
    return FString::Printf(TEXT("pitch %.0f  yaw %.0f"), FRotator::NormalizeAxis(Rotation.Pitch), FRotator::NormalizeAxis(Rotation.Yaw));
}

void Put16(TArray64<uint8>& Out, const uint16 Value)
{
    Out.Add(static_cast<uint8>(Value));
    Out.Add(static_cast<uint8>(Value >> 8));
}

void Put32(TArray64<uint8>& Out, const uint32 Value)
{
    Put16(Out, static_cast<uint16>(Value));
    Put16(Out, static_cast<uint16>(Value >> 16));
}
}

FString FTheNoteReport::GetTitle() const
{
    TArray<FString> Lines;
    Text.ParseIntoArrayLines(Lines);
    for(const FString& Line : Lines)
    {
        const FString Title = Line.TrimStartAndEnd();
        if(!Title.IsEmpty())
        {
            return Title.Len() > TheNoteReportLocal::TitleLength ? Title.Left(TheNoteReportLocal::TitleLength - 1) + TEXT("\u2026") : Title;
        }
    }
    return TEXT("Bug report");
}

FString FTheNoteReport::ToText() const
{
    using TheNoteReportLocal::Describe;

    FString Out = Text.TrimStartAndEnd();
    Out += TEXT("\n\n----------------------------------------\n");
    Out += FString::Printf(TEXT("%-16s%s UTC\n"), TEXT("time"), *CreatedUtc.ToString(TEXT("%Y-%m-%d %H:%M:%S")));
    Out += FString::Printf(TEXT("%-16s%s\n"), TEXT("level"), *Level);
    if(bHasPlayer)
    {
        Out += FString::Printf(TEXT("%-16s%s\n"), TEXT("player"), *Describe(PlayerLocation));
    }
    Out += FString::Printf(TEXT("%-16s%s, %s, fov %.0f\n"), TEXT("camera"), *Describe(CameraLocation), *Describe(CameraRotation), CameraFieldOfView);
    for(const TPair<FString, FString>& Fact : Facts)
    {
        Out += FString::Printf(TEXT("%-16s%s\n"), *Fact.Key, *Fact.Value);
    }

    if(Trail.Num() > 0)
    {
        Out += TEXT("\nWhere the player was before that:\n");
        for(const FTheNoteTrailPoint& Point : Trail)
        {
            Out += FString::Printf(TEXT("  -%3.0f s   %s   yaw %.0f   %.0f fps\n"), Point.SecondsAgo, *Describe(Point.Location), FRotator::NormalizeAxis(Point.View.Yaw), Point.FramesPerSecond);
        }
    }
    return Out;
}

FString FTheNoteReport::ToJson() const
{
    using namespace TheNoteReportLocal;

    const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetNumberField(TEXT("version"), FormatVersion);
    Root->SetStringField(TEXT("id"), Id.ToString(EGuidFormats::DigitsWithHyphens));
    Root->SetStringField(TEXT("text"), Text);
    Root->SetStringField(TEXT("created"), CreatedUtc.ToIso8601());
    Root->SetStringField(TEXT("level"), Level);
    Root->SetArrayField(TEXT("cameraLocation"), Numbers(CameraLocation.X, CameraLocation.Y, CameraLocation.Z));
    Root->SetArrayField(TEXT("cameraRotation"), Numbers(CameraRotation.Pitch, CameraRotation.Yaw, CameraRotation.Roll));
    Root->SetNumberField(TEXT("cameraFov"), CameraFieldOfView);
    if(bHasPlayer)
    {
        Root->SetArrayField(TEXT("playerLocation"), Numbers(PlayerLocation.X, PlayerLocation.Y, PlayerLocation.Z));
        Root->SetArrayField(TEXT("playerRotation"), Numbers(PlayerRotation.Pitch, PlayerRotation.Yaw, PlayerRotation.Roll));
    }

    TArray<TSharedPtr<FJsonValue>> FactValues;
    for(const TPair<FString, FString>& Fact : Facts)
    {
        const TSharedRef<FJsonObject> Value = MakeShared<FJsonObject>();
        Value->SetStringField(TEXT("name"), Fact.Key);
        Value->SetStringField(TEXT("value"), Fact.Value);
        FactValues.Add(MakeShared<FJsonValueObject>(Value));
    }
    Root->SetArrayField(TEXT("facts"), FactValues);

    TArray<TSharedPtr<FJsonValue>> TrailValues;
    for(const FTheNoteTrailPoint& Point : Trail)
    {
        const TSharedRef<FJsonObject> Value = MakeShared<FJsonObject>();
        Value->SetNumberField(TEXT("secondsAgo"), Point.SecondsAgo);
        Value->SetArrayField(TEXT("location"), Numbers(Point.Location.X, Point.Location.Y, Point.Location.Z));
        Value->SetArrayField(TEXT("view"), Numbers(Point.View.Pitch, Point.View.Yaw, Point.View.Roll));
        Value->SetNumberField(TEXT("fps"), Point.FramesPerSecond);
        TrailValues.Add(MakeShared<FJsonValueObject>(Value));
    }
    Root->SetArrayField(TEXT("trail"), TrailValues);

    FString Json;
    const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Json);
    FJsonSerializer::Serialize(Root, Writer);
    return Json;
}

bool FTheNoteReport::FromJson(const FString& Json, FTheNoteReport& OutReport, FString& OutError)
{
    using namespace TheNoteReportLocal;

    TSharedPtr<FJsonObject> Root;
    if(!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root.IsValid())
    {
        OutError = TEXT("report.json is not readable");
        return false;
    }

    int32 Version = 0;
    FString IdText;
    FTheNoteReport Report;
    if(!Root->TryGetNumberField(TEXT("version"), Version) || !Root->TryGetStringField(TEXT("id"), IdText) || !FGuid::Parse(IdText, Report.Id) || !Root->TryGetStringField(TEXT("level"), Report.Level) ||
        !ReadVector(*Root, TEXT("cameraLocation"), Report.CameraLocation) || !ReadRotator(*Root, TEXT("cameraRotation"), Report.CameraRotation))
    {
        OutError = TEXT("report.json is not a bug report: its id, level or camera is missing");
        return false;
    }
    if(Version > FormatVersion)
    {
        OutError = FString::Printf(TEXT("the report was written by a newer version of The Notes (%d, this one reads %d)"), Version, FormatVersion);
        return false;
    }

    Root->TryGetStringField(TEXT("text"), Report.Text);
    FString Created;
    if(Root->TryGetStringField(TEXT("created"), Created))
    {
        FDateTime::ParseIso8601(*Created, Report.CreatedUtc);
    }
    Root->TryGetNumberField(TEXT("cameraFov"), Report.CameraFieldOfView);
    Report.bHasPlayer = ReadVector(*Root, TEXT("playerLocation"), Report.PlayerLocation);
    ReadRotator(*Root, TEXT("playerRotation"), Report.PlayerRotation);

    const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
    if(Root->TryGetArrayField(TEXT("facts"), Values))
    {
        for(const TSharedPtr<FJsonValue>& Value : *Values)
        {
            const TSharedPtr<FJsonObject>* Fact = nullptr;
            if(Value->TryGetObject(Fact))
            {
                Report.AddFact((*Fact)->GetStringField(TEXT("name")), (*Fact)->GetStringField(TEXT("value")));
            }
        }
    }
    if(Root->TryGetArrayField(TEXT("trail"), Values))
    {
        for(const TSharedPtr<FJsonValue>& Value : *Values)
        {
            const TSharedPtr<FJsonObject>* Entry = nullptr;
            FTheNoteTrailPoint Point;
            if(Value->TryGetObject(Entry) && ReadVector(**Entry, TEXT("location"), Point.Location))
            {
                ReadRotator(**Entry, TEXT("view"), Point.View);
                (*Entry)->TryGetNumberField(TEXT("secondsAgo"), Point.SecondsAgo);
                (*Entry)->TryGetNumberField(TEXT("fps"), Point.FramesPerSecond);
                Report.Trail.Add(Point);
            }
        }
    }

    OutReport = MoveTemp(Report);
    return true;
}

void FTheNoteZip::Add(const FString& Name, const TConstArrayView64<uint8> Data)
{
    using namespace TheNoteReportLocal;

    constexpr uint16 Stored = 0;
    constexpr uint16 Deflated = 8;
    constexpr uint16 VersionNeeded = 20;
    constexpr uint16 NamesAreUtf8 = 1 << 11;

    const FTCHARToUTF8 NameBytes(*Name);
    const uint32 Crc = FCrc::MemCrc32(Data.GetData(), static_cast<int32>(Data.Num()));

    uint16 Method = Stored;
    TConstArrayView64<uint8> Payload = Data;
    TArray64<uint8> Compressed;
    if(Data.Num() > 0)
    {
        // Negative window bits: raw deflate, which is what a zip holds - no zlib header around it.
        int32 CompressedSize = FCompression::CompressMemoryBound(NAME_Zlib, static_cast<int32>(Data.Num()));
        Compressed.SetNumUninitialized(CompressedSize);
        if(FCompression::CompressMemory(NAME_Zlib, Compressed.GetData(), CompressedSize, Data.GetData(), static_cast<int32>(Data.Num()), COMPRESS_NoFlags, -DEFAULT_ZLIB_BIT_WINDOW) && CompressedSize < Data.Num())
        {
            Method = Deflated;
            Payload = TConstArrayView64<uint8>(Compressed.GetData(), CompressedSize);
        }
    }

    const FDateTime Now = FDateTime::Now();
    const uint16 Time = static_cast<uint16>((Now.GetSecond() / 2) | (Now.GetMinute() << 5) | (Now.GetHour() << 11));
    const uint16 Date = static_cast<uint16>(Now.GetDay() | (Now.GetMonth() << 5) | ((Now.GetYear() - 1980) << 9));

    // The fields a file's own header and its line in the directory share, in the same order.
    const auto PutCommon = [&](TArray64<uint8>& Out)
    {
        Put16(Out, VersionNeeded);
        Put16(Out, NamesAreUtf8);
        Put16(Out, Method);
        Put16(Out, Time);
        Put16(Out, Date);
        Put32(Out, Crc);
        Put32(Out, static_cast<uint32>(Payload.Num()));
        Put32(Out, static_cast<uint32>(Data.Num()));
        Put16(Out, static_cast<uint16>(NameBytes.Length()));
        Put16(Out, 0); // no extra field
    };

    const uint32 Offset = static_cast<uint32>(Bytes.Num());
    Put32(Bytes, 0x04034b50);
    PutCommon(Bytes);
    Bytes.Append(reinterpret_cast<const uint8*>(NameBytes.Get()), NameBytes.Length());
    Bytes.Append(Payload.GetData(), Payload.Num());

    Put32(Directory, 0x02014b50);
    Put16(Directory, VersionNeeded);
    PutCommon(Directory);
    Put16(Directory, 0); // no comment
    Put16(Directory, 0); // the only disk
    Put16(Directory, 0); // internal attributes
    Put32(Directory, 0); // external attributes
    Put32(Directory, Offset);
    Directory.Append(reinterpret_cast<const uint8*>(NameBytes.Get()), NameBytes.Length());
    ++Count;
}

void FTheNoteZip::AddText(const FString& Name, const FString& Text)
{
    const FTCHARToUTF8 Utf8(*Text);
    Add(Name, TConstArrayView64<uint8>(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length()));
}

TArray64<uint8> FTheNoteZip::Finish()
{
    using namespace TheNoteReportLocal;

    const uint32 DirectoryOffset = static_cast<uint32>(Bytes.Num());
    const uint32 DirectorySize = static_cast<uint32>(Directory.Num());
    Bytes.Append(Directory);
    Put32(Bytes, 0x06054b50);
    Put16(Bytes, 0);
    Put16(Bytes, 0);
    Put16(Bytes, Count);
    Put16(Bytes, Count);
    Put32(Bytes, DirectorySize);
    Put32(Bytes, DirectoryOffset);
    Put16(Bytes, 0); // no comment

    Directory.Reset();
    Count = 0;
    return MoveTemp(Bytes);
}
