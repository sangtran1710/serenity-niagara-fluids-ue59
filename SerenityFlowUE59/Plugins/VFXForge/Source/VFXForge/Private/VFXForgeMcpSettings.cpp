#include "VFXForgeMcpSettings.h"

FName UVFXForgeMcpSettings::GetCategoryName() const
{
	return TEXT("Plugins");
}

bool UVFXForgeMcpSettings::IsCustomHlslFromMcpAllowed()
{
	const UVFXForgeMcpSettings* Settings = GetDefault<UVFXForgeMcpSettings>();
	return Settings && Settings->bAllowCustomHlslFromMcp;
}

const TCHAR* UVFXForgeMcpSettings::GetCustomHlslOptInLocation()
{
	return TEXT("Editor Preferences > Plugins > Forge MCP > Safety > Allow Custom HLSL From MCP (EditorPerProjectUserSettings: [/Script/VFXForge.VFXForgeMcpSettings] bAllowCustomHlslFromMcp=True)");
}
