#include "VFXForgeArgumentValidation.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

namespace
{
bool Check(const TSharedPtr<FJsonObject>& Schema, const TSharedPtr<FJsonValue>& Value,
    const FString& At, int32 Depth, int32& Work, FString& Path, FString& Reason)
{
    auto Fail = [&](const FString& Why) { Path = At; Reason = Why; return false; };
    if (++Work > 8192 || Depth > 32) return Fail(TEXT("Argument validation work/depth limit exceeded."));
    if (!Schema.IsValid()) return true;
    FString Type;
    if (Schema->TryGetStringField(TEXT("type"), Type))
    {
        const bool Matches = Value.IsValid() && (Type == TEXT("object") ? Value->Type == EJson::Object
            : Type == TEXT("array") ? Value->Type == EJson::Array
            : Type == TEXT("string") ? Value->Type == EJson::String
            : Type == TEXT("boolean") ? Value->Type == EJson::Boolean
            : Type == TEXT("number") ? Value->Type == EJson::Number && FMath::IsFinite(Value->AsNumber())
            : Type == TEXT("integer") ? Value->Type == EJson::Number && FMath::IsFinite(Value->AsNumber()) && FMath::FloorToDouble(Value->AsNumber()) == Value->AsNumber()
            : Type == TEXT("null") ? Value->Type == EJson::Null : true);
        if (!Matches) return Fail(FString::Printf(TEXT("Expected %s."), *Type));
    }
    if (Value.IsValid() && Value->Type == EJson::Object)
    {
        const auto Object = Value->AsObject();
        const TSharedPtr<FJsonObject>* Properties = nullptr;
        Schema->TryGetObjectField(TEXT("properties"), Properties);
        bool Additional = true; Schema->TryGetBoolField(TEXT("additionalProperties"), Additional);
        for (const auto& Pair : Object->Values)
        {
            const FString ChildPath = At + TEXT(".") + Pair.Key;
            const TSharedPtr<FJsonObject>* Child = nullptr;
            if (!Properties || !(*Properties)->TryGetObjectField(Pair.Key, Child))
            {
                if (!Additional) { Path = ChildPath; Reason = TEXT("Argument is not declared by this tool schema."); return false; }
            }
            else if (!Check(*Child, Pair.Value, ChildPath, Depth + 1, Work, Path, Reason)) return false;
        }
    }
    if (Value.IsValid() && Value->Type == EJson::Array)
    {
        const TSharedPtr<FJsonObject>* Items = nullptr;
        if (Schema->TryGetObjectField(TEXT("items"), Items))
            for (int32 Index = 0; Index < Value->AsArray().Num(); ++Index)
                if (!Check(*Items, Value->AsArray()[Index], FString::Printf(TEXT("%s[%d]"), *At, Index), Depth + 1, Work, Path, Reason)) return false;
    }
    return true;
}
}
bool VFXForgeArgumentValidation::Validate(const TSharedPtr<FJsonObject>& Schema,
    const TSharedPtr<FJsonObject>& Input, FString& Path, FString& Reason)
{
    int32 Work = 0;
    return Check(Schema, MakeShared<FJsonValueObject>(Input), TEXT("arguments"), 0, Work, Path, Reason);
}
