#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

class FZedCustomNodeSyncManager;

DECLARE_LOG_CATEGORY_EXTERN(LogZedCustomNode, Log, All);

class FZedCustomNodeModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	static FZedCustomNodeSyncManager& GetSyncManager();

private:
	void RegisterMenus();

	TUniquePtr<FZedCustomNodeSyncManager> SyncManager;
};
