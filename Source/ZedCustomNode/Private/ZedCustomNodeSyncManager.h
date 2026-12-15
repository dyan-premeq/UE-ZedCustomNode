#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

struct FFileChangeData;
class UMaterialExpressionCustom;

class FZedCustomNodeSyncManager
{
public:
	FZedCustomNodeSyncManager() = default;
	~FZedCustomNodeSyncManager();

	void Shutdown();

	/** Deletes stale *.ush files in <Project>/.shader-lsp/live/ (safe to call on startup and shutdown). */
	static void CleanupLiveDirectory();

	/** Exports CustomExpr->Code into .shader-lsp/live/*.ush, opens it in Zed, and syncs back on Ctrl+S. */
	void OpenLiveSyncInZed(UMaterialExpressionCustom* CustomExpr);

	/** Opens the first non-empty IncludeFilePaths .ush in Zed, or creates a new /Project/*.ush and binds it. */
	void OpenOrCreateIncludedUshInZed(UMaterialExpressionCustom* CustomExpr);

	/** Ensures current UE project has .shader-lsp/, Shaders/_UE_Stub.ush, .clangd, vfs.yaml, Tools/, .zed/tasks.json. */
	void EnsureProjectShaderLspBootstrapped();

private:
	struct FLiveSyncEntry
	{
		TWeakObjectPtr<UMaterialExpressionCustom> Expression;
		double LastSelfWriteTime = 0.0;
	};

	static void CopyTemplateIfMissing(const FString& SrcPath, const FString& DstPath);
	static FString NormalizeForwardNoTrailingSlash(const FString& InPath);

	void EnsureLiveWatcherStarted();
	void OnLiveDirectoryChanged(const TArray<FFileChangeData>& FileChanges);
	void SyncFileBackToExpression(const FString& NormalizedFilePath);

	static FString GetLiveDirectory();
	static FString NormalizePathKey(const FString& InPath);
	static FString SanitizeIdentifier(const FString& RawName, const FString& Fallback);
	static FString OutputTypeToHlsl(uint8 OutputType);
	static FString ValueTypeToHlsl(uint64 MaterialValueType, bool& bOutNeedsSampler);
	static FString BuildLiveFileContent(UMaterialExpressionCustom* CustomExpr, int32& OutBeginLine);
	static bool ExtractSyncedCode(const FString& FileContent, FString& OutCode);
	static FString ResolveZedExecutable();
	static void LaunchZed(const FString& FilePath, int32 LineNumber = 1);

	TMap<FString, FLiveSyncEntry> WatchedFiles;
	FString WatchedDirectory;
	FDelegateHandle WatcherHandle;
};
