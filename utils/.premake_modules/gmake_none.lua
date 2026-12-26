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

-- The target rules of a project that exists in some configurations only are written per
-- configuration, after the directory rules. make without a target takes the first rule, the target
-- directory, as the default goal then: the workspace build passes no target and the project is never
-- linked. Make 'all' the default goal of every project makefile.
	local gmake2 = p.action.get("gmake2")
	if gmake2 and not gmake2.defaultGoalPatched then
		gmake2.defaultGoalPatched = true

		p.override(gmake2, "onProject", function(base, prj)
			local result = base(prj)
			if prj.location then
				local makefile = path.join(prj.location, "Makefile")
				local file = io.open(makefile, "ab")
				if file then
					file:write("\n.DEFAULT_GOAL := all\n")
					file:close()
				end
			end
			return result
		end)
	end
