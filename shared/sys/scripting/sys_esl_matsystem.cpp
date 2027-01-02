#include "core/core_common.h"
#include "sys_esl.h"

#include "sys_esl_matsystem.h"
#include "materialsystem1/IMaterialSystem.h"
#include "materialsystem1/IMaterialVar.h"

EQSCRIPT_TYPE_BEGIN(IMaterialSystem)

	EQSCRIPT_BIND_FUNC(GetMaterialPath)
	EQSCRIPT_BIND_FUNC(GetMaterialSRCPath)

	EQSCRIPT_BIND_FUNC(CreateMaterial)
	EQSCRIPT_BIND_FUNC(GetMaterial)

	EQSCRIPT_BIND_FUNC(QueueLoading)
	EQSCRIPT_BIND_FUNC(PreloadNewMaterials)
	EQSCRIPT_BIND_FUNC(WaitAllMaterialsLoaded)
	EQSCRIPT_BIND_FUNC(GetLoadingQueue)
	EQSCRIPT_BIND_FUNC(ApplyDeferredChanges)

	// TODO: material var bindings
EQSCRIPT_TYPE_END

static maVec4 S_IMaterial_GetVector4D(IMaterial* self, const char* varName)
{
	const MatVec4Proxy var = self->FindMaterialVar(varName);
	return var.IsValid() ? var.Get() : vec4_zero;
}

static void S_IMaterial_SetVector4D(IMaterial* self, const char* varName, const maVec4& value)
{
	MatVec4Proxy var = self->GetMaterialVar(varName, "");
	var.Set(value);
}

EQSCRIPT_TYPE_BEGIN(IMaterial)
	EQSCRIPT_BIND_FUNC(GetName)
	EQSCRIPT_BIND_FUNC(GetShaderName)

	EQSCRIPT_BIND_FUNC(GetFlags)

	EQSCRIPT_BIND_FUNC(GetState)
	EQSCRIPT_BIND_FUNC(IsError)

	EQSCRIPT_BIND_FUNC(LoadShaderAndTextures)
	EQSCRIPT_BIND_FUNC(WaitForLoading)

	EQSCRIPT_BIND_STATIC_FUNC("GetVector4D", S_IMaterial_GetVector4D)
	EQSCRIPT_BIND_STATIC_FUNC("SetVector4D", S_IMaterial_SetVector4D)

	// TODO: other types of material vars
EQSCRIPT_TYPE_END

bool eslSysMaterialSystemInit(const esl::ScriptState& state)
{
	state.RegisterClass<IMaterialSystem>();
	state.RegisterClass<IMaterial>();

	state.SetGlobal("matSystem", g_matSystem);

	return true;
}