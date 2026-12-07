// (c) 2026 Kentron Cowboys. All rights reserved.

#include "TheNoteStore.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#include "TheNotesModule.h"
#include "TheNotesSettings.h"

namespace TheNoteStoreKeys
{
static const TCHAR* Author = TEXT("author");
static const TCHAR* Level = TEXT("level");
// On the entry, not on the file: one assets file carries comments on many assets, while one level
// file carries notes standing in one level. Its presence is what tells the two kinds of record apart.
static const TCHAR* Asset = TEXT("asset");
static const TCHAR* Notes = TEXT("notes");
static const TCHAR* Id = TEXT("id");
static const TCHAR* Title = TEXT("title");
static const TCHAR* Body = TEXT("body");
static const TCHAR* Collection = TEXT("collection");
static const TCHAR* Location = TEXT("location");
static const TCHAR* X = TEXT("x");
static const TCHAR* Y = TEXT("y");
static const TCHAR* Z = TEXT("z");
static const TCHAR* ShowInGame = TEXT("showInGame");
// Written only by a note that overrides its colour, so its PRESENCE is the override flag and a file
// of ordinary notes gains no line. Hex, because that is the form a person reading a diff recognises.
static const TCHAR* IconTint = TEXT("iconTint");
static const TCHAR* CreatedAt = TEXT("createdAt");
// Everything below is written only when it says something, so a file of ordinary notes gains no line.
static const TCHAR* Kind = TEXT("kind");
static const TCHAR* Folder = TEXT("folder");
static const TCHAR* Status = TEXT("status");
static const TCHAR* Links = TEXT("links");
static const TCHAR* Label = TEXT("label");
static const TCHAR* Actor = TEXT("actor");
static const TCHAR* ActorGuid = TEXT("actorGuid");
static const TCHAR* Note = TEXT("note");
static const TCHAR* At = TEXT("at");
static const TCHAR* Thread = TEXT("thread");
static const TCHAR* Text = TEXT("text");
static const TCHAR* Path = TEXT("path");
static const TCHAR* PathStyle = TEXT("pathStyle");
static const TCHAR* PathLook = TEXT("pathLook");
static const TCHAR* When = TEXT("when");
static const TCHAR* Code = TEXT("code");
static const TCHAR* Source = TEXT("source");
static const TCHAR* Radius = TEXT("radius");
static const TCHAR* Tension = TEXT("tension");
static const TCHAR* Facing = TEXT("facing");
static const TCHAR* Order = TEXT("order");
static const TCHAR* Dashed = TEXT("dashed");
static const TCHAR* UpdatedAt = TEXT("updatedAt");
}

namespace TheNoteStoreLocal
{
TSharedRef<FJsonObject> WriteVector(const FVector& Vector)
{
    TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
    Object->SetNumberField(TheNoteStoreKeys::X, Vector.X);
    Object->SetNumberField(TheNoteStoreKeys::Y, Vector.Y);
    Object->SetNumberField(TheNoteStoreKeys::Z, Vector.Z);
    return Object;
}

void ReadVector(const FJsonObject& Object, FVector& Out)
{
    Object.TryGetNumberField(TheNoteStoreKeys::X, Out.X);
    Object.TryGetNumberField(TheNoteStoreKeys::Y, Out.Y);
    Object.TryGetNumberField(TheNoteStoreKeys::Z, Out.Z);
}

/** Calls Each for every object in an array field, skipping anything that is not an object. */
template<typename FunctionType>
void ForEachObject(const FJsonObject& Entry, const TCHAR* Field, FunctionType Each)
{
    const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
    if(!Entry.TryGetArrayField(Field, Array) || !Array)
    {
        return;
    }
    for(const TSharedPtr<FJsonValue>& Value : *Array)
    {
        const TSharedPtr<FJsonObject>* Object = nullptr;
        if(Value.IsValid() && Value->TryGetObject(Object) && Object)
        {
            Each(**Object);
        }
    }
}

void ReadExtras(const FJsonObject& Entry, FTheNoteRecord& Record)
{
    FString Text;
    if(Entry.TryGetStringField(TheNoteStoreKeys::Kind, Text))
    {
        Record.Kind = FName(*Text);
    }
    if(Entry.TryGetStringField(TheNoteStoreKeys::Folder, Text))
    {
        Record.Folder = FName(*Text);
    }
    Entry.TryGetStringField(TheNoteStoreKeys::Status, Record.Status);
    Entry.TryGetStringField(TheNoteStoreKeys::When, Record.When);
    Entry.TryGetStringField(TheNoteStoreKeys::Code, Record.Code);
    Entry.TryGetStringField(TheNoteStoreKeys::Source, Record.Source);
    double Number = 0.0;
    if(Entry.TryGetNumberField(TheNoteStoreKeys::Radius, Number))
    {
        Record.Radius = static_cast<float>(Number);
    }
    if(Entry.TryGetNumberField(TheNoteStoreKeys::Tension, Number))
    {
        Record.Tension = FMath::Clamp(static_cast<int32>(Number), 0, 3);
    }
    if(Entry.TryGetNumberField(TheNoteStoreKeys::Order, Number))
    {
        Record.Order = FMath::Max(0, static_cast<int32>(Number));
    }
    if(Entry.TryGetNumberField(TheNoteStoreKeys::Facing, Number))
    {
        Record.bFacing = true;
        Record.FacingYaw = static_cast<float>(Number);
    }

    ForEachObject(Entry, TheNoteStoreKeys::Links,
        [&Record](const FJsonObject& Object)
        {
            FTheNoteLink Link;
            FString Field;
            Object.TryGetStringField(TheNoteStoreKeys::Label, Link.Label);
            if(Object.TryGetStringField(TheNoteStoreKeys::Actor, Field))
            {
                Link.Actor = TSoftObjectPtr<AActor>(FSoftObjectPath(Field));
            }
            if(Object.TryGetStringField(TheNoteStoreKeys::ActorGuid, Field))
            {
                FGuid::Parse(Field, Link.ActorGuid);
            }
            if(Object.TryGetStringField(TheNoteStoreKeys::Note, Field))
            {
                FGuid::Parse(Field, Link.Note);
            }
            const TSharedPtr<FJsonObject>* At = nullptr;
            if(Object.TryGetObjectField(TheNoteStoreKeys::At, At) && At)
            {
                ReadVector(**At, Link.TargetLocation);
            }
            Record.Links.Add(MoveTemp(Link));
        });

    ForEachObject(Entry, TheNoteStoreKeys::Thread,
        [&Record](const FJsonObject& Object)
        {
            FTheNoteReply Reply;
            FString Stamp;
            Object.TryGetStringField(TheNoteStoreKeys::Author, Reply.Author);
            Object.TryGetStringField(TheNoteStoreKeys::Text, Reply.Text);
            if(Object.TryGetStringField(TheNoteStoreKeys::At, Stamp))
            {
                FDateTime::ParseIso8601(*Stamp, Reply.At);
            }
            Record.Thread.Add(MoveTemp(Reply));
        });

    ForEachObject(Entry, TheNoteStoreKeys::Path,
        [&Record](const FJsonObject& Object)
        {
            FTheNotePathPoint Point;
            ReadVector(Object, Point.Location);
            Object.TryGetStringField(TheNoteStoreKeys::Label, Point.Label);
            Record.Path.Add(MoveTemp(Point));
        });

    if(Entry.TryGetStringField(TheNoteStoreKeys::PathStyle, Text))
    {
        Record.PathStyle = Text == TheNoteStoreKeys::Dashed ? ETheNotePathStyle::Dashed : ETheNotePathStyle::Solid;
    }
    Entry.TryGetStringField(TheNoteStoreKeys::PathLook, Record.PathLook);
}

void WriteExtras(FJsonObject& Entry, const FTheNoteRecord& Record)
{
    if(!Record.Kind.IsNone())
    {
        Entry.SetStringField(TheNoteStoreKeys::Kind, Record.Kind.ToString());
    }
    if(!Record.Folder.IsNone())
    {
        Entry.SetStringField(TheNoteStoreKeys::Folder, Record.Folder.ToString());
    }
    if(!Record.Status.IsEmpty())
    {
        Entry.SetStringField(TheNoteStoreKeys::Status, Record.Status);
    }
    // Written only when set, so a note that uses none of them reads as it always did.
    if(!Record.When.IsEmpty())
    {
        Entry.SetStringField(TheNoteStoreKeys::When, Record.When);
    }
    if(!Record.Code.IsEmpty())
    {
        Entry.SetStringField(TheNoteStoreKeys::Code, Record.Code);
    }
    if(!Record.Source.IsEmpty())
    {
        Entry.SetStringField(TheNoteStoreKeys::Source, Record.Source);
    }
    if(Record.Radius > 0.0f)
    {
        Entry.SetNumberField(TheNoteStoreKeys::Radius, Record.Radius);
    }
    if(Record.Tension > 0)
    {
        Entry.SetNumberField(TheNoteStoreKeys::Tension, Record.Tension);
    }
    if(Record.bFacing)
    {
        Entry.SetNumberField(TheNoteStoreKeys::Facing, Record.FacingYaw);
    }
    if(Record.Order > 0)
    {
        Entry.SetNumberField(TheNoteStoreKeys::Order, Record.Order);
    }

    if(Record.Links.Num() > 0)
    {
        TArray<TSharedPtr<FJsonValue>> Array;
        for(const FTheNoteLink& Link : Record.Links)
        {
            TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
            Object->SetStringField(TheNoteStoreKeys::Label, Link.Label);
            if(Link.PointsAtNote())
            {
                Object->SetStringField(TheNoteStoreKeys::Note, Link.Note.ToString(EGuidFormats::DigitsWithHyphens));
            }
            else
            {
                Object->SetStringField(TheNoteStoreKeys::Actor, Link.Actor.ToSoftObjectPath().ToString());
                if(Link.ActorGuid.IsValid())
                {
                    Object->SetStringField(TheNoteStoreKeys::ActorGuid, Link.ActorGuid.ToString(EGuidFormats::DigitsWithHyphens));
                }
            }
            Object->SetObjectField(TheNoteStoreKeys::At, WriteVector(Link.TargetLocation));
            Array.Add(MakeShared<FJsonValueObject>(Object));
        }
        Entry.SetArrayField(TheNoteStoreKeys::Links, Array);
    }

    if(Record.Thread.Num() > 0)
    {
        TArray<TSharedPtr<FJsonValue>> Array;
        for(const FTheNoteReply& Reply : Record.Thread)
        {
            TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
            Object->SetStringField(TheNoteStoreKeys::Author, Reply.Author);
            Object->SetStringField(TheNoteStoreKeys::Text, Reply.Text);
            Object->SetStringField(TheNoteStoreKeys::At, Reply.At.ToIso8601());
            Array.Add(MakeShared<FJsonValueObject>(Object));
        }
        Entry.SetArrayField(TheNoteStoreKeys::Thread, Array);
    }

    if(Record.IsPath())
    {
        TArray<TSharedPtr<FJsonValue>> Array;
        for(const FTheNotePathPoint& Point : Record.Path)
        {
            TSharedRef<FJsonObject> Object = WriteVector(Point.Location);
            if(!Point.Label.IsEmpty())
            {
                Object->SetStringField(TheNoteStoreKeys::Label, Point.Label);
            }
            Array.Add(MakeShared<FJsonValueObject>(Object));
        }
        Entry.SetArrayField(TheNoteStoreKeys::Path, Array);
        if(Record.PathStyle == ETheNotePathStyle::Dashed)
        {
            Entry.SetStringField(TheNoteStoreKeys::PathStyle, TheNoteStoreKeys::Dashed);
        }
        if(!Record.PathLook.IsEmpty())
        {
            Entry.SetStringField(TheNoteStoreKeys::PathLook, Record.PathLook);
        }
    }
}
}

FString FTheNoteStore::LevelFileName(const FString& LevelPackageName)
{
    // The full package path, not the short name: two levels called L_Test in different folders are
    // a normal thing to have, and a short name would quietly merge one's notes into the other's.
    FString Flattened = LevelPackageName;
    Flattened.RemoveFromStart(TEXT("/"));
    Flattened.ReplaceInline(TEXT("/"), TEXT("."));
    return FPaths::MakeValidFileName(Flattened, TEXT('_')) + TEXT(".json");
}

FString FTheNoteStore::AssetsFileName()
{
    return TEXT("Assets.json");
}

FString FTheNoteStore::FilePath(const FString& Author, const FString& LevelPackageName)
{
    return UTheNotesSettings::ResolvedNotesDirectory() / FPaths::MakeValidFileName(Author, TEXT('_')) / LevelFileName(LevelPackageName);
}

FString FTheNoteStore::FileOwner(const FTheNoteRecord& Record)
{
    const FTheNoteKind* Kind = UTheNotesSettings::FindKind(Record.Kind);
    if(Kind && !Kind->SharedDirectory.IsEmpty())
    {
        return FPaths::MakeValidFileName(Kind->SharedDirectory, TEXT('_'));
    }
    return Record.Author;
}

FString FTheNoteStore::AssetsFilePath(const FString& Author)
{
    return UTheNotesSettings::ResolvedNotesDirectory() / FPaths::MakeValidFileName(Author, TEXT('_')) / AssetsFileName();
}

FString FTheNoteStore::LevelDirectory(const FString& Author, const FString& LevelPackageName)
{
    return UTheNotesSettings::ResolvedNotesDirectory() / FPaths::MakeValidFileName(Author, TEXT('_')) / FPaths::GetBaseFilename(LevelFileName(LevelPackageName));
}

FString FTheNoteStore::NoteFilePath(const FString& Author, const FString& LevelPackageName, const FGuid& Id)
{
    return LevelDirectory(Author, LevelPackageName) / Id.ToString(EGuidFormats::DigitsWithHyphens) + TEXT(".json");
}

TArray<FString> FTheNoteStore::AuthorFilesForLevel(const FString& Author, const FString& LevelPackageName)
{
    TArray<FString> Found;
    const FString Single = FilePath(Author, LevelPackageName);
    if(IFileManager::Get().FileExists(*Single))
    {
        Found.Add(Single);
    }

    const FString Directory = LevelDirectory(Author, LevelPackageName);
    TArray<FString> Notes;
    IFileManager::Get().FindFiles(Notes, *(Directory / TEXT("*.json")), true, false);
    Notes.Sort();
    for(const FString& Note : Notes)
    {
        Found.Add(Directory / Note);
    }
    return Found;
}

TArray<FString> FTheNoteStore::FilesForLevel(const FString& LevelPackageName)
{
    TArray<FString> Found;
    TArray<FString> AuthorDirectories;
    IFileManager::Get().FindFiles(AuthorDirectories, *(UTheNotesSettings::ResolvedNotesDirectory() / TEXT("*")), false, true);
    AuthorDirectories.Sort();
    for(const FString& AuthorDirectory : AuthorDirectories)
    {
        Found.Append(AuthorFilesForLevel(AuthorDirectory, LevelPackageName));
    }
    return Found;
}

TArray<FString> FTheNoteStore::AllFiles()
{
    TArray<FString> Found;
    IFileManager::Get().FindFilesRecursive(Found, *UTheNotesSettings::ResolvedNotesDirectory(), TEXT("*.json"), true, false);
    Found.Sort();
    return Found;
}

TArray<FString> FTheNoteStore::AssetFiles()
{
    TArray<FString> Found;
    IFileManager::Get().FindFilesRecursive(Found, *UTheNotesSettings::ResolvedNotesDirectory(), *AssetsFileName(), true, false);
    Found.Sort();
    return Found;
}

bool FTheNoteStore::LoadFile(const FString& FilePath, TArray<FTheNoteRecord>& OutRecords, FString& OutError)
{
    OutRecords.Reset();
    OutError.Reset();

    FString Text;
    if(!FFileHelper::LoadFileToString(Text, *FilePath))
    {
        OutError = FString::Printf(TEXT("cannot read %s"), *FilePath);
        return false;
    }

    TSharedPtr<FJsonObject> Root;
    TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(Text);
    if(!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
    {
        OutError = FString::Printf(TEXT("%s is not valid JSON"), *FilePath);
        return false;
    }

    FString FileAuthor;
    FString FileLevel;
    Root->TryGetStringField(TheNoteStoreKeys::Author, FileAuthor);
    Root->TryGetStringField(TheNoteStoreKeys::Level, FileLevel);

    const TArray<TSharedPtr<FJsonValue>>* Notes = nullptr;
    if(!Root->TryGetArrayField(TheNoteStoreKeys::Notes, Notes) || !Notes)
    {
        OutError = FString::Printf(TEXT("%s has no notes array"), *FilePath);
        return false;
    }

    for(const TSharedPtr<FJsonValue>& Value : *Notes)
    {
        const TSharedPtr<FJsonObject>* Entry = nullptr;
        if(!Value.IsValid() || !Value->TryGetObject(Entry) || !Entry)
        {
            continue;
        }

        FTheNoteRecord Record;
        FString IdText;
        (*Entry)->TryGetStringField(TheNoteStoreKeys::Id, IdText);

        // A note without a readable identity cannot be matched to an actor, written back, or told
        // apart from the next one. Dropping it here is better than carrying a nameless duplicate.
        if(!FGuid::Parse(IdText, Record.Id))
        {
            UE_LOG(LogTheNotes, Warning, TEXT("%s holds a note with no usable id; skipped"), *FilePath);
            continue;
        }

        (*Entry)->TryGetStringField(TheNoteStoreKeys::Title, Record.Title);
        (*Entry)->TryGetStringField(TheNoteStoreKeys::Body, Record.Body);
        (*Entry)->TryGetStringField(TheNoteStoreKeys::Collection, Record.Collection);
        (*Entry)->TryGetStringField(TheNoteStoreKeys::Asset, Record.Asset);
        (*Entry)->TryGetBoolField(TheNoteStoreKeys::ShowInGame, Record.bShowInGame);

        FString TintText;
        if((*Entry)->TryGetStringField(TheNoteStoreKeys::IconTint, TintText))
        {
            Record.bOverrideIconTint = true;
            Record.IconTint = FColor::FromHex(TintText);
        }

        const TSharedPtr<FJsonObject>* LocationObject = nullptr;
        if((*Entry)->TryGetObjectField(TheNoteStoreKeys::Location, LocationObject) && LocationObject)
        {
            (*LocationObject)->TryGetNumberField(TheNoteStoreKeys::X, Record.Location.X);
            (*LocationObject)->TryGetNumberField(TheNoteStoreKeys::Y, Record.Location.Y);
            (*LocationObject)->TryGetNumberField(TheNoteStoreKeys::Z, Record.Location.Z);
        }

        FString Stamp;
        if((*Entry)->TryGetStringField(TheNoteStoreKeys::CreatedAt, Stamp))
        {
            FDateTime::ParseIso8601(*Stamp, Record.CreatedAt);
        }
        if((*Entry)->TryGetStringField(TheNoteStoreKeys::UpdatedAt, Stamp))
        {
            FDateTime::ParseIso8601(*Stamp, Record.UpdatedAt);
        }

        TheNoteStoreLocal::ReadExtras(**Entry, Record);

        // Author and level are properties of the file, not of the entry: they are written once at
        // the top and every note in the file carries them, so a hand edit cannot desynchronise them.
        // A shared file is the one exception - it belongs to a kind, and each entry names its own author.
        Record.Author = FileAuthor;
        (*Entry)->TryGetStringField(TheNoteStoreKeys::Author, Record.Author);
        Record.Level = FileLevel;
        OutRecords.Add(MoveTemp(Record));
    }

    return true;
}

bool FTheNoteStore::SaveFile(const FString& FilePath, const FString& Author, const FString& LevelPackageName, const TArray<FTheNoteRecord>& Records, FString& OutError)
{
    OutError.Reset();

    // An empty level is the assets file. It gets no level line rather than an empty one, because a
    // reader deciding what kind of file this is reads the presence of the key, not its value.
    const bool bLevelFile = !LevelPackageName.IsEmpty();

    TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetStringField(TheNoteStoreKeys::Author, Author);
    if(bLevelFile)
    {
        Root->SetStringField(TheNoteStoreKeys::Level, LevelPackageName);
    }

    // Sorted by identity, so that the order of notes in the file does not depend on the order the
    // editor happened to spawn actors in. An unstable order turns every save into a diff. The assets
    // file sorts by the asset first: it is a file somebody reads top to bottom, and comments on one
    // asset standing apart from each other is the one thing that would make it unreadable.
    TArray<FTheNoteRecord> Sorted = Records;
    Sorted.Sort(
        [](const FTheNoteRecord& A, const FTheNoteRecord& B)
        {
            if(A.Asset != B.Asset)
            {
                return A.Asset < B.Asset;
            }
            return A.Id.ToString(EGuidFormats::DigitsWithHyphens) < B.Id.ToString(EGuidFormats::DigitsWithHyphens);
        });

    TArray<TSharedPtr<FJsonValue>> Notes;
    Notes.Reserve(Sorted.Num());
    for(const FTheNoteRecord& Record : Sorted)
    {
        TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
        Entry->SetStringField(TheNoteStoreKeys::Id, Record.Id.ToString(EGuidFormats::DigitsWithHyphens));
        Entry->SetStringField(TheNoteStoreKeys::Title, Record.Title);
        Entry->SetStringField(TheNoteStoreKeys::Body, Record.Body);
        Entry->SetStringField(TheNoteStoreKeys::Collection, Record.Collection);

        // A coordinate and a "show in game" flag are things a note standing in a level has. Writing
        // them onto an asset comment would put a position on a record that has none and invite a
        // reader to believe it.
        if(bLevelFile)
        {
            TSharedRef<FJsonObject> LocationObject = MakeShared<FJsonObject>();
            LocationObject->SetNumberField(TheNoteStoreKeys::X, Record.Location.X);
            LocationObject->SetNumberField(TheNoteStoreKeys::Y, Record.Location.Y);
            LocationObject->SetNumberField(TheNoteStoreKeys::Z, Record.Location.Z);
            Entry->SetObjectField(TheNoteStoreKeys::Location, LocationObject);

            Entry->SetBoolField(TheNoteStoreKeys::ShowInGame, Record.bShowInGame);
        }
        else
        {
            Entry->SetStringField(TheNoteStoreKeys::Asset, Record.Asset);
        }

        if(Record.bOverrideIconTint)
        {
            Entry->SetStringField(TheNoteStoreKeys::IconTint, Record.IconTint.ToHex());
        }
        // In a shared file the file's author is the kind's directory, so each note says who wrote it.
        if(Record.Author != Author)
        {
            Entry->SetStringField(TheNoteStoreKeys::Author, Record.Author);
        }
        TheNoteStoreLocal::WriteExtras(*Entry, Record);
        Entry->SetStringField(TheNoteStoreKeys::CreatedAt, Record.CreatedAt.ToIso8601());
        Entry->SetStringField(TheNoteStoreKeys::UpdatedAt, Record.UpdatedAt.ToIso8601());
        Notes.Add(MakeShared<FJsonValueObject>(Entry));
    }
    Root->SetArrayField(TheNoteStoreKeys::Notes, Notes);

    FString Output;
    TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Output);
    if(!FJsonSerializer::Serialize(Root, Writer))
    {
        OutError = FString::Printf(TEXT("cannot serialise notes for %s"), *FilePath);
        return false;
    }

    // Written beside and moved into place, so a reader - another editor, the agent's read-out - never finds the file
    // half-written and takes it for an empty or broken one.
    const FString Temporary = FilePath + TEXT(".tmp");
    if(!FFileHelper::SaveStringToFile(Output, *Temporary, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
    {
        OutError = FString::Printf(TEXT("cannot write %s"), *Temporary);
        return false;
    }
    if(!IFileManager::Get().Move(*FilePath, *Temporary, true, true))
    {
        IFileManager::Get().Delete(*Temporary);
        OutError = FString::Printf(TEXT("cannot move %s into place"), *Temporary);
        return false;
    }
    return true;
}

bool FTheNoteStore::DeleteFile(const FString& FilePath, FString& OutError)
{
    OutError.Reset();
    if(!IFileManager::Get().FileExists(*FilePath))
    {
        return true;
    }
    if(!IFileManager::Get().Delete(*FilePath))
    {
        OutError = FString::Printf(TEXT("cannot delete %s"), *FilePath);
        return false;
    }
    return true;
}

// One note is one record however many files carry it. The older single file of a level and the file per note can
// both hold the same id - a branch that still wrote the single file merged over one that had spread it - and two
// records of one id became two actors, the second re-signed with a new id by the next flush: 118 clones of L_Main's
// scenario on 2026-12-05. The file per note is the newer layout and wins; within one layout the later file does.
TArray<FTheNoteRecord> FTheNoteStore::LoadFiles(const TArray<FString>& Files)
{
    TArray<FTheNoteRecord> All;
    TMap<FGuid, int32> IndexOf;
    TMap<FGuid, bool> FromSingle;
    for(const FString& File : Files)
    {
        TArray<FTheNoteRecord> Records;
        FString Error;
        if(!LoadFile(File, Records, Error))
        {
            UE_LOG(LogTheNotes, Warning, TEXT("%s"), *Error);
            continue;
        }
        const auto bSingle = Records.Num() != 1 || FPaths::GetBaseFilename(File) != Records[0].Id.ToString(EGuidFormats::DigitsWithHyphens);
        for(FTheNoteRecord& Record : Records)
        {
            if(const auto Existing = IndexOf.Find(Record.Id))
            {
                if(bSingle && !FromSingle[Record.Id])
                {
                    UE_LOG(LogTheNotes, Warning, TEXT("%s: note %s is also in its own file; the older single file's copy is ignored"), *File, *Record.Id.ToString());
                    continue;
                }
                UE_LOG(LogTheNotes, Warning, TEXT("%s: note %s read twice; the later copy is taken"), *File, *Record.Id.ToString());
                FromSingle[Record.Id] = bSingle;
                All[*Existing] = MoveTemp(Record);
                continue;
            }
            IndexOf.Add(Record.Id, All.Num());
            FromSingle.Add(Record.Id, bSingle);
            All.Add(MoveTemp(Record));
        }
    }
    return All;
}

TArray<FTheNoteRecord> FTheNoteStore::LoadLevel(const FString& LevelPackageName)
{
    return LoadFiles(FilesForLevel(LevelPackageName));
}

TArray<FTheNoteRecord> FTheNoteStore::LoadAll()
{
    return LoadFiles(AllFiles());
}

TArray<FTheNoteRecord> FTheNoteStore::LoadAssetComments(const FString& Author)
{
    TArray<FTheNoteRecord> Records;
    FString Error;
    const FString Path = AssetsFilePath(Author);

    // A file that is not there yet is an author who has commented nothing, which is the normal state
    // of every author until his first comment — not a condition anyone needs to hear about.
    if(!IFileManager::Get().FileExists(*Path))
    {
        return Records;
    }

    if(!LoadFile(Path, Records, Error))
    {
        UE_LOG(LogTheNotes, Warning, TEXT("%s"), *Error);
    }
    return Records;
}

bool FTheNoteStore::SaveAssetComments(const FString& Author, const TArray<FTheNoteRecord>& Records, FString& OutError)
{
    const FString Path = AssetsFilePath(Author);

    // The empty level is what SaveFile reads as "this is the assets file". An author whose last
    // comment has just gone loses the file rather than keeping an empty one, exactly as with a level.
    return Records.Num() > 0 ? SaveFile(Path, Author, FString(), Records, OutError) : DeleteFile(Path, OutError);
}

FTheNoteRecord FTheNoteStore::MakeRecord(const FString& LevelPackageName, const FVector& Location)
{
    FTheNoteRecord Record;
    Record.Id = FGuid::NewGuid();
    Record.Author = UTheNotesUserSettings::ResolvedAuthorName();
    Record.Level = LevelPackageName;
    Record.Location = Location;
    Record.CreatedAt = FDateTime::UtcNow();
    Record.UpdatedAt = Record.CreatedAt;
    return Record;
}

FTheNoteRecord FTheNoteStore::MakeAssetRecord(const FString& AssetPackageName)
{
    FTheNoteRecord Record;
    Record.Id = FGuid::NewGuid();
    Record.Author = UTheNotesUserSettings::ResolvedAuthorName();
    Record.Asset = AssetPackageName;
    Record.CreatedAt = FDateTime::UtcNow();
    Record.UpdatedAt = Record.CreatedAt;
    return Record;
}
