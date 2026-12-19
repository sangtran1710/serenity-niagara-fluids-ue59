#if WITH_DEV_AUTOMATION_TESTS
#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "VFXForgeQuickCapture.h"
#include "VFXForgeCaptureNaming.h"
#include "VFXForgeViewportImageUtils.h"
#include "VFXForgeMcpServer.h"
#include "VFXForgeToolRegistry.h"
#include "VFXForgeNiagaraToolset.h"
#include "Misc/FileHelper.h"
#include "Misc/Base64.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "HAL/FileManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FForgeQuickCaptureApiTest,"VFXForge.QuickCapture.Native.ImageEncoder",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FForgeQuickCaptureApiTest::RunTest(const FString&)
{
    VFXForgeCaptureNaming::FReservation Reservation;
    if(!Reservation.Acquire(FPaths::ProjectSavedDir()/TEXT("Forge/Effects"),TEXT("CaptureFixture"),TEXT("Encoder")))return false;
    const FString Path=FPaths::ConvertRelativePathToFull(Reservation.Directory/TEXT("frame.png"));
    TArray<FColor> Pixels;Pixels.Init(FColor::Red,32*32);int64 Bytes=0;FString Error;
    if(!TestTrue(TEXT("Real PNG written"),VFXForgeViewportImage::WriteOpaquePng(Pixels,{32,32},Path,Bytes,Error)))return false;
    FString Hash;VFXForgeSourceArt::FFailure Failure;VFXForgeSourceArt::HashFile(Path,Hash,Failure);
    auto Artifact=MakeShared<FJsonObject>();Artifact->SetBoolField(TEXT("success"),true);Artifact->SetBoolField(TEXT("file_written"),true);Artifact->SetBoolField(TEXT("return_image"),true);Artifact->SetStringField(TEXT("capture_path"),Path);Artifact->SetStringField(TEXT("image_sha256"),Hash);Artifact->SetStringField(TEXT("effect_visibility"),TEXT("unknown"));
    FVFXForgeToolRegistry Registry;FVFXForgeToolDefinition Tool;Tool.ToolsetName=TEXT("VFXReview");Tool.Name=TEXT("capture_vfx_frame");Tool.Description=TEXT("Owned encoder fixture only");Tool.InputSchema=MakeShared<FJsonObject>();Tool.InputSchema->SetStringField(TEXT("type"),TEXT("object"));Tool.Execute=FVFXForgeToolExecute::CreateLambda([Artifact](const TSharedPtr<FJsonObject>&,TSharedPtr<FJsonObject>& Out){Out=Artifact;return true;});
    Registry.RegisterTool(Tool,Error);FVFXForgeNiagaraToolset Niagara;Niagara.RegisterTools(Registry);FVFXForgeMcpServer Server(Registry);
    bool Notification=false;FString Session;
    Server.HandleJsonRpcRequest(TEXT("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-03-26\"}}"),{},Notification,Session);
    TMap<FString,TArray<FString>> Headers;Headers.Add(TEXT("Mcp-Session-Id"),{Session});FString NewSession;
    Server.HandleJsonRpcRequest(TEXT("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}"),Headers,Notification,NewSession);
    auto Response=Server.HandleJsonRpcRequest(TEXT("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":\"call_tool\",\"arguments\":{\"toolset_name\":\"VFXReview\",\"tool_name\":\"capture_vfx_frame\",\"arguments\":{}}}}"),Headers,Notification,NewSession);
    auto Result=Response->GetObjectField(TEXT("result"));const auto Contents=Result->GetArrayField(TEXT("content"));
    if(!TestEqual(TEXT("Text plus native MCP image block"),Contents.Num(),2))return false;
    TestEqual(TEXT("PNG MIME"),Contents[1]->AsObject()->GetStringField(TEXT("mimeType")),FString(TEXT("image/png")));
    TArray<uint8> Decoded;TestTrue(TEXT("Image block base64 decodes"),FBase64::Decode(Contents[1]->AsObject()->GetStringField(TEXT("data")),Decoded));TestEqual(TEXT("Full PNG bytes transported"),int64(Decoded.Num()),Bytes);
    TestEqual(TEXT("Image does not claim effect visibility"),Result->GetObjectField(TEXT("structuredContent"))->GetStringField(TEXT("effect_visibility")),FString(TEXT("unknown")));
    Artifact->SetObjectField(TEXT("cycle_fixture"),Artifact);
    auto CyclicResponse=Server.HandleJsonRpcRequest(TEXT("{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":\"call_tool\",\"arguments\":{\"toolset_name\":\"VFXReview\",\"tool_name\":\"capture_vfx_frame\",\"arguments\":{}}}}"),Headers,Notification,NewSession);
    Artifact->RemoveField(TEXT("cycle_fixture"));
    TestEqual(TEXT("Cyclic native results refuse safely before JSON encoding"),CyclicResponse->GetObjectField(TEXT("error"))->GetObjectField(TEXT("data"))->GetStringField(TEXT("code")),FString(TEXT("TOOL_RESULT_NOT_SERIALIZABLE")));
    FString FixtureAsset,FixtureEmitter;
    if(FParse::Value(FCommandLine::Get(),TEXT("ForgeResolvedFixtureAsset="),FixtureAsset))
    {
        FParse::Value(FCommandLine::Get(),TEXT("ForgeResolvedFixtureEmitter="),FixtureEmitter);
        auto Args=MakeShared<FJsonObject>();Args->SetStringField(TEXT("asset_path"),FixtureAsset);Args->SetStringField(TEXT("emitter_name"),FixtureEmitter);Args->SetStringField(TEXT("view"),TEXT("resolved"));Args->SetBoolField(TEXT("include_renderers"),true);Args->SetArrayField(TEXT("curve_samples"),{MakeShared<FJsonValueNumber>(0),MakeShared<FJsonValueNumber>(0.5),MakeShared<FJsonValueNumber>(1)});
        auto Meta=MakeShared<FJsonObject>();Meta->SetStringField(TEXT("toolset_name"),TEXT("Niagara"));Meta->SetStringField(TEXT("tool_name"),TEXT("get_niagara_module_inputs"));Meta->SetObjectField(TEXT("arguments"),Args);
        auto Params=MakeShared<FJsonObject>();Params->SetStringField(TEXT("name"),TEXT("call_tool"));Params->SetObjectField(TEXT("arguments"),Meta);
        auto Request=MakeShared<FJsonObject>();Request->SetStringField(TEXT("jsonrpc"),TEXT("2.0"));Request->SetNumberField(TEXT("id"),4);Request->SetStringField(TEXT("method"),TEXT("tools/call"));Request->SetObjectField(TEXT("params"),Params);
        FString Body;auto Writer=TJsonWriterFactory<>::Create(&Body);FJsonSerializer::Serialize(Request,Writer);
        const auto RealReply=Server.HandleJsonRpcRequest(Body,Headers,Notification,NewSession);
        if(!TestFalse(TEXT("Real-asset resolved MCP response has no protocol error"),RealReply->HasField(TEXT("error"))))return false;
        const auto Payload=RealReply->GetObjectField(TEXT("result"));if(!TestFalse(TEXT("Real-asset resolved MCP tool succeeds"),Payload->GetBoolField(TEXT("isError"))))return false;
        FString Wire;auto WireWriter=TJsonWriterFactory<>::Create(&Wire);TestTrue(TEXT("Entire real-asset MCP envelope serializes"),FJsonSerializer::Serialize(RealReply,WireWriter));TestTrue(TEXT("Real-asset envelope bounded"),Wire.Len()<2*1024*1024);
        const FString Receipt=FPaths::ProjectSavedDir()/TEXT("Forge/Tools/Tests/ResolvedInputsCapture/01_RealAssetMcp.json");IFileManager::Get().MakeDirectory(*FPaths::GetPath(Receipt),true);TestTrue(TEXT("Real asset MCP receipt saved"),FFileHelper::SaveStringToFile(Wire,*Receipt));
    }
    Artifact->SetStringField(TEXT("image_sha256"),TEXT("stale"));TArray<TSharedPtr<FJsonValue>> None;
    TestFalse(TEXT("Stale image identity refused"),VFXForgeQuickCapture::AppendImage(Artifact,None,Error));TestEqual(TEXT("No stale image appended"),None.Num(),0);
    Artifact->SetBoolField(TEXT("return_image"),false);TestTrue(TEXT("Metadata-only response supported"),VFXForgeQuickCapture::AppendImage(Artifact,None,Error));
    Reservation.Finish(TEXT("complete"),TEXT("encoder_fixture.json"));return true;
}
#endif
