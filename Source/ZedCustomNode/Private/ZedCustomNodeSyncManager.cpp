#include "ZedCustomNodeSyncManager.h"
#include "ZedCustomNodeModule.h"

#include "Async/Async.h"
#include "DirectoryWatcherModule.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "IDirectoryWatcher.h"
#include "Interfaces/IPluginManager.h"
#include "MaterialValueType.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialFunction.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ScopedTransaction.h"
#include "ShaderCore.h"

#define LOCTEXT_NAMESPACE "FZedCustomNodeSyncManager"

namespace ZedCustomNodeInternal
{
	static const TCHAR* BeginMarker = TEXT("// === ZED-SYNC-BEGIN ===");
	static const TCHAR* EndMarker = TEXT("// === ZED-SYNC-END ===");

	static FString GetOwnerAssetName(UMaterialExpressionCustom* CustomExpr)
	{
		if (!CustomExpr)
		{
			return TEXT("Material");
		}
		if (CustomExpr->Material)
		{
			return CustomExpr->Material->GetName();
		}
		if (CustomExpr->Function)
		{
			return CustomExpr->Function->GetName();
		}
		if (UObject* Outer = CustomExpr->GetOuter())
		{
			return Outer->GetName();
		}
		return TEXT("Material");
	}
}

FZedCustomNodeSyncManager::~FZedCustomNodeSyncManager()
{
	Shutdown();
}

void FZedCustomNodeSyncManager::Shutdown()
{
	if (WatcherHandle.IsValid() && !WatchedDirectory.IsEmpty())
	{
		if (FModuleManager::Get().IsModuleLoaded(TEXT("DirectoryWatcher")))
		{
			FDirectoryWatcherModule& WatcherModule = FModuleManager::GetModuleChecked<FDirectoryWatcherModule>(TEXT("DirectoryWatcher"));
			if (IDirectoryWatcher* Watcher = WatcherModule.Get())
			{
				Watcher->UnregisterDirectoryChangedCallback_Handle(WatchedDirectory, WatcherHandle);
			}
		}
		WatcherHandle.Reset();
	}
	WatchedFiles.Empty();
	WatchedDirectory.Empty();

	CleanupLiveDirectory();
}

void FZedCustomNodeSyncManager::CleanupLiveDirectory()
{
	const FString LiveDir = GetLiveDirectory();
	if (!FPaths::DirectoryExists(LiveDir))
	{
		return;
	}

	TArray<FString> StaleFiles;
	IFileManager::Get().FindFiles(StaleFiles, *(LiveDir / TEXT("*.ush")), true, false);
	for (const FString& FileName : StaleFiles)
	{
		const FString FullPath = LiveDir / FileName;
		if (IFileManager::Get().Delete(*FullPath, false, true, true))
		{
			UE_LOG(LogZedCustomNode, Verbose, TEXT("Cleaned stale live sync file: %s"), *FullPath);
		}
	}
}

FString FZedCustomNodeSyncManager::GetLiveDirectory()
{
	return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT(".shader-lsp"), TEXT("live")));
}

FString FZedCustomNodeSyncManager::NormalizePathKey(const FString& InPath)
{
	FString Full = FPaths::ConvertRelativePathToFull(InPath);
	FPaths::NormalizeFilename(Full);
	return Full.ToLower();
}

FString FZedCustomNodeSyncManager::NormalizeForwardNoTrailingSlash(const FString& InPath)
{
	FString Out = FPaths::ConvertRelativePathToFull(InPath);
	FPaths::NormalizeFilename(Out);
	FPaths::RemoveDuplicateSlashes(Out);
	while (Out.EndsWith(TEXT("/")))
	{
		Out.LeftChopInline(1);
	}
	return Out;
}

void FZedCustomNodeSyncManager::CopyTemplateIfMissing(const FString& SrcPath, const FString& DstPath)
{
	if (FPaths::FileExists(DstPath) || !FPaths::FileExists(SrcPath))
	{
		return;
	}
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(DstPath), true);
	IFileManager::Get().Copy(*DstPath, *SrcPath, false, true);
}

void FZedCustomNodeSyncManager::EnsureProjectShaderLspBootstrapped()
{
	const FString ProjectRoot = NormalizeForwardNoTrailingSlash(FPaths::ProjectDir());
	const FString EngineShadersDir = NormalizeForwardNoTrailingSlash(FPaths::Combine(FPaths::EngineDir(), TEXT("Shaders")));
	const FString ShaderLspDir = ProjectRoot / TEXT(".shader-lsp");
	const FString EngineGenDir = ShaderLspDir / TEXT("EngineGenerated");
	const FString ProjectShadersDir = ProjectRoot / TEXT("Shaders");

	IFileManager::Get().MakeDirectory(*ShaderLspDir, true);
	IFileManager::Get().MakeDirectory(*(EngineGenDir / TEXT("UniformBuffers")), true);
	IFileManager::Get().MakeDirectory(*ProjectShadersDir, true);

	const FString ShaderLspGitIgnore = ShaderLspDir / TEXT(".gitignore");
	if (!FPaths::FileExists(ShaderLspGitIgnore))
	{
		FFileHelper::SaveStringToFile(TEXT("*\n"), *ShaderLspGitIgnore, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}

	if (TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("ZedCustomNode")))
	{
		const FString TemplateDir = NormalizeForwardNoTrailingSlash(FPaths::Combine(Plugin->GetBaseDir(), TEXT("Resources"), TEXT("ShaderLspTemplate")));
		if (FPaths::DirectoryExists(TemplateDir))
		{
			CopyTemplateIfMissing(TemplateDir / TEXT("hlsl_clangd_compat.ush"), ShaderLspDir / TEXT("hlsl_clangd_compat.ush"));
			CopyTemplateIfMissing(TemplateDir / TEXT("_UE_Stub.ush"), ProjectShadersDir / TEXT("_UE_Stub.ush"));
			CopyTemplateIfMissing(TemplateDir / TEXT("tasks.json"), ProjectRoot / TEXT(".zed") / TEXT("tasks.json"));
			CopyTemplateIfMissing(TemplateDir / TEXT("sync_zed_hlsl.py"), ProjectRoot / TEXT("Tools") / TEXT("sync_zed_hlsl.py"));
			CopyTemplateIfMissing(TemplateDir / TEXT("reload_ue_shaders.py"), ProjectRoot / TEXT("Tools") / TEXT("reload_ue_shaders.py"));

			const TCHAR* GenFiles[] = {
				TEXT("GeneratedUniformBuffers.ush"),
				TEXT("GeneratedInstancedStereo.ush"),
				TEXT("VertexFactoryFwd.ush"),
				TEXT("UniformBuffers/View.ush"),
				TEXT("UniformBuffers/InstancedView.ush"),
				TEXT("UniformBuffers/Material.ush"),
			};
			for (const TCHAR* RelPath : GenFiles)
			{
				CopyTemplateIfMissing(
					TemplateDir / TEXT("EngineGenerated") / RelPath,
					EngineGenDir / RelPath
				);
			}
		}
	}

	// Build vfs.yaml with .../Engine/Generated strictly BEFORE .../Engine
	const FString VfsPrefix = ShaderLspDir / TEXT("vfs");
	TArray<FString> VfsLines;
	VfsLines.Add(TEXT("version: 0"));
	VfsLines.Add(TEXT("case-sensitive: false"));
	VfsLines.Add(TEXT("use-external-names: true"));
	VfsLines.Add(TEXT("roots:"));

	auto AddVfsMapping = [&VfsLines](const FString& VirtualDir, const FString& PhysicalDir)
	{
		VfsLines.Add(FString::Printf(TEXT("  - name: \"%s\""), *VirtualDir));
		VfsLines.Add(TEXT("    type: \"directory-remap\""));
		VfsLines.Add(FString::Printf(TEXT("    external-contents: \"%s\""), *PhysicalDir));
	};

	AddVfsMapping(VfsPrefix / TEXT("Engine/Generated"), EngineGenDir);
	AddVfsMapping(VfsPrefix / TEXT("Engine"), EngineShadersDir);
	AddVfsMapping(VfsPrefix / TEXT("Project"), ProjectShadersDir);

	// Auto-discover any project Plugins/*/Shaders directories
	const FString PluginsRoot = ProjectRoot / TEXT("Plugins");
	if (FPaths::DirectoryExists(PluginsRoot))
	{
		TArray<FString> PluginDirs;
		IFileManager::Get().FindFiles(PluginDirs, *(PluginsRoot / TEXT("*")), false, true);
		PluginDirs.Sort();
		for (const FString& PluginName : PluginDirs)
		{
			const FString PluginShaders = PluginsRoot / PluginName / TEXT("Shaders");
			if (FPaths::DirectoryExists(PluginShaders))
			{
				AddVfsMapping(VfsPrefix / TEXT("Plugin") / PluginName, PluginShaders);
			}
		}
	}

	const FString VfsPath = ShaderLspDir / TEXT("vfs.yaml");
	const FString VfsContent = FString::Join(VfsLines, TEXT("\n")) + TEXT("\n");
	FString ExistingVfs;
	if (!FPaths::FileExists(VfsPath) || !FFileHelper::LoadFileToString(ExistingVfs, *VfsPath) || !ExistingVfs.Equals(VfsContent, ESearchCase::CaseSensitive))
	{
		FFileHelper::SaveStringToFile(VfsContent, *VfsPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		UE_LOG(LogZedCustomNode, Log, TEXT("Generated VFS overlay: %s"), *VfsPath);
	}

	// Build managed .clangd HLSL block (preserving any other C++ YAML documents separated by ---)
	const FString CompatPath = ShaderLspDir / TEXT("hlsl_clangd_compat.ush");
	const FString BeginTag = TEXT("# BEGIN_UE_HLSL_MANAGED");
	const FString EndTag = TEXT("# END_UE_HLSL_MANAGED");

	TArray<FString> ClangdLines;
	ClangdLines.Add(BeginTag);
	ClangdLines.Add(TEXT("If:"));
	ClangdLines.Add(TEXT("  PathMatch: '.*\\.(usf|ush|hlsl|hlsli)$'"));
	ClangdLines.Add(TEXT("CompileFlags:"));
	ClangdLines.Add(TEXT("  CompilationDatabase: None"));
	ClangdLines.Add(TEXT("  Compiler: clang"));
	ClangdLines.Add(TEXT("  Add:"));
	ClangdLines.Add(TEXT("    - -x"));
	ClangdLines.Add(TEXT("    - hlsl"));
	ClangdLines.Add(TEXT("    - --target=dxil-pc-shadermodel6.5-library"));
	ClangdLines.Add(TEXT("    - -std=hlsl202x"));
	ClangdLines.Add(TEXT("    - -ferror-limit=0"));
	ClangdLines.Add(TEXT("    - -Wno-deprecated-declarations"));
	ClangdLines.Add(TEXT("    - -Wno-deprecated-builtins"));
	ClangdLines.Add(TEXT("    - -Wno-pragma-once-outside-header"));
	ClangdLines.Add(TEXT("    - -ivfsoverlay"));
	ClangdLines.Add(FString::Printf(TEXT("    - \"%s\""), *VfsPath));
	ClangdLines.Add(FString::Printf(TEXT("    - \"-I%s\""), *VfsPrefix));
	ClangdLines.Add(TEXT("    - -include"));
	ClangdLines.Add(FString::Printf(TEXT("    - \"%s\""), *CompatPath));
	ClangdLines.Add(TEXT("    - -D__UE_SHADER_LSP__=1"));
	ClangdLines.Add(TEXT("    - -DCOMPILER_HLSL=1"));
	ClangdLines.Add(TEXT("    - -DCOMPILER_DXC=1"));
	ClangdLines.Add(TEXT("    - -DSM6_PROFILE=1"));
	ClangdLines.Add(TEXT("    - -DFEATURE_LEVEL=6"));
	ClangdLines.Add(TEXT("    - -DPIXELSHADER=1"));
	ClangdLines.Add(TEXT("    - -DWORKING_COLOR_SPACE_IS_SRGB=1"));
	ClangdLines.Add(TEXT("    - -DWSVECTOR_IS_TILEOFFSET=1"));
	ClangdLines.Add(TEXT("Diagnostics:"));
	ClangdLines.Add(TEXT("  UnusedIncludes: None"));
	ClangdLines.Add(TEXT("  Suppress:"));
	ClangdLines.Add(TEXT("    - ovl_ambiguous_call"));
	ClangdLines.Add(TEXT("    - hlsl_unknown_semantic"));
	ClangdLines.Add(TEXT("    - bad_cxx_cast_generic"));
	ClangdLines.Add(TEXT("Completion:"));
	ClangdLines.Add(TEXT("  HeaderInsertion: Never"));
	ClangdLines.Add(EndTag);

	const FString ManagedBlock = FString::Join(ClangdLines, TEXT("\n"));
	const FString ClangdPath = ProjectRoot / TEXT(".clangd");

	FString ExistingClangd;
	FString NewClangd;
	if (!FPaths::FileExists(ClangdPath) || !FFileHelper::LoadFileToString(ExistingClangd, *ClangdPath))
	{
		NewClangd = ManagedBlock + TEXT("\n");
	}
	else
	{
		ExistingClangd.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
		const int32 StartIdx = ExistingClangd.Find(BeginTag, ESearchCase::CaseSensitive);
		const int32 EndIdx = (StartIdx != INDEX_NONE)
			? ExistingClangd.Find(EndTag, ESearchCase::CaseSensitive, ESearchDir::FromStart, StartIdx)
			: INDEX_NONE;

		if (StartIdx != INDEX_NONE && EndIdx != INDEX_NONE)
		{
			NewClangd = ExistingClangd.Left(StartIdx) + ManagedBlock + ExistingClangd.Mid(EndIdx + EndTag.Len());
		}
		else
		{
			FString TrimmedExisting = ExistingClangd;
			TrimmedExisting.TrimEndInline();
			NewClangd = TrimmedExisting.IsEmpty()
				? (ManagedBlock + TEXT("\n"))
				: (TrimmedExisting + TEXT("\n---\n") + ManagedBlock + TEXT("\n"));
		}
	}

	if (!NewClangd.Equals(ExistingClangd, ESearchCase::CaseSensitive))
	{
		FFileHelper::SaveStringToFile(NewClangd, *ClangdPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		UE_LOG(LogZedCustomNode, Log, TEXT("Bootstrapped .clangd for project: %s"), *ClangdPath);
	}
}

FString FZedCustomNodeSyncManager::SanitizeIdentifier(const FString& RawName, const FString& Fallback)
{
	FString Out;
	Out.Reserve(RawName.Len());
	for (TCHAR Ch : RawName)
	{
		if (FChar::IsAlnum(Ch) || Ch == TEXT('_'))
		{
			Out.AppendChar(Ch);
		}
		else if (Ch == TEXT(' ') || Ch == TEXT('-') || Ch == TEXT('.'))
		{
			Out.AppendChar(TEXT('_'));
		}
	}
	while (Out.StartsWith(TEXT("_")))
	{
		Out.RightChopInline(1);
	}
	while (Out.EndsWith(TEXT("_")))
	{
		Out.LeftChopInline(1);
	}
	if (Out.IsEmpty())
	{
		return Fallback;
	}
	if (FChar::IsDigit(Out[0]))
	{
		Out = TEXT("_") + Out;
	}
	return Out;
}

FString FZedCustomNodeSyncManager::OutputTypeToHlsl(uint8 OutputType)
{
	switch (static_cast<ECustomMaterialOutputType>(OutputType))
	{
	case CMOT_Float1:             return TEXT("float");
	case CMOT_Float2:             return TEXT("float2");
	case CMOT_Float3:             return TEXT("float3");
	case CMOT_Float4:             return TEXT("float4");
	case CMOT_MaterialAttributes: return TEXT("FMaterialAttributes");
	default:                      return TEXT("float3");
	}
}

FString FZedCustomNodeSyncManager::ValueTypeToHlsl(uint64 MaterialValueType, bool& bOutNeedsSampler)
{
	bOutNeedsSampler = false;
	const EMaterialValueType Type = static_cast<EMaterialValueType>(MaterialValueType);

	if (Type == MCT_Float1 || Type == MCT_Float) return TEXT("float");
	if (Type == MCT_Float2)                      return TEXT("float2");
	if (Type == MCT_Float3)                      return TEXT("float3");
	if (Type == MCT_Float4)                      return TEXT("float4");
	if (Type == MCT_UInt1 || Type == MCT_UInt)   return TEXT("uint");
	if (Type == MCT_UInt2)                       return TEXT("uint2");
	if (Type == MCT_UInt3)                       return TEXT("uint3");
	if (Type == MCT_UInt4)                       return TEXT("uint4");
	if (Type == MCT_Bool || Type == MCT_StaticBool) return TEXT("bool");
	if (Type == MCT_MaterialAttributes)          return TEXT("FMaterialAttributes");
	if (Type == MCT_Substrate)                   return TEXT("FSubstrateData");
	if (Type == MCT_LWCScalar)                   return TEXT("float");
	if (Type == MCT_LWCVector2)                  return TEXT("float2");
	if (Type == MCT_LWCVector3)                  return TEXT("FWSVector3");
	if (Type == MCT_LWCVector4)                  return TEXT("float4");
	if (Type == MCT_Float3x3)                    return TEXT("float3x3");
	if (Type == MCT_Float4x4)                    return TEXT("float4x4");
	if (Type == MCT_LWCMatrix)                   return TEXT("FWSMatrix");

	if (Type == MCT_Texture2D || Type == MCT_TextureExternal || Type == MCT_TextureVirtual)
	{
		bOutNeedsSampler = true;
		return TEXT("Texture2D");
	}
	if (Type == MCT_TextureCube)
	{
		bOutNeedsSampler = true;
		return TEXT("TextureCube");
	}
	if (Type == MCT_Texture2DArray)
	{
		bOutNeedsSampler = true;
		return TEXT("Texture2DArray");
	}
	if (Type == MCT_TextureCubeArray)
	{
		bOutNeedsSampler = true;
		return TEXT("TextureCubeArray");
	}
	if (Type == MCT_VolumeTexture)
	{
		bOutNeedsSampler = true;
		return TEXT("Texture3D");
	}

	return TEXT("float3");
}

FString FZedCustomNodeSyncManager::BuildLiveFileContent(UMaterialExpressionCustom* CustomExpr, int32& OutBeginLine)
{
	const FString AssetName = ZedCustomNodeInternal::GetOwnerAssetName(CustomExpr);
	const FString Desc = CustomExpr->Description.IsEmpty() ? CustomExpr->GetName() : CustomExpr->Description;
	const FString ReturnType = OutputTypeToHlsl(CustomExpr->OutputType.GetValue());

	TArray<FString> Lines;
	Lines.Add(TEXT("// ============================================================================"));
	Lines.Add(TEXT("// Zed Custom Node Live Sync - Press Ctrl+S in Zed to update Unreal immediately"));
	Lines.Add(FString::Printf(TEXT("// Asset : %s"), *AssetName));
	Lines.Add(FString::Printf(TEXT("// Node  : %s"), *Desc));
	Lines.Add(TEXT("// NOTE  : Only code between ZED-SYNC-BEGIN and ZED-SYNC-END is written back."));
	Lines.Add(TEXT("// ============================================================================"));
	Lines.Add(TEXT("#ifdef __UE_SHADER_LSP__"));
	Lines.Add(TEXT("#include \"/Project/_UE_Stub.ush\""));

	for (const FString& IncludePath : CustomExpr->IncludeFilePaths)
	{
		const FString Trimmed = IncludePath.TrimStartAndEnd();
		if (!Trimmed.IsEmpty())
		{
			Lines.Add(FString::Printf(TEXT("#include \"%s\""), *Trimmed));
		}
	}

	for (const FCustomDefine& Def : CustomExpr->AdditionalDefines)
	{
		const FString DefName = Def.DefineName.TrimStartAndEnd();
		if (!DefName.IsEmpty())
		{
			Lines.Add(FString::Printf(TEXT("#define %s %s"), *DefName, *Def.DefineValue));
		}
	}

	TArray<FString> Params;
	Params.Add(TEXT("FMaterialPixelParameters Parameters"));

	TSet<FString> SeenParamNames;
	SeenParamNames.Add(TEXT("Parameters"));

	for (int32 Idx = 0; Idx < CustomExpr->Inputs.Num(); ++Idx)
	{
		const FCustomInput& CustomInput = CustomExpr->Inputs[Idx];
		FString ParamName = SanitizeIdentifier(CustomInput.InputName.ToString(), FString::Printf(TEXT("Input%d"), Idx));
		if (SeenParamNames.Contains(ParamName))
		{
			continue;
		}
		SeenParamNames.Add(ParamName);

		uint64 ValueType = MCT_Unknown;
		if (CustomInput.Input.Expression)
		{
			ValueType = static_cast<uint64>(CustomInput.Input.Expression->GetOutputValueType(CustomInput.Input.OutputIndex));
		}
		bool bNeedsSampler = false;
		const FString HlslType = (ValueType == MCT_Unknown)
			? TEXT("float")
			: ValueTypeToHlsl(ValueType, bNeedsSampler);

		Params.Add(FString::Printf(TEXT("%s %s"), *HlslType, *ParamName));
		if (bNeedsSampler)
		{
			const FString SamplerName = ParamName + TEXT("Sampler");
			if (!SeenParamNames.Contains(SamplerName))
			{
				SeenParamNames.Add(SamplerName);
				Params.Add(FString::Printf(TEXT("SamplerState %s"), *SamplerName));
			}
		}
	}

	for (int32 Idx = 0; Idx < CustomExpr->AdditionalOutputs.Num(); ++Idx)
	{
		const FCustomOutput& AddOut = CustomExpr->AdditionalOutputs[Idx];
		FString OutName = SanitizeIdentifier(AddOut.OutputName.ToString(), FString::Printf(TEXT("Output%d"), Idx));
		if (SeenParamNames.Contains(OutName))
		{
			continue;
		}
		SeenParamNames.Add(OutName);
		const FString OutHlslType = OutputTypeToHlsl(AddOut.OutputType.GetValue());
		Params.Add(FString::Printf(TEXT("out %s %s"), *OutHlslType, *OutName));
	}

	Lines.Add(FString::Printf(TEXT("%s _ZedCustomNodeEntry("), *ReturnType));
	for (int32 i = 0; i < Params.Num(); ++i)
	{
		const TCHAR* Comma = (i + 1 < Params.Num()) ? TEXT(",") : TEXT("");
		Lines.Add(FString::Printf(TEXT("    %s%s"), *Params[i], Comma));
	}
	Lines.Add(TEXT(") {"));
	Lines.Add(TEXT("#endif"));
	Lines.Add(ZedCustomNodeInternal::BeginMarker);

	// 1-based line number of the first editable code line right below ZED-SYNC-BEGIN
	OutBeginLine = Lines.Num() + 1;

	FString NormalizedCode = CustomExpr->Code;
	NormalizedCode.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
	NormalizedCode.ReplaceInline(TEXT("\r"), TEXT("\n"));

	FString Result = FString::Join(Lines, TEXT("\n")) + TEXT("\n");
	Result += NormalizedCode;
	if (!NormalizedCode.IsEmpty() && !NormalizedCode.EndsWith(TEXT("\n")))
	{
		Result += TEXT("\n");
	}
	Result += FString::Printf(TEXT("%s\n#ifdef __UE_SHADER_LSP__\n}\n#endif\n"), ZedCustomNodeInternal::EndMarker);
	return Result;
}

bool FZedCustomNodeSyncManager::ExtractSyncedCode(const FString& FileContent, FString& OutCode)
{
	FString Normalized = FileContent;
	Normalized.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
	Normalized.ReplaceInline(TEXT("\r"), TEXT("\n"));

	const FString BeginLine = FString(ZedCustomNodeInternal::BeginMarker) + TEXT("\n");
	const int32 BeginIdx = Normalized.Find(BeginLine, ESearchCase::CaseSensitive);
	if (BeginIdx == INDEX_NONE)
	{
		return false;
	}

	const int32 ContentStart = BeginIdx + BeginLine.Len();
	const int32 EndIdx = Normalized.Find(ZedCustomNodeInternal::EndMarker, ESearchCase::CaseSensitive, ESearchDir::FromStart, ContentStart);
	if (EndIdx == INDEX_NONE || EndIdx < ContentStart)
	{
		return false;
	}

	OutCode = Normalized.Mid(ContentStart, EndIdx - ContentStart);
	if (OutCode.EndsWith(TEXT("\n")))
	{
		OutCode.LeftChopInline(1);
	}
	return true;
}

FString FZedCustomNodeSyncManager::ResolveZedExecutable()
{
	const FString LocalAppData = FPlatformMisc::GetEnvironmentVariable(TEXT("LOCALAPPDATA"));
	if (!LocalAppData.IsEmpty())
	{
		const FString Candidate = FPaths::Combine(LocalAppData, TEXT("Programs"), TEXT("Zed"), TEXT("bin"), TEXT("zed.exe"));
		if (FPaths::FileExists(Candidate))
		{
			return Candidate;
		}
	}
	return TEXT("zed");
}

void FZedCustomNodeSyncManager::LaunchZed(const FString& FilePath, int32 LineNumber)
{
	const FString ZedExe = ResolveZedExecutable();
	const FString ProjectDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	FString CleanProjectDir = ProjectDir;
	FPaths::RemoveDuplicateSlashes(CleanProjectDir);
	while (CleanProjectDir.EndsWith(TEXT("/")) || CleanProjectDir.EndsWith(TEXT("\\")))
	{
		CleanProjectDir.LeftChopInline(1);
	}

	FString CleanFile = FPaths::ConvertRelativePathToFull(FilePath);
	FPaths::NormalizeFilename(CleanFile);

	const FString FileWithLine = (LineNumber > 1)
		? FString::Printf(TEXT("%s:%d"), *CleanFile, LineNumber)
		: CleanFile;

	const FString Args = FString::Printf(TEXT("\"%s\" \"%s\""), *CleanProjectDir, *FileWithLine);
	UE_LOG(LogZedCustomNode, Log, TEXT("Launching Zed: %s %s"), *ZedExe, *Args);

	FPlatformProcess::CreateProc(
		*ZedExe,
		*Args,
		true,   // bLaunchDetached
		true,   // bLaunchHidden (hides transient CLI shim console)
		false,  // bLaunchReallyHidden
		nullptr,
		0,
		*CleanProjectDir,
		nullptr
	);
}

void FZedCustomNodeSyncManager::EnsureLiveWatcherStarted()
{
	if (WatcherHandle.IsValid())
	{
		return;
	}

	const FString LiveDir = GetLiveDirectory();
	IFileManager::Get().MakeDirectory(*LiveDir, true);

	FDirectoryWatcherModule& WatcherModule = FModuleManager::LoadModuleChecked<FDirectoryWatcherModule>(TEXT("DirectoryWatcher"));
	if (IDirectoryWatcher* Watcher = WatcherModule.Get())
	{
		WatchedDirectory = LiveDir;
		Watcher->RegisterDirectoryChangedCallback_Handle(
			WatchedDirectory,
			IDirectoryWatcher::FDirectoryChanged::CreateRaw(this, &FZedCustomNodeSyncManager::OnLiveDirectoryChanged),
			WatcherHandle,
			0
		);
		UE_LOG(LogZedCustomNode, Log, TEXT("Watching live custom node directory: %s"), *WatchedDirectory);
	}
}

void FZedCustomNodeSyncManager::OnLiveDirectoryChanged(const TArray<FFileChangeData>& FileChanges)
{
	TSet<FString> UniqueModifiedKeys;
	for (const FFileChangeData& Change : FileChanges)
	{
		if (Change.Action == FFileChangeData::FCA_Modified || Change.Action == FFileChangeData::FCA_Added)
		{
			UniqueModifiedKeys.Add(NormalizePathKey(Change.Filename));
		}
	}

	for (const FString& Key : UniqueModifiedKeys)
	{
		AsyncTask(ENamedThreads::GameThread, [this, Key]()
		{
			SyncFileBackToExpression(Key);
		});
	}
}

void FZedCustomNodeSyncManager::SyncFileBackToExpression(const FString& NormalizedFilePath)
{
	FLiveSyncEntry* Entry = WatchedFiles.Find(NormalizedFilePath);
	if (!Entry)
	{
		return;
	}

	UMaterialExpressionCustom* CustomExpr = Entry->Expression.Get();
	if (!IsValid(CustomExpr))
	{
		WatchedFiles.Remove(NormalizedFilePath);
		return;
	}

	// Ignore bounce-back notification immediately following our own write
	const double Now = FPlatformTime::Seconds();
	if (Now - Entry->LastSelfWriteTime < 0.35)
	{
		return;
	}

	FString FileContent;
	if (!FFileHelper::LoadFileToString(FileContent, *NormalizedFilePath))
	{
		return;
	}

	FString ExtractedCode;
	if (!ExtractSyncedCode(FileContent, ExtractedCode))
	{
		UE_LOG(LogZedCustomNode, Warning, TEXT("Skipped sync for %s: missing ZED-SYNC-BEGIN / ZED-SYNC-END markers."), *NormalizedFilePath);
		return;
	}

	FString CurrentCode = CustomExpr->Code;
	CurrentCode.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
	CurrentCode.ReplaceInline(TEXT("\r"), TEXT("\n"));
	if (ExtractedCode.Equals(CurrentCode, ESearchCase::CaseSensitive))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("ZedSyncCustomNodeCode", "Sync Custom Node Code from Zed"));
	CustomExpr->Modify();
	CustomExpr->Code = ExtractedCode;

	if (FProperty* CodeProp = UMaterialExpressionCustom::StaticClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UMaterialExpressionCustom, Code)))
	{
		CustomExpr->ForcePropertyValueChanged(CodeProp, true);
	}

	UE_LOG(LogZedCustomNode, Log, TEXT("Synced Custom Node '%s' from Zed (%d chars)."), *CustomExpr->GetName(), ExtractedCode.Len());
}

void FZedCustomNodeSyncManager::OpenLiveSyncInZed(UMaterialExpressionCustom* CustomExpr)
{
	if (!IsValid(CustomExpr))
	{
		return;
	}

	EnsureProjectShaderLspBootstrapped();
	EnsureLiveWatcherStarted();

	const FString AssetPart = SanitizeIdentifier(ZedCustomNodeInternal::GetOwnerAssetName(CustomExpr), TEXT("Material"));
	const FString DescPart = SanitizeIdentifier(CustomExpr->Description.IsEmpty() ? CustomExpr->GetName() : CustomExpr->Description, TEXT("Custom"));
	const FString GuidShort = CustomExpr->MaterialExpressionGuid.IsValid()
		? CustomExpr->MaterialExpressionGuid.ToString(EGuidFormats::Digits).Left(8)
		: SanitizeIdentifier(CustomExpr->GetName(), TEXT("Node"));

	const FString FileName = FString::Printf(TEXT("%s_%s_%s.ush"), *AssetPart, *DescPart, *GuidShort);
	const FString FullPath = FPaths::Combine(GetLiveDirectory(), FileName);

	int32 BeginLine = 1;
	const FString Content = BuildLiveFileContent(CustomExpr, BeginLine);

	const FString PathKey = NormalizePathKey(FullPath);
	FLiveSyncEntry& Entry = WatchedFiles.FindOrAdd(PathKey);
	Entry.Expression = CustomExpr;
	Entry.LastSelfWriteTime = FPlatformTime::Seconds();

	if (!FFileHelper::SaveStringToFile(Content, *FullPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOG(LogZedCustomNode, Error, TEXT("Failed to write live sync shader file: %s"), *FullPath);
		return;
	}
	Entry.LastSelfWriteTime = FPlatformTime::Seconds();

	LaunchZed(FullPath, BeginLine);
}

void FZedCustomNodeSyncManager::OpenOrCreateIncludedUshInZed(UMaterialExpressionCustom* CustomExpr)
{
	if (!IsValid(CustomExpr))
	{
		return;
	}

	EnsureProjectShaderLspBootstrapped();

	FString VirtualPath;
	for (const FString& Candidate : CustomExpr->IncludeFilePaths)
	{
		const FString Trimmed = Candidate.TrimStartAndEnd();
		if (!Trimmed.IsEmpty())
		{
			VirtualPath = Trimmed;
			break;
		}
	}

	const FString AssetPart = SanitizeIdentifier(ZedCustomNodeInternal::GetOwnerAssetName(CustomExpr), TEXT("Material"));
	const FString DescPart = SanitizeIdentifier(CustomExpr->Description.IsEmpty() ? CustomExpr->GetName() : CustomExpr->Description, TEXT("Custom"));
	const FString FuncName = FString::Printf(TEXT("%s_%s"), *AssetPart, *DescPart);

	bool bAddedNewPath = false;
	if (VirtualPath.IsEmpty())
	{
		VirtualPath = FString::Printf(TEXT("/Project/%s.ush"), *FuncName);
		bAddedNewPath = true;
	}

	FString PhysicalPath;
	if (VirtualPath.StartsWith(TEXT("/Project/")))
	{
		PhysicalPath = FPaths::ConvertRelativePathToFull(
			FPaths::Combine(FPaths::ProjectDir(), TEXT("Shaders"), VirtualPath.RightChop(9)));
	}
	else
	{
		PhysicalPath = GetShaderSourceFilePath(VirtualPath);
		if (!PhysicalPath.IsEmpty())
		{
			PhysicalPath = FPaths::ConvertRelativePathToFull(PhysicalPath);
		}
	}

	if (PhysicalPath.IsEmpty())
	{
		UE_LOG(LogZedCustomNode, Warning, TEXT("Could not resolve virtual shader path '%s' to a physical file."), *VirtualPath);
		return;
	}

	if (!FPaths::FileExists(PhysicalPath))
	{
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(PhysicalPath), true);

		const FString ReturnType = OutputTypeToHlsl(CustomExpr->OutputType.GetValue());
		const FString Template = FString::Printf(
			TEXT("#pragma once\n\n")
			TEXT("#ifdef __UE_SHADER_LSP__\n")
			TEXT("#include \"/Project/_UE_Stub.ush\"\n")
			TEXT("#endif\n\n")
			TEXT("%s %s(FMaterialPixelParameters Parameters)\n")
			TEXT("{\n")
			TEXT("    return (%s)0;\n")
			TEXT("}\n"),
			*ReturnType, *FuncName, *ReturnType
		);
		FFileHelper::SaveStringToFile(Template, *PhysicalPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}

	if (bAddedNewPath)
	{
		FScopedTransaction Transaction(LOCTEXT("ZedBindIncludedUsh", "Bind Included .ush to Custom Node"));
		CustomExpr->Modify();
		CustomExpr->IncludeFilePaths.RemoveAll([](const FString& Item) { return Item.TrimStartAndEnd().IsEmpty(); });
		CustomExpr->IncludeFilePaths.AddUnique(VirtualPath);
		if (FProperty* IncProp = UMaterialExpressionCustom::StaticClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UMaterialExpressionCustom, IncludeFilePaths)))
		{
			CustomExpr->ForcePropertyValueChanged(IncProp, true);
		}
	}

	LaunchZed(PhysicalPath, 1);
}

#undef LOCTEXT_NAMESPACE
