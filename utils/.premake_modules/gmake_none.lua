-- premake's gmake generator only honors kind "None" as a project-level kind, but the
-- "tools" property sets it per configuration (Profile, Retail). The per-config kind is
-- ignored: tool projects still get full compile and link rules for those configurations
-- and the Linux builds try to build them (the VS generators handle it, gmake does not).
-- Patch the generator to emit an empty 'all:' rule for configurations with kind None.

	local p = premake

	local function patch(gmake)
		local cpp = gmake.cpp
		if cpp.noneKindPatched then
			return
		end
		cpp.noneKindPatched = true

		local function isSkippedConfig(cfg)
			return cfg.kind == p.NONE
		end

		local target = gmake.target
		function gmake.target(cfg, toolset)
			if isSkippedConfig(cfg) then
				return
			end
			target(cfg, toolset)
		end

		local targetRules = cpp.targetRules
		function cpp.targetRules(cfg, toolset)
			if isSkippedConfig(cfg) then
				return
			end
			targetRules(cfg, toolset)
		end

		local allRules = cpp.allRules
		function cpp.allRules(cfg, toolset)
			if isSkippedConfig(cfg) then
				p.outln('all:')
				p.outln('\t@:')
				p.outln('')
				return
			end
			allRules(cfg, toolset)
		end
	end

	if p.modules.gmake then
		patch(p.modules.gmake)
	end
